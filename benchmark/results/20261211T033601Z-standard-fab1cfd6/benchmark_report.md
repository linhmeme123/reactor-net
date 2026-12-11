# ReactorNet benchmark report

Run: `20261211T033601Z-standard-fab1cfd6` | Recorded scenarios: 96 | Acceptable: 96

See `environment.json` for provenance and `raw/` for individual client/server data and logs.
Only acceptable scenarios enter medians; blocking with >1 persistent connection and overload intentionally retain expected request failures.
Per-run p95/p99 are histogram estimates; aggregate is median of per-run quantiles, not a pooled percentile. Min/max ranges are in aggregated/median.csv.
Client throughput includes post-deadline drain; warmup and setup excluded. CPU/RSS sampled only within measurement interval, so maxima are sampled and CPU is approximate.

| Experiment | Arch | Conn | B | Workers | Workload | Runs usable/total | req/s median [min–max] | P95 ms | P99 ms | Error % | Connect fails |
|---|---|---:|---:|---:|---|---:|---:|---:|---:|---:|---:|
| connections | blocking | 1 | 256 | 0 | echo | 3/3 | 1.79e+05 [1.77e+05–1.8e+05] | 0.00576 | 0.00998 | 0 | 0 |
| connections | blocking | 10 | 256 | 0 | echo | 3/3 | 1.75e+05 [1.69e+05–1.75e+05] | 0.00602 | 0.0102 | 0.000172 | 0 |
| connections | blocking | 100 | 256 | 0 | echo | 3/3 | 1.52e+05 [1.5e+05–1.53e+05] | 0.00691 | 0.0138 | 0.00217 | 0 |
| connections | blocking | 500 | 256 | 0 | echo | 3/3 | 1.02e+05 [1.01e+05–1.03e+05] | 0.00947 | 0.0481 | 0.0164 | 0 |
| connections | blocking | 1000 | 256 | 0 | echo | 3/3 | 7.32e+04 [7.22e+04–7.35e+04] | 0.0131 | 0.0881 | 0.0455 | 0 |
| connections | single | 1 | 256 | 0 | echo | 3/3 | 1.55e+05 [1.55e+05–1.56e+05] | 0.00691 | 0.011 | 0 | 0 |
| connections | single | 10 | 256 | 0 | echo | 3/3 | 2.25e+05 [2.22e+05–2.27e+05] | 0.0553 | 0.0696 | 0 | 0 |
| connections | single | 100 | 256 | 0 | echo | 3/3 | 3.95e+05 [3.7e+05–3.98e+05] | 0.344 | 0.451 | 0 | 0 |
| connections | single | 500 | 256 | 0 | echo | 3/3 | 4e+05 [3.92e+05–4.02e+05] | 1.31 | 1.74 | 0 | 0 |
| connections | single | 1000 | 256 | 0 | echo | 3/3 | 3.86e+05 [3.65e+05–3.86e+05] | 2.82 | 3.54 | 0 | 0 |
| connections | multi | 1 | 256 | 4 | echo | 3/3 | 2.26e+04 [2.2e+04–2.27e+04] | 0.0502 | 0.0635 | 0 | 0 |
| connections | multi | 10 | 256 | 4 | echo | 3/3 | 9.06e+04 [8.24e+04–9.07e+04] | 0.168 | 0.217 | 0 | 0 |
| connections | multi | 100 | 256 | 4 | echo | 3/3 | 1.59e+05 [1.37e+05–1.6e+05] | 0.77 | 0.934 | 0 | 0 |
| connections | multi | 500 | 256 | 4 | echo | 3/3 | 1.43e+05 [1.39e+05–1.45e+05] | 5.24 | 6.42 | 0 | 0 |
| connections | multi | 1000 | 256 | 4 | echo | 3/3 | 1.38e+05 [1.33e+05–1.42e+05] | 10.5 | 12.8 | 0 | 0 |
| payload | multi | 100 | 64 | 4 | echo | 3/3 | 1.65e+05 [1.64e+05–1.66e+05] | 0.737 | 1.02 | 0 | 0 |
| payload | multi | 100 | 256 | 4 | echo | 3/3 | 1.58e+05 [1.54e+05–1.6e+05] | 0.786 | 0.983 | 0 | 0 |
| payload | multi | 100 | 1024 | 4 | echo | 3/3 | 1.28e+05 [1.28e+05–1.28e+05] | 0.967 | 1.34 | 0 | 0 |
| payload | multi | 100 | 4096 | 4 | echo | 3/3 | 9.01e+04 [8.97e+04–9.09e+04] | 1.38 | 1.87 | 0 | 0 |
| payload | multi | 100 | 16384 | 4 | echo | 3/3 | 4.04e+04 [4.03e+04–4.04e+04] | 3.15 | 3.8 | 0 | 0 |
| payload | multi | 100 | 65536 | 4 | echo | 3/3 | 1.35e+04 [1.33e+04–1.35e+04] | 9.44 | 11 | 0 | 0 |
| workers | multi | 100 | 256 | 1 | cpu | 3/3 | 3.4e+03 [3.38e+03–3.41e+03] | 30.9 | 32.5 | 0 | 0 |
| workers | multi | 100 | 256 | 2 | cpu | 3/3 | 6.57e+03 [6.56e+03–6.61e+03] | 16.3 | 17.8 | 0 | 0 |
| workers | multi | 100 | 256 | 4 | cpu | 3/3 | 1.25e+04 [1.25e+04–1.26e+04] | 8.91 | 12.6 | 0 | 0 |
| workers | multi | 100 | 256 | 8 | cpu | 3/3 | 1.89e+04 [1.85e+04–1.92e+04] | 8 | 10.2 | 0 | 0 |
| mixed | blocking | 1 | 256 | 0 | ping | 3/3 | 1.88e+05 [1.87e+05–1.93e+05] | 0.00538 | 0.0123 | 0 | 0 |
| mixed | blocking | 1 | 256 | 0 | mixed | 3/3 | 6.73e+03 [6.57e+03–6.73e+03] | 0.303 | 0.328 | 0 | 0 |
| mixed | single | 100 | 256 | 0 | ping | 3/3 | 4.14e+05 [4.14e+05–4.16e+05] | 0.328 | 0.418 | 0 | 0 |
| mixed | single | 100 | 256 | 0 | mixed | 3/3 | 6.82e+03 [6.82e+03–6.82e+03] | 15.2 | 16 | 0 | 0 |
| mixed | multi | 100 | 256 | 4 | ping | 3/3 | 1.67e+05 [1.64e+05–1.68e+05] | 0.737 | 0.901 | 0 | 0 |
| mixed | multi | 100 | 256 | 4 | mixed | 3/3 | 2.51e+04 [2.51e+04–2.53e+04] | 4.46 | 4.98 | 0 | 0 |
| overload | multi | 100 | 256 | 1 | cpu | 3/3 | 348 [345–349] | 6.03 | 6.29 | 0.929 | 0 |

## Overload / recovery

Overload runs must have observed rejected tasks and a successful PING recovery on the same server.
- 0032-overload-multi-r1: rejected=98, recovery exit=0, acceptable=True.
- 0033-overload-multi-r2: rejected=98, recovery exit=0, acceptable=True.
- 0096-overload-multi-r3: rejected=99, recovery exit=0, acceptable=True.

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
