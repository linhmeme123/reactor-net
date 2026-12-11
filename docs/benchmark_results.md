# Benchmark results and validation (2026-12-11)

## Measured benchmark results

**No official Linux performance run has been collected yet.** No throughput,
latency, CPU or RSS chart is presented as a measurement until the Linux
runner completes. Smoke/standard/extended outputs will be in unique
benchmark/results run directories. Use the generated report, not this
status file, as the performance source of truth. Standard is required for
portfolio claims; smoke validates the pipeline only.

## Environment and observed verification

Host: macOS/Darwin ARM64, Apple clang 21.0.0. The repo's existing build/
contains Linux ELF binaries. CMake/CTest are absent from the host PATH.
Docker CLI exists but the daemon API is denied:

```text
permission denied while trying to connect to the docker API at unix:///Users/hoangthuylinh/.docker/run/docker.sock
```

A real native TCP peer test and blocking listener were attempted; bind
returned:

```text
PermissionError: [Errno 1] Operation not permitted
blocking listener: Operation not permitted (errno=1)
```

Thus this session cannot execute the Linux build or socket-integrated
benchmark pipeline. The script's Linux prerequisite check correctly refused
to run on macOS. No system settings or permissions were modified.
The pre-change native unit tests protocol, message handler, Connection and
ThreadPool passed; protocol client Python tests could not bind a TCP
listener (7 test cases, 12 subtest errors). No existing failures were
silently suppressed or tests weakened.

### Actual checks performed after implementation

| Check | Status | Evidence / scope |
|---|---|---|
| Direct native C++17 optimized builds (Apple clang) | PASS | Protocol, handler, Connection, thread pool, benchmark unit, benchmark client, blocking RNP, historical raw echo, protocol client compiled. -Wall/-Wextra/-Wpedantic; socketpair test used -DMSG_NOSIGNAL=0. Not Linux CMake. |
| Protocol unit | PASS | Encode/decode, fragments, invalid magic, multi-frame |
| Message handler unit | PASS | PING/ECHO/UPPERCASE, max payload, unsupported requests |
| Connection protocol unit | PASS | Fragmented/coalesced frames, 64 KiB binary payload, partial writes, EOF |
| Thread pool unit | PASS | 8 tasks, shutdown, bounded queue |
| Benchmark unit | PASS | Histogram rank bounds, null stats, CPU extension isolation and independent golden digest, CLI config |
| Benchmark CLI arguments | PASS | Invalid modes/limits rejected; --help works |
| Reporting / orchestration helper unit tests | PASS | Five pure tests for scenario coverage, accounting, valid/failure retention, median and comparison, resource time window; synthetic fixtures isolated in temp dirs and NOT performance measurements |
| Python syntax / shell syntax / git diff whitespace | PASS | py_compile, bash -n, git diff --check |
| Native ASan | PASS (portable subset only) | Three executables: benchmark unit, Connection and ThreadPool; exit 0 |
| Native UBSan | PASS (portable subset only) | Same three executables, separate build; exit 0 |
| Native TSan | PASS (portable subset only) | Same three executables, separate build; exit 0 |
| Benchmark TCP integration | BLOCKED | CLI test passed; four response-mode subtests errored at bind; no network assertions reached |
| Linux Debug/Release CMake + CTest | BLOCKED | No usable Docker daemon or Linux execution in this session |
| CompletionQueue concurrent eventfd test | BLOCKED | Linux only; test implemented but not executed |
| Server baseline compatibility and real overload/reliability | BLOCKED | New CTest entries implemented, require Linux TCP |
| Linux ASan/UBSan/TSan CTest | BLOCKED | Native subset does not validate epoll/eventfd or server races |
| Actual smoke benchmark + real /proc outputs/charts | BLOCKED | No Linux execution; no official run directory |
| Standard benchmark | NOT RUN | Full profile may be run by owner after successful smoke |
| Extended benchmark / long soak | NOT RUN | Explicit opt-in; validate ulimit/memory first |
| Perf/pidstat/strace profile | BLOCKED | No Linux process to profile; runtime probes implemented |
| Before/after optimization measurements | BLOCKED | Baseline unavailable; no speculative optimizations |

The portable sanitizer executions were separate; no performance data was
collected from sanitizer binaries. These checks do not establish complete
memory/race safety of the real reactor.

## Reproduce remaining validation

From macOS terminal with Docker Desktop running:

```sh
cd /path/to/reactor-net
docker compose up -d --build
docker compose exec dev bash
```

Inside the Linux development container:

```sh
cd /workspace
./scripts/milestone5.sh smoke
./scripts/milestone5.sh sanitizers
./scripts/milestone5.sh standard
```

If smoke returns nonzero, inspect CTest output and the run's
raw/<scenario-id>/scenario.json, client.log, server.log. Do not use partial
measurements for performance claims. Sanitizer logs in benchmark/validation/
must be checked for exact unsupported-environment errors vs genuine code
failures. Optional sustained reliability check:

```sh
REACTORNET_SOAK_SECONDS=600 python3 tests/test_milestone5_reliability.py build-release/reactor-net
```

This adds a persistent 64 KiB ECHO workload to the churn/FD/RSS test;
a sampled RSS regression guard is not a mathematical proof of no leaks.
Extended benchmark also includes a 600-second mixed workload with resource
sampling. Full high-concurrency results depend on Docker CPU/memory, kernel
limits, load-generator capacity, thermal state and FD limit. Do not alter
security settings automatically.
