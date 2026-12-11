# Performance analysis — baseline first

## Measurement status

Linux epoll/eventfd performance measurements are **BLOCKED** in the current
agent environment: macOS ARM64, Docker Unix socket permission denied, local
TCP bind denied. No performance improvement is asserted or optimizations
applied on speculation. Native portable unit/sanitizer tests cannot establish
throughput, epoll behavior or contention. See benchmark_results.md.

The pipeline records /proc CPU, context switches, RSS, FD and threads for
client and server, request/latency metrics, queue high-water marks and
rejections. It probes perf availability/permission in environment.json.
If perf is unavailable or blocked in the container, use /proc and repeat
controlled experiments; do not infer call-stack hotspots from CPU totals.

## Candidate hypotheses (not measured bottlenecks)

| Candidate and source | Hypothesis | Proposed verification | Trade-off / action |
|---|---|---|---|
| `Connection::take_request`, input vector front erase | Pipelined frames may move buffered bytes | perf record/sample memmove for large/pipelined workload; compare frame distribution | Read offset + controlled compaction may reduce copies but complicates buffer bounds; not implemented |
| `protocol.cpp`, `message_handler.cpp` | Decode/encode and uppercase payload copies/allocations may dominate large payload | payload sweep and allocation profiling | Move/reuse only if measured and ownership safe |
| `ThreadPool::submit/worker_loop` | mutex, condition wait and worker handoff cost on cheap requests | worker sweep, context switch deltas, perf lock/futex if permitted | More workers can worsen cheap workloads; no lock-free rewrite |
| `CompletionQueue::push/take_all` | eventfd wakeup per completion and mutex overhead | perf stat syscall counts; strace -c separate instrumentation run | Batching risks lost notification; no speculative batching |
| `ReactorServer::update_interest` | repeated epoll MOD transitions | perf/strace counts, inspect event rate | Avoid only unnecessary changes after evidence; preserve one request per peer |
| `Connection::handle_read/write` | 4096-byte reads and partial syscalls limit large payloads | payload sweep, syscall counts, CPU and throughput | Increasing chunk size affects fairness and memory; no tuning yet |
| sync logging | log output can dominate small messages | compare separate controlled logging experiment | Official comparison uses quiet mode for all; runtime flag is methodology control, not measured optimization |
| connection ID map, allocation | high connection counts increase RSS and lookup overhead | conn sweep, RSS, allocator sampling | Preserve stable IDs (never use FD alone) |
| TCP buffering | Nagle/default buffers may influence RTT | separate TCP_NODELAY experiment only after baseline | Default same for every variant; no tuning yet |
| benchmark client poll | O(N) scan + response byte comparison may saturate generator | check client CPU, latency, server idle CPU; compare external generator | Do not attribute load-generator ceiling to server |

## Profiling commands (after successful baseline)

Use the actual PID of a server you started, not unrelated processes. Run
profiling separately from official latency/throughput measurements because
instrumentation changes overhead.

```sh
command -v perf; command -v pidstat; command -v strace
perf stat -e task-clock,context-switches -- true
# Terminal 1: run a dedicated Release benchmark server
./build-release/reactor-net-epoll --port 9090 --log-level quiet \
  --workers 4 --max-inflight 1024 --queue-capacity 1024 &
server_pid=$!
# Terminal 2: run a representative benchmark_client for >=30 s
# Terminal 1: choose one profiler (requires permissions)
perf stat -p "$server_pid" -e task-clock,context-switches,cycles,instructions -- sleep 20
# or: perf record -g -p "$server_pid" -- sleep 20
# or: pidstat -u -r -w -t -p "$server_pid" 1 20
# or: strace -f -c -p "$server_pid"   # Ctrl+C detaches; high observer overhead
kill -TERM "$server_pid"
wait "$server_pid"
```

If perf returns permission denied or hardware events unsupported, preserve
the exact output; do not change Docker security automatically. For candidate
optimizations, first keep a successful standard run, implement one justified
change, add correctness tests, run exactly the same experiment and seed,
then `./scripts/milestone5.sh compare <before> <after>`. Compare matching
repetitions, p95/p99, failures, CPU/RSS and variability, not just averages.
No before-after measurements exist yet; phase 7 remains blocked until there
is empirical evidence.
