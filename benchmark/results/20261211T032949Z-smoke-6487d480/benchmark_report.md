# ReactorNet benchmark report

Run: `20261211T032949Z-smoke-6487d480` | Recorded scenarios: 17 | Acceptable: 17

See `environment.json` for provenance and `raw/` for individual client/server data and logs.
Only acceptable scenarios enter medians; blocking with >1 persistent connection and overload intentionally retain expected request failures.
Per-run p95/p99 are histogram estimates; aggregate is median of per-run quantiles, not a pooled percentile. Min/max ranges are in aggregated/median.csv.
Client throughput includes post-deadline drain; warmup and setup excluded. CPU/RSS sampled only within measurement interval, so maxima are sampled and CPU is approximate.

| Experiment | Arch | Conn | B | Workers | Workload | Runs usable/total | req/s median [min–max] | P95 ms | P99 ms | Error % | Connect fails |
|---|---|---:|---:|---:|---|---:|---:|---:|---:|---:|---:|
| connections | blocking | 1 | 64 | 0 | echo | 1/1 | 1.8e+05 [1.8e+05–1.8e+05] | 0.00576 | 0.0102 | 0 | 0 |
| connections | blocking | 10 | 64 | 0 | echo | 1/1 | 1.59e+05 [1.59e+05–1.59e+05] | 0.00704 | 0.0148 | 0.00283 | 0 |
| connections | single | 1 | 64 | 0 | echo | 1/1 | 1.42e+05 [1.42e+05–1.42e+05] | 0.00717 | 0.0195 | 0 | 0 |
| connections | single | 10 | 64 | 0 | echo | 1/1 | 2.26e+05 [2.26e+05–2.26e+05] | 0.0573 | 0.0778 | 0 | 0 |
| connections | multi | 1 | 64 | 4 | echo | 1/1 | 2.13e+04 [2.13e+04–2.13e+04] | 0.0625 | 0.1 | 0 | 0 |
| connections | multi | 10 | 64 | 4 | echo | 1/1 | 9.13e+04 [9.13e+04–9.13e+04] | 0.168 | 0.213 | 0 | 0 |
| payload | multi | 10 | 64 | 4 | echo | 1/1 | 8.89e+04 [8.89e+04–8.89e+04] | 0.18 | 0.25 | 0 | 0 |
| payload | multi | 10 | 256 | 4 | echo | 1/1 | 8.88e+04 [8.88e+04–8.88e+04] | 0.176 | 0.225 | 0 | 0 |
| workers | multi | 10 | 64 | 1 | cpu | 1/1 | 3.44e+03 [3.44e+03–3.44e+03] | 3.08 | 3.21 | 0 | 0 |
| workers | multi | 10 | 64 | 2 | cpu | 1/1 | 6.42e+03 [6.42e+03–6.42e+03] | 1.61 | 2.16 | 0 | 0 |
| mixed | blocking | 1 | 64 | 0 | ping | 1/1 | 1.88e+05 [1.88e+05–1.88e+05] | 0.00563 | 0.0113 | 0 | 0 |
| mixed | blocking | 1 | 64 | 0 | mixed | 1/1 | 6.58e+03 [6.58e+03–6.58e+03] | 0.319 | 0.426 | 0 | 0 |
| mixed | single | 10 | 64 | 0 | ping | 1/1 | 2.38e+05 [2.38e+05–2.38e+05] | 0.0543 | 0.0635 | 0 | 0 |
| mixed | single | 10 | 64 | 0 | mixed | 1/1 | 6.42e+03 [6.42e+03–6.42e+03] | 1.77 | 2.36 | 0 | 0 |
| mixed | multi | 10 | 64 | 4 | ping | 1/1 | 7.68e+04 [7.68e+04–7.68e+04] | 0.229 | 0.328 | 0 | 0 |
| mixed | multi | 10 | 64 | 4 | mixed | 1/1 | 2.28e+04 [2.28e+04–2.28e+04] | 0.754 | 0.868 | 0 | 0 |
| overload | multi | 10 | 64 | 1 | cpu | 1/1 | 320 [320–320] | 6.68 | 7.6 | 1.23 | 0 |

## Overload / recovery

Overload runs must have observed rejected tasks and a successful PING recovery on the same server.
- 0017-overload-multi-r1: rejected=8, recovery exit=0, acceptable=True.

## Unexpected failures

None among recorded runs.

## Charts

- [throughput_connections.svg](charts/throughput_connections.svg)
- [p95_connections.svg](charts/p95_connections.svg)
- [p99_connections.svg](charts/p99_connections.svg)
- [throughput_workers.svg](charts/throughput_workers.svg)
- [throughput_payload.svg](charts/throughput_payload.svg)
- [cpu_connections.svg](charts/cpu_connections.svg)
- [memory_connections.svg](charts/memory_connections.svg)
- [error_connections.svg](charts/error_connections.svg)
- [mixed_ping_latency.svg](charts/mixed_ping_latency.svg)

No before/after chart is produced unless a real optimization comparison has been collected.
Do not use smoke results as representative portfolio measurements. Inspect client CPU, cgroup limits, errors and repetitions before interpreting relative performance.
