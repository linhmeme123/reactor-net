# Benchmark methodology — ReactorNet Milestone 5

## Design and comparison

All official runs use the same C++17 Release build (no sanitizers), RNP codec
and message handler, IPv4 loopback, SO_REUSEADDR, default TCP buffering and
Nagle policy, quiet logs, seed, workload and payload. `reactor-net-blocking`
reads/writes complete RNP requests sequentially on one persistent client;
`reactor-net-single` reuses the current Connection and level-triggered epoll
event loop but handles messages inline; `reactor-net-epoll` dispatches to the
bounded worker pool and consumes eventfd completions. `reactor-net` is the
same multi-worker default. The original raw echo server from `10e7d60` is
kept separately as `reactor-net-raw-echo`; never mix raw echo with RNP results.
Single-reactor is a shared-code reconstruction based on the RNP-era reactor
rather than a byte-for-byte checkout of `c3b3904`: codec, I/O and counters
are deliberately shared to isolate worker dispatch. Blocking is an RNP
adaptation of the original blocking design.

The blocking baseline serves only one persistent client at a time. Other
established TCP connections may wait in the listen backlog and time out.
Their failures are retained, not filtered from a successful request rate.
The mixed experiment uses one blocking connection versus the configured
fixed concurrency for reactors; compare PING-only vs mixed **within** each
architecture, not cross-architecture at unequal concurrency.

## Protocol and workload

Normal RNP is unchanged: 8-byte header (magic RN, version 1, type, 32-bit
network-order size), maximum payload 65536 B. PING accepts no payload;
PONG is empty; ECHO returns exact bytes; UPPERCASE changes ASCII a-z only.
Benchmark-only type 0x05 BENCH_CPU is opt-in via
`--benchmark-cpu-rounds N` (1..10,000,000); enabling it also binds the
server to 127.0.0.1. Without the flag, the encoder/decoder reject type 0x05.
Its response is an 8-byte big-endian unsigned digest, calculated by
FNV-1a (initial 14695981039346656037, prime 1099511628211) over the request
payload, followed by N iterations of xor-shifts 12 right, 25 left, 27 right,
and multiplication by 2685821657736338717 modulo 2^64. No sleeps.
All compared variants use exactly the same N.

The client generates 32 deterministic fixtures per request type using
mt19937_64 and `--seed`, rotates them across connections/requests, and
precomputes expected encoded replies (CPU digests outside the timed phase).
An independent Python digest and fixed golden digest verify the algorithm.
Mixed alternates global issued tickets: PING then CPU (50/50 intended
request mix). PING has zero payload irrespective of nominal scenario size.
Every completed reply is byte-checked (header/type/length/payload), including
partial receives; RNP lacks request IDs, so duplicate identical replies and
unsolicited trailing bytes arriving after the final successful reply are
not distinguishable in all cases.

## Timing, failures and throughput

One nonblocking poll dispatcher manages up to 10,000 sockets, at most one
in-flight request per connection; no thread per socket or unbounded samples.
Connection establishment and fixture generation are excluded from timing.
Warmup uses independent persistent connections, closes them, then opens a
new set for measurement to avoid silently losing blocking baseline peers
before measurement. This warms the process/allocator rather than the exact
TCP sockets. Connection wait is bounded by a shared setup deadline.

- `--requests TOTAL`: issue at most TOTAL requests across all connections;
  TOTAL must be at least the requested connection count.
- `--duration SEC`: issue until deadline, then drain outstanding requests
  within their individual timeout; measured duration includes drain.
- A dead peer is not reconnected mid-phase. Each issue is counted once;
  `attempted = successful + failed + timed_out`; connections failing setup
  are separate. Count mode with insufficient attempts or duration ending
  early because all peers died returns status 2.
- `failed` includes transport errors and invalid responses. `invalid_responses`
  is a subset, always unacceptable even for blocking/overload experiments.
  Timeout is a mutually exclusive category. Request error rate =
  (failed + timed_out)/attempted, null for zero attempts. Setup failure
  count and actual connected count are separately reported.
- Throughput = verified successful requests / actual measured seconds.
  Network MiB/s = (actual sent + received RNP bytes including headers) /
  actual seconds / 1048576. Not wire-level TCP/IP bytes.
- Client latency is measured with steady_clock from scheduling a request
  (before first send) to validating the final response byte. Only successful
  requests enter latency statistics; failures are reported alongside them.
  Min/mean/max are exact to clock resolution (minimum internal bucket 1 ns).
  P50/P90/P95/P99 use nearest rank on a bounded histogram: 32 subdivisions
  per power-of-two nanosecond interval, report upper bucket edge clipped to
  max, error up to ~3.125% relative at nontrivial durations.
  Latency appears in milliseconds. No samples = null.
- JSON includes separate warmup and measurement counters and per-type
  count/latency. Exit 0 means all requested connections and requests succeeded;
  exit 2 means completed with workload/timeout/setup error or incomplete run;
  exit 1 means CLI/system/output error.

This is a closed-loop test: stalls reduce arrival rate (coordinated omission).
There is no independently controlled offered rate, and latency is not an SLA
measurement. Single client poll has O(N) scan overhead; check client CPU/RSS
and whether a core saturates before attributing results to the server. Server
and load generator share Docker CPU/memory; use a dedicated Linux environment
and repeat under similar host/VM conditions for credible results.

## Resources and counters

Monitor both processes using Linux /proc every ~200 ms (actual sample
timestamps recorded). Samples inside the client's monotonic measurement
window are used; CPU = 100 × (delta user + system CPU seconds)/sample span;
100% means one fully used logical CPU, may exceed 100% on multi-core systems.
RSS in KiB, average and sampled peak (not instantaneous maximum); threads,
FD count, user/sys CPU and context switch deltas of live threads. Missing
metrics are null; context switch deltas may be unavailable when threads exit.
Sampling itself adds overhead. Server-side counters are lifetime totals:
warmup, measurement and overload recovery combined, not timed-phase totals.
They are written after controlled shutdown. Queue depths at shutdown are
zero, peaks are tracked under existing locks only when metrics requested.
Connection byte instrumentation is also enabled only when the metrics path
is configured; cheap reactor-local lifetime counters are always maintained.
Reactor owns socket and connection counters; workers do not touch Connection.
Submitted = completed after workers join; stale completions counted, and
shutdown-discarded completions/pending output counted separately.

The runner records commit, dirty status and source SHA-256 (including source,
configuration, scripts/tests; excludes results), compiler/version/flags,
CPU affinity/effective cgroup quota, kernel, OS, Docker presence, memory
limits, ulimit, CPU details and tool availability. Perf permission is probed
with a short software-counter command. No privileged configuration changes.

## Controlled scenarios

| Experiment | Vary | Fixed |
|---|---|---|
| Architecture/connection scalability | blocking, single, multi × connections | ECHO, fixed payload, multi=4 workers |
| Payload | bytes | multi, fixed concurrency, ECHO |
| Worker scalability | 1/2/4/8 (extended adds 16) | multi, fixed concurrency, CPU digest |
| Mixed | PING-only vs mixed | same architecture, concurrency and digest rounds |
| Overload | queue=1, inflight=2, worker=1 | CPU workload burst; PING recovery on same server |
| Soak | 600 s extended | multi, mixed, fixed concurrency |
| Optimization | matching baseline and candidate run directories | same profile, seed, flags, environment and scenarios |

Smoke is pipeline validation only: 17 scenarios with the shipped configuration. Standard uses 1/10/100/500/1000 connections, payloads 64/256/1024/
4096/16384/65536, 5 s warmup, 30 s issue phase, three repetitions. Extended
adds 5000/10000 connections and 600 s soak; explicitly opt in. Do not
increase system limits automatically. Each scenario starts a fresh server,
except overload recovery; repetition order alternates. Aggregation reports
median and min/max of per-run values. Median P95/P99 is **not** a pooled
quantile. Unexpected failures remain in raw CSV/JSON and are excluded from
medians with counts; expected transport failures for blocking multipoint
and overload remain included if invariants hold. Do not cherry-pick runs.

Use `./scripts/milestone5.sh standard --experiment workers` for one
controlled family; whole standard run takes tens of minutes (duration ×
scenarios × repetitions plus setup and drain).
