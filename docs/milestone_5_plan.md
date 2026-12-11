# Milestone 5 — audit and execution plan

Audit 2026-12-11, current worktree on `main` at `f7a8ad7`; no tags.
Existing uncommitted Milestone 4 integration changes (14 paths) are preserved.
History: `10e7d60` raw blocking echo; `9b805fe` epoll; `c3b3904` RNP +
handler; `d0bf586` pool; `f7a8ad7` eventfd queue. The current worktree
integrates the last two into `reactor-net`. Historical documentation names
targets and handler APIs that have since changed; it is archival, not current.

## Current architecture / risks
One reactor owns the connection ID map, descriptors, frame buffers and epoll.
Each connection has one outstanding request; workers own only moved messages,
return encoded responses through eventfd/completion queue. Bounded queue and
global in-flight limit reject by closing the connection. Shutdown joins queued
work but discards pending responses; it is not a network drain. Potential
bottlenecks (not measured): input front erase, copy/encode, wakeups, epoll MOD,
logging, client saturation. Half-close and abort/reuse behavior must be tested.
Existing tests cover codec, handler, socketpair, worker/queue, Python TCP
integration and protocol CLI. One codec unit uses assert (enable in Release).

## Baselines and planned modules
Keep `reactor-net` as multi-worker default. Recover historical raw echo
separately; build an RNP blocking baseline. Single-reactor baseline shares the
current epoll and Connection path but invokes the handler inline without
worker threads or eventfd. Use the same protocol, payload, socket settings,
build and logging. Add bounded configuration + optional shutdown counters,
isolated CPU benchmark extension; C++ closed-loop client; Python runner,
Linux proc monitor, aggregation/SVG reports; reliability/sanitizer targets.

## Pre-change verification
Host is Darwin ARM64; `cmake` and `ctest` absent, existing build binaries
are Linux ELF. `docker info` fails: permission denied connecting to
`unix:///Users/hoangthuylinh/.docker/run/docker.sock`. Linux builds/tests and
representative benchmarks are blocked in this session unless access changes.
Portable native checks passed (4 pre-change unit groups); TCP bind blocked. See benchmark_results.md for complete observed status.

## Phase checklist / acceptance criteria

Status refers to verification, not just presence of implementation. Check
[actual validation](benchmark_results.md) for evidence. Implementation is
present for phases 1–5 and 8–10; Linux verification is blocked.

| Definition of Done | Status | Evidence / blocker |
|---|---|---|
| Repository audited | PASS | Worktree/history/config/test review, phase 0 above |
| Existing build/tests verified or errors documented | PASS | 4 native pre-change C++ checks passed; TCP/Linux blockers recorded |
| Comparable independent variants | BLOCKED | Targets implemented, Linux integration not run |
| Benchmark client implemented | PASS | Native C++ build, unit/CLI checks; transport integration blocked |
| Runtime configuration | BLOCKED | Native parser, blocking/client CLI checks; real Linux application unverified |
| Warm-up/measurement separated | BLOCKED | Implementation and test present; real execution not available |
| Throughput/latency statistics | PASS | Bounded histogram + stats unit tests; actual network samples blocked |
| System resource metrics | BLOCKED | Linux /proc sampler implemented; pure time window unit passes |
| Failure/timeout measurement | BLOCKED | Accounting unit passes; real timeout/response transport test blocked |
| Benchmark automation implemented | PASS | Profiles/script/report units and syntax checks; real execution blocked |
| Smoke pipeline actually succeeded | BLOCKED | Docker permission / Linux unavailable |
| Real benchmark results exported | BLOCKED | No real benchmark run |
| Charts from actual collected results | BLOCKED | Plot and compare unit tests pass; no real results |
| Reliability tests implemented | PASS | Extended suite registered; Linux execution blocked |
| Supported sanitizer checks executed | BLOCKED | Native ASan/UBSan/TSan portable subset each exit 0; Linux full suite blocked |
| Baseline precedes any optimization | BLOCKED | No real baseline; no speculative optimization performed |
| Optimizations compared to baseline | BLOCKED | No baseline/profiling evidence; comparator implemented |
| Reproducible instructions and documentation | PASS | README, benchmark README, methodology, handover, analysis and results |
| Existing functionality compatible / deviations documented | BLOCKED | Portable regression units pass; Linux full test suite pending |
| Full standard/extended runs | NOT RUN | Owner-run profiles after smoke |

**Final acceptance: BLOCKED, not complete.** Linux Release build, CTest,
smoke, real artifacts and Linux sanitizer validation remain mandatory.
Run full profiles and only then report findings or justified optimization
comparisons. No commit/push was performed.
