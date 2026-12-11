"""Pure reporting/orchestration tests; fixtures are NOT collected performance data."""
import csv
import json
from pathlib import Path
import tempfile
import unittest
import sys

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"benchmark"))
from run_benchmarks import scenarios, validate_client_result
from plot_results import generate
from monitor_resources import summarize
from compare_results import compare


class PipelineTests(unittest.TestCase):
    def test_profile_coverage(self):
        for name in ("smoke","standard","extended"):
            cfg=json.loads((ROOT/"benchmark"/"configs"/(name+".json")).read_text())
            cases=list(scenarios(cfg))
            self.assertEqual({s["architecture"] for s in cases if s["experiment"]=="connections"},
                             {"blocking","single","multi"})
            self.assertEqual({s["connections"] for s in cases if s["experiment"]=="connections"},
                             set(cfg["connections"]))
            self.assertEqual({s["workers"] for s in cases if s["experiment"]=="workers"},set(cfg["workers"]))
            self.assertEqual({s["payload"] for s in cases if s["experiment"]=="payload"},set(cfg["payloads"]))
            self.assertEqual(sum(s["experiment"]=="overload" for s in cases),1)

    def test_counters_invariant(self):
        m=dict(attempted=2,successful=1,failed=1,timed_out=0,invalid_responses=0,
               connected=2,connection_failures=0,latency={"count":1},by_type={"echo":{"attempted":2}})
        data={"warmup":m.copy(),"measurement":m.copy()}
        s={"warmup":1,"connections":2,"experiment":"connections"}
        validate_client_result(data,s)
        data["measurement"]["invalid_responses"]=1
        with self.assertRaisesRegex(RuntimeError,"invalid response"):
            validate_client_result(data,s)
        data["measurement"]["invalid_responses"]=0
        data["measurement"]["timed_out"]=1
        with self.assertRaisesRegex(RuntimeError,"accounting invariant"):
            validate_client_result(data,s)

    def test_actual_schema_and_failure_retention(self):
        # Explicit synthetic unit fixtures. Nothing is emitted into benchmark/results.
        cfg=json.loads((ROOT/"benchmark"/"configs"/"smoke.json").read_text())
        base=next(iter(scenarios(cfg)))
        fixture=dict(base,repetition=1,seed=1,path="test",timestamp="unit-test",
                     server_exit=0,client_exit=0,expected_failures=False,acceptable=True,
                     error=None,client={"measurement":{"attempted":6,"successful":6,"failed":0,
                         "timed_out":0,"throughput_rps":3,"error_rate":0,
                         "latency":{"p95_ms":4,"p99_ms":5}}})
        f2=json.loads(json.dumps(fixture))
        f2.update(repetition=2,path="test2")
        f2["client"]["measurement"].update(throughput_rps=9)
        failed=dict(fixture,repetition=3,path="failed",acceptable=False,error="fixture startup failure",
                    client=None,server_exit=1,client_exit=None)
        with tempfile.TemporaryDirectory() as tmp:
            run=Path(tmp)
            (run/"runs.json").write_text(json.dumps([fixture,f2,failed]))
            generate(run)
            self.assertTrue((run/"charts"/"throughput_connections.svg").is_file())
            self.assertFalse((run/"charts"/"cpu_connections.svg").exists())
            with (run/"aggregated"/"median.csv").open() as f:
                median=next(csv.DictReader(f))
            self.assertEqual(float(median["throughput_rps_median"]),6)
            self.assertEqual(int(median["measured_runs"]),2)
            self.assertEqual(int(median["runs"]),3)
            self.assertIn("fixture startup failure",(run/"benchmark_report.md").read_text())
            with (run/"summary.csv").open() as f:
                self.assertEqual(len(list(csv.DictReader(f))),3)

    def test_before_after_matches_repetition_and_seed(self):
        case=next(iter(scenarios(json.loads((ROOT/"benchmark"/"configs"/"smoke.json").read_text()))))
        fixture=dict(case,repetition=1,seed=1,path="unit",acceptable=True,client={
            "measurement":{"successful":1,"throughput_rps":2,"latency":{"p95_ms":4}}})
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp)
            a,b=root/"before",root/"after"
            a.mkdir(); b.mkdir()
            for idx,directory in enumerate((a,b)):
                item=json.loads(json.dumps(fixture))
                item["client"]["measurement"]["throughput_rps"]=2+idx
                (directory/"runs.json").write_text(json.dumps([item]))
                (directory/"environment.json").write_text(json.dumps({
                    "source_sha256":str(idx),"cmake":{"CMAKE_BUILD_TYPE":"Release"}}))
            dest=root/"comparison"
            compare(a,b,dest)
            with (dest/"comparison.csv").open() as f:
                result=next(csv.DictReader(f))
            self.assertEqual(float(result["change_pct_throughput_rps"]),50)
            self.assertTrue((dest/"throughput_before_after.svg").is_file())
            with self.assertRaisesRegex(ValueError,"fingerprints match"):
                compare(a,a,root/"should_not_exist")

    def test_resource_window(self):
        def row(t,user,system,rss):
            return dict(t=t,user_s=user,system_s=system,rss_kib=rss,threads=2,fds=4,
                        voluntary=10,involuntary=2)
        sample=[row(0,0,0,100),row(1,1,0,200),row(2,2,1,400),row(3,4,1,800)]
        m=summarize(sample,1,2)
        self.assertEqual(m["cpu_percent"],200)
        self.assertEqual(m["peak_rss_kib"],400)
        self.assertEqual(m["mean_rss_kib"],300)


if __name__=="__main__":
    unittest.main(verbosity=2)
