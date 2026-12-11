#!/usr/bin/env python3
"""Run controlled experiments in Linux; retain measurements, failures and provenance."""
import argparse
import datetime
import hashlib
import json
import os
from pathlib import Path
import platform
import resource
import signal
import shutil
import socket
import subprocess
import sys
import time
import uuid

from monitor_resources import Monitor, summarize
from plot_results import generate

ROOT = Path(__file__).resolve().parents[1]
BENCH = ROOT / "benchmark"
TARGETS = {"blocking": "reactor-net-blocking", "single": "reactor-net-single", "multi": "reactor-net-epoll"}


def save(path, data):
    temporary=path.with_name(path.name+".tmp")
    temporary.write_text(json.dumps(data, indent=2, allow_nan=False) + "\n")
    temporary.replace(path)


def command_output(*args):
    try:
        return subprocess.check_output(args, cwd=ROOT, stderr=subprocess.STDOUT, text=True).strip()
    except (OSError, subprocess.CalledProcessError) as e:
        return str(e)


def probe_profilers():
    result = {name: shutil.which(name) for name in ("perf","pidstat","strace","top")}
    if result["perf"]:
        try:
            check = subprocess.run([result["perf"],"stat","-e","task-clock,context-switches","--","true"],
                                   capture_output=True,text=True,timeout=5)
            result["perf_probe"] = {"exit_status":check.returncode,"stderr":check.stderr}
        except (OSError,subprocess.TimeoutExpired) as exc:
            result["perf_probe"] = {"error":str(exc)}
    return result


def read_optional(path):
    try:
        return Path(path).read_text().strip()
    except OSError:
        return None


def environment(build, config):
    cache = (build/"CMakeCache.txt").read_text()
    flags = {line.split(":", 1)[0]: line.split("=", 1)[1] for line in cache.splitlines()
             if line.startswith(("CMAKE_BUILD_TYPE:", "CMAKE_CXX_COMPILER:", "CMAKE_CXX_FLAGS",
                                 "REACTORNET_SANITIZER:")) and "=" in line}
    commands = json.loads((build/"compile_commands.json").read_text())
    fingerprint = hashlib.sha256()
    for path in sorted(p for folder in ("src", "include", "benchmark", "tests", "scripts")
                       for p in (ROOT/folder).rglob("*") if p.is_file() and
                       p.suffix in (".cpp", ".hpp", ".py", ".sh", ".json") and
                       "results" not in p.relative_to(ROOT).parts and "__pycache__" not in p.parts):
        fingerprint.update(str(path.relative_to(ROOT)).encode()+b"\0"+path.read_bytes())
    fingerprint.update((ROOT/"CMakeLists.txt").read_bytes())
    # Explicit trusted repo for this command only (Docker mount ownership may differ).
    git=["git","-c",f"safe.directory={ROOT}"]
    commit=subprocess.check_output([*git,"rev-parse","HEAD"],cwd=ROOT,text=True).strip()
    dirty=bool(subprocess.check_output([*git,"status","--porcelain"],cwd=ROOT,text=True).strip())
    cpu_info=read_optional("/proc/cpuinfo")
    identity_keys={"vendor_id","model name","cpu family","model","stepping",
                   "CPU implementer","CPU architecture","CPU variant","CPU part","CPU revision","Hardware"}
    cpu_identity=sorted({line.strip() for line in (cpu_info or "").splitlines()
                         if ":" in line and line.split(":",1)[0].strip() in identity_keys})
    return dict(timestamp=datetime.datetime.now(datetime.timezone.utc).isoformat(),
                git_commit=commit, git_dirty=dirty,
                source_sha256=fingerprint.hexdigest(),
                architecture=platform.machine(), os=platform.platform(), kernel=platform.release(),
                os_release=read_optional("/etc/os-release"), cpu_count=os.cpu_count(),
                available_cpu_count=len(os.sched_getaffinity(0)),
                cpu_limit=read_optional("/sys/fs/cgroup/cpu.max"),
                memory_limit=read_optional("/sys/fs/cgroup/memory.max"),
                cpu_quota_v1=read_optional("/sys/fs/cgroup/cpu/cpu.cfs_quota_us"),
                cpu_period_v1=read_optional("/sys/fs/cgroup/cpu/cpu.cfs_period_us"),
                memory_limit_v1=read_optional("/sys/fs/cgroup/memory/memory.limit_in_bytes"),
                meminfo=read_optional("/proc/meminfo"), cpuinfo=cpu_info, cpu_identity=cpu_identity,
                somaxconn=read_optional("/proc/sys/net/core/somaxconn"),
                local_port_range=read_optional("/proc/sys/net/ipv4/ip_local_port_range"),
                cgroup=read_optional("/proc/self/cgroup"),
                docker=Path("/.dockerenv").exists(), fd_limit=list(resource.getrlimit(resource.RLIMIT_NOFILE)),
                compiler=command_output(flags.get("CMAKE_CXX_COMPILER","c++"),"--version"),
                cmake=flags, compile_commands=commands, profile=config,
                profiling_tools=probe_profilers())


def scenarios(cfg):
    base = dict(connections=cfg["fixed_connections"], payload=cfg["fixed_payload"],
                workers=4, workload="echo", inflight=max(cfg["connections"])*2+128,
                queue=max(cfg["connections"])*2+128, cpu_rounds=cfg["cpu_rounds"],
                duration=cfg["duration"], warmup=cfg["warmup"], timeout=2000)
    def case(experiment, architecture="multi", **changes):
        s = dict(base, experiment=experiment, architecture=architecture)
        s.update(changes)
        if architecture != "multi":
            s["workers"] = 0
        return s
    for arch in TARGETS:
        for n in cfg["connections"]:
            yield case("connections",arch,connections=n)
    for size in cfg["payloads"]:
        yield case("payload",payload=size)
    for workers in cfg["workers"]:
        yield case("workers",workers=workers,workload="cpu")
    for arch in TARGETS:
        # Omit blocking multi-connection mixed from this experiment; connection comparison covers its limitation.
        n = 1 if arch == "blocking" else cfg["fixed_connections"]
        for workload in ("ping","mixed"):
            yield case("mixed",arch,connections=n,workload=workload)
    # Same server is kept alive for a recovery probe after the overload.
    yield case("overload",connections=max(10,cfg["fixed_connections"]),workers=1,
               queue=1,inflight=2,workload="cpu",cpu_rounds=max(1000000,cfg["cpu_rounds"]),warmup=0)
    if cfg["soak_seconds"]:
        yield case("soak",duration=cfg["soak_seconds"],workload="mixed")


def validate(build, all_cases, env):
    if env["cmake"].get("CMAKE_BUILD_TYPE") != "Release" or env["cmake"].get("REACTORNET_SANITIZER"):
        raise RuntimeError("Official measurements require unsanitized Release build")
    for name in (*TARGETS.values(),"benchmark_client"):
        if not os.access(build/name, os.X_OK):
            raise RuntimeError(f"Missing executable: {build/name}")
    needed = max(s["connections"] for s in all_cases)+64
    soft = resource.getrlimit(resource.RLIMIT_NOFILE)[0]
    if soft != resource.RLIM_INFINITY and soft < needed:
        raise RuntimeError(f"RLIMIT_NOFILE {soft} < {needed}; choose a smaller profile or raise limit yourself")
    # A conservative capacity check; kernel socket buffers are additional and workload dependent.
    largest = max(s["connections"]*(2*(s["payload"]+8192)+16384) for s in all_cases)
    mem_limit = env["memory_limit"] or env["memory_limit_v1"]
    if mem_limit and mem_limit.isdigit() and largest > int(mem_limit)*.5:
        raise RuntimeError("Estimated client/server buffer demand exceeds half configured memory limit")
    # Report effective quota even if affinity includes more CPUs.
    effective_cpu=env["available_cpu_count"]
    cpu_limit=env.get("cpu_limit")
    if cpu_limit:
        quota,period=cpu_limit.split()
        if quota.isdigit() and period.isdigit() and int(period)>0:
            effective_cpu=min(effective_cpu,int(quota)/int(period))
    elif (env.get("cpu_quota_v1") or "").isdigit() and (env.get("cpu_period_v1") or "").isdigit():
        quota,period=int(env["cpu_quota_v1"]),int(env["cpu_period_v1"])
        if period>0: effective_cpu=min(effective_cpu,quota/period)
    env["effective_cpu_count"]=effective_cpu
    requested_workers=max(s["workers"] for s in all_cases)
    if requested_workers>effective_cpu:
        print("Warning: requested workers exceed available affinity CPUs; oversubscription is measured, not hidden.",file=sys.stderr)
    # Explicitly verify bind permission without holding a port during measurement.
    with socket.socket() as probe:
        probe.bind(("127.0.0.1",0))


def stop_process(proc, timeout=10):
    if proc is None:
        return None
    if proc.poll() is None:
        proc.terminate()
        try:
            return proc.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            proc.kill()
    return proc.wait()


def ready(proc, logfile):
    deadline = time.monotonic()+10
    while time.monotonic()<deadline:
        if proc.poll() is not None:
            raise RuntimeError(f"Server exited before readiness: {proc.returncode}")
        for line in logfile.read_text(errors="replace").splitlines():
            if line.startswith("READY "):
                port = int(line.split()[1])
                if 1<=port<=65535:
                    return port
        time.sleep(.025)
    raise RuntimeError("Server readiness deadline exceeded")


def run_client(build, directory, s, port, suffix=""):
    result_path=directory/f"client{suffix}.json"
    args=[str(build/"benchmark_client"),"--host","127.0.0.1","--port",str(port),
          "--connections",str(s["connections"]),"--duration",str(s["duration"]),
          "--warmup",str(s["warmup"]),"--payload-size",str(s["payload"]),"--type",s["workload"],
          "--timeout",str(s["timeout"]),"--seed",str(s["seed"]),"--cpu-rounds",str(s["cpu_rounds"]),
          "--output",str(result_path)]
    proc=monitor=None
    samples=[]
    try:
        with (directory/f"client{suffix}.log").open("w") as log:
            proc=subprocess.Popen(args,stdout=log,stderr=subprocess.STDOUT,start_new_session=True)
            monitor=Monitor(proc.pid)
            try:
                status=proc.wait(timeout=s["duration"]+s["warmup"]+4*s["timeout"]/1000+60)
            except subprocess.TimeoutExpired:
                status=stop_process(proc)
                raise RuntimeError(f"Benchmark child exceeded orchestration deadline; exit={status}")
    finally:
        stop_process(proc)
        if monitor: samples=monitor.stop()
        save(directory/f"client_resources{suffix}.json",samples)
        save(directory/f"client_exit{suffix}.json",{"exit":None if proc is None else proc.poll()})
    data=json.loads(result_path.read_text()) if result_path.exists() else None
    return status,data,samples,args


def validate_result_config(data, s, status):
    if data is None:
        raise RuntimeError("Missing client result JSON")
    expected={"connections":s["connections"], "type":s["workload"],
              "payload_size":0 if s["workload"]=="ping" else s["payload"],
              "seed":s["seed"],"warmup_s":s["warmup"],"requested_duration_s":s["duration"],
              "requested_count":0,"timeout_ms":s["timeout"],"cpu_rounds":s["cpu_rounds"],
              "exit_status":status,"schema_version":1}
    for key,value in expected.items():
        if data.get(key)!=value:
            raise RuntimeError(f"Client result metadata mismatch: {key}")


def validate_client_result(data, s):
    if data is None:
        raise RuntimeError("Missing client result JSON")
    for name in ("warmup","measurement"):
        m=data[name]
        if m["attempted"] != m["successful"]+m["failed"]+m["timed_out"]:
            raise RuntimeError(f"{name}: request accounting invariant failed")
        if m["latency"]["count"] != m["successful"]:
            raise RuntimeError(f"{name}: latency accounting invariant failed")
        if m["invalid_responses"]:
            raise RuntimeError(f"{name}: invalid response (never an expected overload failure)")
        if (name=="measurement" or s["warmup"]) and m["connected"]+m["connection_failures"]!=s["connections"]:
            raise RuntimeError(f"{name}: connection accounting invariant failed")
        if sum(v["attempted"] for v in m["by_type"].values())!=m["attempted"]:
            raise RuntimeError(f"{name}: workload accounting invariant failed")
    if data["measurement"]["successful"]==0 and not s["experiment"]=="overload":
        raise RuntimeError("No successful requests; result not usable")


def run_case(build, raw, s, index):
    directory=raw/f"{index:04d}-{s['experiment']}-{s['architecture']}-r{s['repetition']}"
    directory.mkdir()
    record=dict(s, path=directory.name, timestamp=datetime.datetime.now(datetime.timezone.utc).isoformat(),
                server_exit=None,client_exit=None,error=None,expected_failures=(s["experiment"]=="overload" or
                    (s["architecture"]=="blocking" and s["connections"]>1)))
    server=monitor=None
    samples=[]
    data=None
    args=[str(build/TARGETS[s["architecture"]]),"--port","0","--workers",str(max(1,s["workers"])),
          "--max-inflight",str(s["inflight"]),"--queue-capacity",str(s["queue"]),
          "--max-connections","10000","--log-level","quiet","--metrics",str(directory/"server.json")]
    # Set CPU extension for every variant, also ECHO/PING, ensuring identical listener settings.
    args += ["--benchmark-cpu-rounds",str(s["cpu_rounds"])]
    record["server_command"]=args
    save(directory/"scenario.json",record)
    try:
        with (directory/"server.log").open("w") as log:
            server=subprocess.Popen(args,stdout=log,stderr=subprocess.STDOUT,start_new_session=True)
            port=ready(server,directory/"server.log")
            monitor=Monitor(server.pid)
            status,data,client_samples,client_args=run_client(build,directory,s,port)
            record.update(client_exit=status,client_command=client_args,client=data)
            if server.poll() is not None:
                raise RuntimeError(f"Server crashed/exited before requested shutdown ({server.returncode})")
            validate_result_config(data,s,status)
            validate_client_result(data,s)
            m=data["measurement"]
            record["client_resources"]=summarize(client_samples,m["start_monotonic_s"],m["end_monotonic_s"])
            if s["experiment"]=="overload":
                # Recover on the same process; no restart or reset of server counters.
                time.sleep(1)
                recovery=dict(s,connections=1,workload="ping",duration=2,warmup=0)
                rc,res,_,_=run_client(build,directory,recovery,port,"_recovery")
                record.update(recovery_exit=rc,recovery=res)
                if rc!=0: raise RuntimeError("Overload recovery failed")
                validate_result_config(res,recovery,rc)
                validate_client_result(res,recovery)
    except KeyboardInterrupt:
        record["error"]="Interrupted by signal"
        record["interrupted"]=True
    except Exception as exc:
        record["error"]=str(exc)
    finally:
        if monitor: samples=monitor.stop()
        record["server_exit"]=stop_process(server)
        save(directory/"server_resources.json",samples)
        try:
            if record["client_exit"] is None and (directory/"client_exit.json").exists():
                record["client_exit"]=json.loads((directory/"client_exit.json").read_text())["exit"]
            if data:
                m=data["measurement"]
                record["server_resources"]=summarize(samples,m["start_monotonic_s"],m["end_monotonic_s"])
            if (directory/"server.json").exists():
                counters=json.loads((directory/"server.json").read_text())
                record["server_metrics"]=counters
                if counters["active"] or counters["inflight"] or counters["accepted"]!=counters["closed"] or counters["submitted"]!=counters["completed"]:
                    raise RuntimeError("Server shutdown/accounting invariant failed")
                if s["architecture"]=="multi" and (counters["peak_inflight"]>s["inflight"] or counters["peak_task_queue"]>s["queue"]):
                    raise RuntimeError("Server exceeded queue or in-flight limit")
        except (KeyError,TypeError,ValueError,RuntimeError,OSError) as exc:
            prior=record["error"]
            record["error"]=f"{prior}; {exc}" if prior else str(exc)
        record["acceptable"]=record["error"] is None and record["server_exit"]==0 and "server_metrics" in record and (
            record["client_exit"]==0 or (record["expected_failures"] and record["client_exit"]==2))
        # An overload experiment must actually observe rejection, not just normal traffic.
        if s["experiment"]=="overload":
            record["acceptable"] &= record.get("server_metrics",{}).get("rejected",0)>0
        if record["acceptable"] and record["client_exit"] == 0:
            record["acceptable"] = (record.get("server_resources",{}).get("sample_count",0)>=2 and
                                    record.get("client_resources",{}).get("sample_count",0)>=2)
        save(directory/"scenario.json",record)
    return record


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("profile",choices=("smoke","standard","extended"))
    parser.add_argument("--build",type=Path,default=ROOT/"build-release")
    parser.add_argument("--results",type=Path,default=BENCH/"results")
    parser.add_argument("--experiment",choices=("connections","payload","workers","mixed","overload","soak"))
    parser.add_argument("--seed",type=int,default=12345)
    args=parser.parse_args()
    if not 0<=args.seed<=2**64-3: parser.error("seed out of range")
    if platform.system()!="Linux":
        parser.error("Linux required for epoll/eventfd and /proc. Run in the development container.")
    cfg=json.loads((BENCH/"configs"/(args.profile+".json")).read_text())
    all_cases=[s for s in scenarios(cfg) if args.experiment is None or s["experiment"]==args.experiment]
    if not all_cases: parser.error("Selected experiment is unavailable in this profile")
    build=args.build.resolve()
    env=environment(build,cfg)
    validate(build,all_cases,env)
    env["selected_experiment"]=args.experiment
    env["seed"]=args.seed
    stamp=datetime.datetime.now(datetime.timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    run=args.results.resolve()/(stamp+"-"+args.profile+"-"+uuid.uuid4().hex[:8])
    raw=run/"raw"; raw.mkdir(parents=True)
    save(run/"environment.json",env)
    print(f"Run directory: {run}",flush=True)
    results=[]
    total=len(all_cases)*cfg["repetitions"]
    try:
        # Alternate scenario order across repetitions to reduce systematic thermal/order bias.
        for repetition in range(1,cfg["repetitions"]+1):
            cases=all_cases if repetition%2 else list(reversed(all_cases))
            for s in cases:
                s=dict(s,repetition=repetition,seed=args.seed+repetition-1)
                print(f"[{len(results)+1}/{total}] {s}",flush=True)
                results.append(run_case(build,raw,s,len(results)+1))
                save(run/"runs.json",results)
                if results[-1].get("interrupted"): return 130
    finally:
        if results: generate(run)
    return 0 if len(results)==total and all(r["acceptable"] for r in results) else 1


def interrupted(signum, frame):
    raise KeyboardInterrupt(f"Signal {signum}")


if __name__=="__main__":
    signal.signal(signal.SIGTERM,interrupted)
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        sys.exit(130)
    except (RuntimeError,OSError,ValueError,subprocess.SubprocessError) as exc:
        print(f"benchmark: {exc}",file=sys.stderr)
        sys.exit(1)
