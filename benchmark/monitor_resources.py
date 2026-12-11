"""Linux process sampling, without psutil or privileges. Missing data stays null."""
import os
import time
import threading
from pathlib import Path
import statistics

HZ = os.sysconf("SC_CLK_TCK")


def context_switches(root):
    # /proc/PID/status describes only the thread-group leader. Sum live threads.
    totals = [0, 0]
    try:
        tasks = list((root/"task").iterdir())
        for task in tasks:
            status = dict(line.split(":", 1) for line in (task/"status").read_text().splitlines() if ":" in line)
            for i, key in enumerate(("voluntary_ctxt_switches", "nonvoluntary_ctxt_switches")):
                totals[i] += int(status[key].split()[0])
    except (OSError, ValueError, KeyError):
        return None, None
    return tuple(totals) if tasks else (None, None)


def sample(pid):
    root = Path("/proc") / str(pid)
    try:
        # comm may contain spaces or parentheses; split after its final ')'.
        stat = (root / "stat").read_text().rsplit(")", 1)[1].split()
        status = dict(line.split(":", 1) for line in (root / "status").read_text().splitlines() if ":" in line)
        def value(key):
            raw = status.get(key)
            return int(raw.split()[0]) if raw else None
        try:
            fd_count = len(list((root / "fd").iterdir()))
        except OSError:
            fd_count = None
        voluntary,involuntary=context_switches(root)
        return dict(t=time.monotonic(), user_s=int(stat[11])/HZ, system_s=int(stat[12])/HZ,
                    rss_kib=value("VmRSS"), threads=value("Threads"), fds=fd_count,
                    voluntary=voluntary, involuntary=involuntary)
    except (OSError, ValueError, IndexError):
        return None


class Monitor:
    def __init__(self, pid, interval=.2):
        self.pid = pid
        self.interval = interval
        self.samples = []
        self.stop_event = threading.Event()
        self.thread = threading.Thread(target=self.run, daemon=True)
        self.thread.start()

    def run(self):
        while not self.stop_event.is_set():
            row = sample(self.pid)
            if row is not None:
                self.samples.append(row)
            elif not Path(f"/proc/{self.pid}").exists():
                break
            self.stop_event.wait(self.interval)

    def stop(self):
        self.stop_event.set()
        self.thread.join()
        return self.samples


def summarize(rows, start, end):
    # Only samples inside measured request phase, not warmup/setup/shutdown.
    selected = [r for r in rows if start <= r["t"] <= end]
    if not selected:
        return {"sample_count": 0}
    first, last = selected[0], selected[-1]
    span = last["t"] - first["t"]
    result = {"sample_count": len(selected), "sample_span_s": span}
    for key in ("rss_kib", "threads", "fds"):
        values = [r[key] for r in selected if r[key] is not None]
        result["mean_"+key] = statistics.mean(values) if values else None
        result["peak_"+key] = max(values) if values else None
    for key in ("user_s", "system_s", "voluntary", "involuntary"):
        a, b = first[key], last[key]
        result["delta_"+key] = b-a if span > 0 and a is not None and b is not None and b>=a else None
    result["cpu_percent"] = (100*(result["delta_user_s"]+result["delta_system_s"])/span
                             if span > 0 and result["delta_user_s"] is not None and result["delta_system_s"] is not None else None)
    return result
