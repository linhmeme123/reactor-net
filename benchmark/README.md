# ReactorNet benchmark runner

Run from the repository root inside the existing Ubuntu development container.

```sh
docker compose up -d --build
docker compose exec dev bash
cd /workspace
./scripts/milestone5.sh smoke
```

The script configures and builds `build-release/` without modifying `build/`.
Smoke runs CTest and all small benchmark scenarios, exporting measurements and
reports. No Python third-party packages are required. If a prerequisite is
unavailable, it exits nonzero; do not treat a partial run as a pass.

```sh
./scripts/milestone5.sh build
./scripts/milestone5.sh test
./scripts/milestone5.sh reliability
./scripts/milestone5.sh sanitizers
# optional sustained reliability workload (container):
REACTORNET_SOAK_SECONDS=600 python3 tests/test_milestone5_reliability.py build-release/reactor-net
./scripts/milestone5.sh standard
./scripts/milestone5.sh standard --experiment workers
./scripts/milestone5.sh extended
./scripts/milestone5.sh report benchmark/results/<run-id>
./scripts/milestone5.sh compare benchmark/results/<baseline> benchmark/results/<candidate>
```

`standard` is the intended portfolio profile; `extended` may take hours.
Use `JOBS=4` to cap build parallelism. `--experiment connections|payload|
workers|mixed|overload|soak` selects an experiment family from a profile.
`--seed N` sets initial seed; each repeat increments it. `--results PATH`
changes output parent. The benchmark script independently validates Release
build, executable paths, file descriptor limits and memory estimate, records
effective CPU count and does not change limits.

## Manual exploration

In one terminal (Linux):

```sh
./build-release/reactor-net-epoll --port 9090 --workers 4 \
  --max-inflight 512 --queue-capacity 512 --log-level quiet \
  --benchmark-cpu-rounds 100000 --metrics /tmp/reactornet-server.json
```

In another:

```sh
./build-release/benchmark_client --host 127.0.0.1 --port 9090 \
  --connections 100 --duration 10 --warmup 2 --type mixed \
  --payload-size 256 --timeout 2000 --seed 12345 --cpu-rounds 100000 \
  --output /tmp/reactornet-client.json
```

Send SIGINT/SIGTERM to the server to write its final metrics. For a fair
comparison, use automation instead of manual runs. `--requests TOTAL` is
mutually exclusive with `--duration SEC`. `--help` lists client/server flags.

## Outputs

```text
benchmark/results/<UTC-timestamp>-<profile>-<id>/
  environment.json
  runs.json
  raw/<scenario-id>/
    scenario.json
    client.json
    server.json
    client_resources.json
    server_resources.json
    client_exit.json
    client.log
    server.log
    client_recovery.json         # overload only
  summary.csv
  aggregated/median.csv
  charts/*.svg
  benchmark_report.md
```

Every run has a unique directory. Raw results remain available if a scenario
fails. Expected blocking/overload errors are retained; other errors are
flagged. Zero sample latency is null, not 0 ms. No fake chart is generated
for missing data. Compare only measured, matching baseline/candidate runs
with different source fingerprints. Read [methodology](../docs/benchmark_methodology.md)
and [validation](../docs/benchmark_results.md).

Commit selected environment JSON, runs/raw measurement JSON, summary and
aggregate CSV, charts and Markdown report for reproducibility. Build outputs,
temporary files, *.log and large perf dumps should remain local. Do not
commit a synthetic unit-test fixture or claim it is measured performance.
