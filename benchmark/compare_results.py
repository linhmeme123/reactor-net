#!/usr/bin/env python3
"""Compare real, matching baseline and candidate runs without inventing measurements."""
import argparse
import csv
from collections import defaultdict
import datetime
import json
from pathlib import Path
import statistics
import uuid

from plot_results import KEYS, flatten, chart, write_csv


def compare(before,after,dest):
    envs=[json.loads((p/"environment.json").read_text()) for p in (before,after)]
    for key in ("architecture","cpu_identity","kernel","compiler","effective_cpu_count","available_cpu_count",
                "cpu_limit","memory_limit","cpu_quota_v1","cpu_period_v1","memory_limit_v1",
                "profile","selected_experiment","seed","docker"):
        if envs[0].get(key)!=envs[1].get(key):
            raise ValueError(f"Environment mismatch: {key}")
    for key in ("CMAKE_BUILD_TYPE","CMAKE_CXX_FLAGS","CMAKE_CXX_FLAGS_RELEASE","REACTORNET_SANITIZER"):
        if envs[0]["cmake"].get(key)!=envs[1]["cmake"].get(key):
            raise ValueError(f"Build flag mismatch: {key}")
    if envs[0].get("source_sha256")==envs[1].get("source_sha256"):
        raise ValueError("Source fingerprints match; this is not a before/after source change")
    sets=[]
    for p in (before,after):
        indexed={}
        for item in json.loads((p/"runs.json").read_text()):
            r=flatten(item)
            if not r["acceptable"] or r["successful"] in (None,0):
                continue
            key=tuple(r[k] for k in KEYS)+(r["repetition"],r["seed"])
            if key in indexed: raise ValueError("Duplicate run identity")
            indexed[key]=r
        sets.append(indexed)
    groups=defaultdict(list)
    for key in sets[0].keys()&sets[1].keys():
        groups[key[:-2]].append((sets[0][key],sets[1][key]))
    if not groups:
        raise ValueError("No matching acceptable measured scenarios")
    rows=[]
    for key,pairs in sorted(groups.items()):
        row=dict(zip(KEYS,key))
        row["matched_repetitions"]=len(pairs)
        for metric in ("throughput_rps","p95_ms","p99_ms","error_rate","server_cpu_percent","server_peak_rss_kib"):
            a=[x[metric] for x,y in pairs if x[metric] is not None and y[metric] is not None]
            b=[y[metric] for x,y in pairs if x[metric] is not None and y[metric] is not None]
            av=statistics.median(a) if a else None
            bv=statistics.median(b) if b else None
            row["before_"+metric]=av
            row["after_"+metric]=bv
            row["change_pct_"+metric]=(bv-av)/av*100 if av not in (0,None) and bv is not None else None
        rows.append(row)
    dest.mkdir(parents=True)
    write_csv(dest/"comparison.csv",rows,list(rows[0]))
    # Only render real matched throughput medians, by scenario index (CSV maps indices).
    series={"Before":[],"After":[]}
    for i,r in enumerate(rows,1):
        series["Before"].append((i,r["before_throughput_rps"]))
        series["After"].append((i,r["after_throughput_rps"]))
    chart(dest/"throughput_before_after.svg","Before / after throughput","Matched scenario index (CSV order)",
          "Successful req/s",series)
    lines=["# Matched benchmark comparison","",f"Before: {before}",f"After: {after}","",
           f"Matching scenario groups: {len(rows)}. Unmatched acceptable runs: "
           f"{len(sets[0].keys()-sets[1].keys())} before, {len(sets[1].keys()-sets[0].keys())} after.",
           "Medians use paired scenario/repetition/seed identities; change % is relative to before.",
           "A source change is not automatically a beneficial optimization. Check failures, environmental noise,",
           "client saturation, variability and reliability before accepting it.","",
           "- [comparison.csv](comparison.csv)","- [throughput_before_after.svg](throughput_before_after.svg)"]
    (dest/"comparison.md").write_text("\n".join(lines)+"\n")


if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("before",type=Path)
    parser.add_argument("after",type=Path)
    parser.add_argument("--output",type=Path)
    args=parser.parse_args()
    stamp=datetime.datetime.now(datetime.timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    dest=args.output or Path(__file__).resolve().parent/"results"/("compare-"+stamp+"-"+uuid.uuid4().hex[:8])
    try:
        compare(args.before.resolve(),args.after.resolve(),dest.resolve())
    except (OSError,ValueError,KeyError) as exc:
        parser.exit(1,f"compare: {exc}\n")
    print(dest.resolve())
