# ReactorNet — Milestone 5 engineering handover

## Scope

Implement fair performance baselines, repeatable tests and controlled
measurement/reporting. Reactor ownership, message ordering, connection IDs,
bounded tasks and completion eventfd remain intact. No measured performance
claims yet and no speculative optimization.

## Architecture

- `reactor-net`, `reactor-net-epoll`: one reactor + configurable worker pool.
- `reactor-net-single`: same ReactorServer/Connection implementation with
  direct handler execution and no workers or eventfd.
- `reactor-net-blocking`: one blocking connection at a time, same RNP logic.
- `reactor-net-raw-echo`: historical baseline from 10e7d60, excluded from RNP
  comparison. `tests/test_echo.sh` points to this historical target.
- `rnp_core`, `reactor_core`, and `benchmark_core` static libraries share source compilation;
  existing protocol/echo clients and original test targets are retained.

Runtime flags (all servers except historical raw echo):

| Flag | Default | Constraint |
|---|---:|---|
| positional port / --port | 8080 | positional 1..65535; named port 0 selects ephemeral |
| --workers | 4 | 1..256, only multi-worker uses it |
| --max-inflight | 128 | 1..65536, multi-worker only |
| --queue-capacity | 128 | 1..65536, multi-worker only |
| --max-connections | 10000 | 1..10000; blocking serves at most one |
| --log-level | info | info or quiet |
| --benchmark-cpu-rounds | disabled | 1..10000000, binds loopback only |
| --metrics | none | path to final JSON counters |

Normal production RNP remains unchanged. CPU benchmark extension and port 0
are explicit opt-ins; no new unbounded queue. A signal stops the reactor,
joins queued tasks and closes sockets. It does not guarantee network response
draining. Pending completions/outputs discarded at shutdown are reported.

## Run and verify

```sh
docker compose up -d --build
docker compose exec dev bash
cd /workspace
./scripts/milestone5.sh smoke
./scripts/milestone5.sh sanitizers
./scripts/milestone5.sh standard
# Optional high-load/soak:
./scripts/milestone5.sh extended
```

See [benchmark README](../benchmark/README.md), [methodology](benchmark_methodology.md),
[validation](benchmark_results.md), [performance analysis](performance_analysis.md),
and [audit checklist](milestone_5_plan.md).

## Reliability coverage

Original tests still exercise fragmented frames, pipelines, maximum payload,
partial writes, malformed headers, half-close, slow reader and concurrency.
New tests include independently checked CPU digest and normal-protocol
isolation, equivalent baselines, count/duration/warmup, benchmark response
corruption/truncation/timeout, bounded queue/in-flight overload and recovery,
max connections, RST while workers execute, observed stale completion and
FD reuse, repeated connection churn/RSS guard, SIGINT/SIGTERM during queued
work, concurrent eventfd producers, and report schema/aggregation. An optional sustained 600 s reliability exercise is documented in benchmark_results.md. Release test assertions remain enabled
with -UNDEBUG. ASan/UBSan/TSan use separate Debug build dirs; official runs
are unsanitized Release. Native partial verification is not Linux CTest.

## Git handover

No changes were committed/pushed. Existing uncommitted Milestone 4 changes
were preserved. Suggested logical commit sequence after review:
- `feat: add comparable RNP server baselines and runtime instrumentation`
- `feat: add repeatable benchmark client, profiles and reporting`
- `test: validate overload, stale completions and benchmark accounting`
- `docs: record measured benchmark findings and validation`

Do not mark the final validation commit as passing until actual Linux
smoke, CTest and supported sanitizers succeed. Keep benchmark CSV/JSON/SVG
and environment provenance selected for portfolio evidence; omit build
directories, temporary logs and perf dumps. No fabricated data in repo.
