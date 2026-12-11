#!/usr/bin/env python3
"""Generate CSV, SVG and Markdown directly from real run JSON; stdlib only."""
import argparse
import csv
import html
import json
import math
from pathlib import Path
import statistics

KEYS = ("experiment","architecture","connections","payload","workers","workload","inflight",
        "queue","cpu_rounds","duration","warmup","timeout")
METRICS = ("attempted","successful","failed","timed_out","invalid_responses","connection_failures","duration_s",
           "throughput_rps","network_mib_s","error_rate","min_ms","mean_ms","p50_ms","p90_ms",
           "p95_ms","p99_ms","max_ms","ping_p95_ms","cpu_p95_ms",
           "server_cpu_percent","server_mean_rss_kib","server_peak_rss_kib","server_peak_fds",
           "server_peak_threads","server_user_s","server_system_s","server_voluntary",
           "server_involuntary","client_cpu_percent","client_peak_rss_kib","client_peak_fds",
           "rejected","peak_inflight","peak_task_queue","peak_completion_queue","stale",
           "recovery_rps")


def flatten(run):
    m=(run.get("client") or {}).get("measurement",{})
    srv=run.get("server_resources",{})
    cli=run.get("client_resources",{})
    counters=run.get("server_metrics",{})
    row={k:run.get(k) for k in (*KEYS,"repetition","seed","path","timestamp","server_exit",
                                "client_exit","expected_failures","acceptable","error")}
    row.update({k:m.get(k) for k in METRICS})
    row.update({k:m.get("latency",{}).get(k) for k in
                ("min_ms","mean_ms","p50_ms","p90_ms","p95_ms","p99_ms","max_ms")})
    for t in ("ping","cpu"):
        row[t+"_p95_ms"]=m.get("by_type",{}).get(t,{}).get("latency",{}).get("p95_ms")
    for pref,data in (("server",srv),("client",cli)):
        for k in ("cpu_percent","mean_rss_kib","peak_rss_kib","peak_fds","peak_threads"):
            row[pref+"_"+k]=data.get(k)
    for k in ("user_s","system_s","voluntary","involuntary"):
        row["server_"+k]=srv.get("delta_"+k)
    for k in ("rejected","peak_inflight","peak_task_queue","peak_completion_queue","stale"):
        row[k]=counters.get(k)
    row["recovery_rps"]=(run.get("recovery") or {}).get("measurement",{}).get("throughput_rps")
    return row


def write_csv(path, rows, fields):
    with path.open("w",newline="") as out:
        writer=csv.DictWriter(out,fieldnames=fields,extrasaction="ignore")
        writer.writeheader()
        writer.writerows(rows)


def aggregate(rows):
    groups={}
    for row in rows:
        groups.setdefault(tuple(row[k] for k in KEYS),[]).append(row)
    result=[]
    for key,group in groups.items():
        row=dict(zip(KEYS,key))
        row["runs"]=len(group)
        row["acceptable_runs"]=sum(r.get("acceptable") is True for r in group)
        valid=[r for r in group if r.get("acceptable") is True and r.get("attempted") is not None]
        row["measured_runs"]=len(valid)
        for metric in METRICS:
            vals=[r[metric] for r in valid if r.get(metric) is not None and math.isfinite(r[metric])]
            for suffix,value in (("median",statistics.median(vals) if vals else None),
                                 ("min",min(vals) if vals else None),("max",max(vals) if vals else None)):
                row[f"{metric}_{suffix}"]=value
        result.append(row)
    return result


PALETTE=("#2563eb","#c2410c","#15803d","#7e22ce","#be123c","#0369a1")


def chart(path,title,xlabel,ylabel,series):
    """Categorical x-axis, actual median points; missing values are not zero."""
    series={name:dict(values) for name,values in series.items() if values}
    xs=sorted({x for values in series.values() for x,y in values.items() if y is not None})
    ys=[y for values in series.values() for y in values.values() if y is not None and math.isfinite(y)]
    if not xs or not ys:
        return False
    w,h=900,540
    left,right,top,bottom=92,860,72,370
    ymax=max(ys)*1.12 or 1
    def xp(x): return (left+right)/2 if len(xs)==1 else left+(right-left)*xs.index(x)/(len(xs)-1)
    def yp(y): return bottom-(bottom-top)*y/ymax
    def esc(value): return html.escape(str(value))
    def label(x,y,txt,anchor="start",size=13,fill="#334155"):
        return f'<text x="{x:.1f}" y="{y:.1f}" text-anchor="{anchor}" font-size="{size}" fill="{fill}">{esc(txt)}</text>'
    def line(x1,y1,x2,y2,color,width=1):
        return f'<line x1="{x1:.2f}" y1="{y1:.2f}" x2="{x2:.2f}" y2="{y2:.2f}" stroke="{color}" stroke-width="{width}"/>'
    svg=[f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}" font-family="Arial,sans-serif">',
         '<rect width="900" height="540" fill="white"/>',label(30,34,title,size=24,fill="#0f172a"),
         label(30,53,"Median across acceptable runs · categorical x spacing · missing data omitted",size=12),
         label(left,top-9,ylabel)]
    for i in range(6):
        v=ymax*i/5
        y=yp(v)
        svg.extend([line(left,y,right,y,"#e2e8f0"),label(left-10,y+4,f"{v:,.3g}","end")])
    svg.extend([line(left,top,left,bottom,"#64748b"),line(left,bottom,right,bottom,"#64748b")])
    for x in xs:
        svg.extend([line(xp(x),bottom,xp(x),bottom+5,"#64748b"),label(xp(x),bottom+20,x,"middle")])
    svg.append(label((left+right)/2,bottom+42,xlabel,"middle",14))
    for i,(name,values) in enumerate(series.items()):
        color=PALETTE[i%len(PALETTE)]
        prev=None
        for x in xs:
            v=values.get(x)
            if v is None: prev=None; continue
            pt=(xp(x),yp(v))
            if prev: svg.append(line(*prev,*pt,color,2.5))
            svg.append(f'<circle cx="{pt[0]:.2f}" cy="{pt[1]:.2f}" r="4.5" fill="{color}"><title>{esc(name)}: {v:.5g}</title></circle>')
            prev=pt
        lx=left+((i%3)*260); ly=440+(i//3)*24
        svg.extend([line(lx,ly-4,lx+20,ly-4,color,3),label(lx+27,ly,name,size=12)])
    svg.append("</svg>")
    path.write_text("\n".join(svg)+"\n")
    return True


def generate(run):
    raw=json.loads((run/"runs.json").read_text())
    rows=[flatten(r) for r in raw]
    aggregated=aggregate(rows)
    dest=run/"aggregated"; dest.mkdir(exist_ok=True)
    charts=run/"charts"; charts.mkdir(exist_ok=True)
    write_csv(run/"summary.csv",rows,list(rows[0].keys()) if rows else KEYS)
    write_csv(dest/"median.csv",aggregated,list(aggregated[0].keys()) if aggregated else KEYS)
    written=[]
    def draw(name,title,experiment,x,metric,ylabel,group=lambda r:r["architecture"],scale=1):
        series={}
        for r in aggregated:
            if r["experiment"]!=experiment: continue
            value=r.get(metric+"_median")
            if value is not None:
                series.setdefault(group(r),[]).append((r[x],value*scale))
        if chart(charts/(name+".svg"),title,x.replace("_"," ").title(),ylabel,series):
            written.append(name+".svg")
    draw("throughput_connections","Throughput vs concurrent connections","connections","connections","throughput_rps","Successful req/s")
    draw("p95_connections","P95 latency vs concurrent connections","connections","connections","p95_ms","Milliseconds")
    draw("p99_connections","P99 latency vs concurrent connections","connections","connections","p99_ms","Milliseconds")
    draw("throughput_workers","CPU workload throughput vs workers","workers","workers","throughput_rps","Successful req/s")
    draw("throughput_payload","ECHO throughput vs payload size","payload","payload","throughput_rps","Successful req/s")
    draw("cpu_connections","Server CPU vs concurrent connections","connections","connections","server_cpu_percent","CPU % (100% = one core)")
    draw("memory_connections","Peak sampled RSS vs concurrent connections","connections","connections","server_peak_rss_kib","MiB",scale=1/1024)
    draw("error_connections","Request errors vs concurrent connections","connections","connections","error_rate","Error rate %",scale=100)
    draw("mixed_ping_latency","PING P95: alone vs with CPU requests","mixed","workload","ping_p95_ms","Milliseconds")
    def fmt(value):
        return "—" if value is None else f"{value:,.3g}"
    lines=["# ReactorNet benchmark report","",
           f"Run: `{run.name}` | Recorded scenarios: {len(rows)} | Acceptable: {sum(r.get('acceptable') is True for r in rows)}",
           "", "See `environment.json` for provenance and `raw/` for individual client/server data and logs.",
           "Only acceptable scenarios enter medians; blocking with >1 persistent connection and overload intentionally retain expected request failures.",
           "Per-run p95/p99 are histogram estimates; aggregate is median of per-run quantiles, not a pooled percentile. Min/max ranges are in aggregated/median.csv.",
           "Client throughput includes post-deadline drain; warmup and setup excluded. CPU/RSS sampled only within measurement interval, so maxima are sampled and CPU is approximate.",
           "", "| Experiment | Arch | Conn | B | Workers | Workload | Runs usable/total | req/s median [min–max] | P95 ms | P99 ms | Error % | Connect fails |",
           "|---|---|---:|---:|---:|---|---:|---:|---:|---:|---:|---:|"]
    for r in aggregated:
        vals=[r[k] for k in ("experiment","architecture","connections","payload","workers","workload")]
        err=r["error_rate_median"]
        lines.append("| "+" | ".join(map(str,vals))+f" | {r['measured_runs']}/{r['runs']} | "
                     f"{fmt(r['throughput_rps_median'])} [{fmt(r['throughput_rps_min'])}–{fmt(r['throughput_rps_max'])}] | "
                     f"{fmt(r['p95_ms_median'])} | {fmt(r['p99_ms_median'])} | "
                     f"{fmt(None if err is None else err*100)} | {fmt(r['connection_failures_median'])} |")
    lines.extend(["","## Overload / recovery","",
                  "Overload runs must have observed rejected tasks and a successful PING recovery on the same server."])
    for r in raw:
        if r["experiment"]=="overload":
            lines.append(f"- {r['path']}: rejected={r.get('server_metrics',{}).get('rejected','missing')}, recovery exit={r.get('recovery_exit')}, acceptable={r.get('acceptable')}.")
    lines.extend(["","## Unexpected failures",""])
    unexpected=[r for r in rows if not r.get("acceptable")]
    lines.extend([f"- {r['path']}: server={r['server_exit']}, client={r['client_exit']}, {r['error'] or 'unexpected status/failed recovery or metrics invariant'}" for r in unexpected] or ["None among recorded runs."])
    lines.extend(["","## Charts",""]+[f"- [{name}](charts/{name})" for name in written])
    lines.extend(["","No before/after chart is produced unless a real optimization comparison has been collected.",
                  "Do not use smoke results as representative portfolio measurements. Inspect client CPU, cgroup limits, errors and repetitions before interpreting relative performance."])
    (run/"benchmark_report.md").write_text("\n".join(lines)+"\n")


if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("run",type=Path)
    try:
        generate(parser.parse_args().run.resolve())
    except (OSError,ValueError,KeyError,TypeError) as exc:
        parser.exit(1,f"report: {exc}\n")
