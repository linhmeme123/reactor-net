#!/usr/bin/env python3
"""Real-server overload, stale completion, descriptor reuse, resource and stop tests."""
import contextlib
import os
from pathlib import Path
import re
import signal
import socket
import struct
import sys
import time
import unittest
from milestone5_helpers import Server,frame,response


class ReliabilityTests(unittest.TestCase):
    def server(self,*flags):
        s=Server(EXE,*flags); self.addCleanup(s.close); return s

    def exercise_overload(self,limit,queue):
        s=self.server("--workers","1","--max-inflight",str(limit),"--queue-capacity",str(queue),
                      "--benchmark-cpu-rounds","10000000","--log-level","quiet")
        successes=0
        with contextlib.ExitStack() as stack:
            peers=[stack.enter_context(s.connect()) for _ in range(24)]
            time.sleep(.05)
            for p in peers:
                try: p.sendall(frame(5,b"load"))
                except (ConnectionResetError,BrokenPipeError): pass
            for p in peers:
                try: result=response(p)
                except (EOFError,ConnectionResetError,BrokenPipeError): continue
                self.assertEqual(result[0],5)
                self.assertEqual(len(result[1]),8)
                successes+=1
        self.assertGreater(successes,0)
        self.assertLess(successes,24)
        s.ping()
        m=s.stop()
        self.assertGreater(m["rejected"],0)
        self.assertLessEqual(m["peak_inflight"],limit)
        self.assertGreater(m["peak_inflight"],0)
        self.assertLessEqual(m["peak_task_queue"],queue)
        self.assertEqual(m["submitted"],m["completed"])
        self.assertEqual(m["inflight"],0)
        return m

    def test_global_inflight_limit(self):
        m=self.exercise_overload(1,8)
        self.assertEqual(m["peak_inflight"],1)

    def test_queue_saturation_and_recovery(self):
        m=self.exercise_overload(64,1)
        self.assertEqual(m["peak_task_queue"],1)
        self.assertLess(m["peak_inflight"],64)

    def test_stale_completion_and_fd_reuse(self):
        s=self.server("--workers","1","--benchmark-cpu-rounds","10000000")
        for _ in range(8):
            with s.connect() as p:
                p.sendall(frame(1))
                self.assertEqual(response(p),(2,b""))
                p.sendall(frame(5,b"abort during CPU task"))
                time.sleep(.005)
                p.setsockopt(socket.SOL_SOCKET,socket.SO_LINGER,struct.pack("ii",1,0))
            # Old completion must never be sent to a new peer even if its FD is reused.
            time.sleep(.005)
            with s.connect() as fresh:
                fresh.sendall(frame(3,b"new connection"))
                self.assertEqual(response(fresh),(3,b"new connection"))
                fresh.sendall(frame(1))
                self.assertEqual(response(fresh),(2,b""))
        time.sleep(.2)
        m=s.stop()
        self.assertGreater(m["stale"],0,"No stale completion observed; intended race not exercised")
        fd_ids=re.findall(r"Client connected. FD: (\d+), ID: (\d+)",s.log.read_text())
        self.assertEqual(len({ident for _,ident in fd_ids}),len(fd_ids))
        self.assertLess(len({fd for fd,_ in fd_ids}),len(fd_ids),"No FD reuse observed")
        self.assertEqual(m["accepted"],m["closed"])

    def test_connection_count_limit(self):
        s=self.server("--max-connections","1","--log-level","quiet")
        with s.connect() as p:
            p.sendall(frame(1))
            self.assertEqual(response(p),(2,b""))
            with s.connect() as other:
                try:
                    other.sendall(frame(1))
                    self.assertEqual(other.recv(1),b"")
                except (ConnectionResetError,BrokenPipeError):
                    pass
        time.sleep(.1)
        s.ping()
        m=s.stop()
        self.assertEqual(m["peak_connections"],1)
        self.assertGreater(m["rejected_connections"],0)

    def test_reconnect_fd_and_sampled_rss_growth(self):
        s=self.server("--log-level","quiet")
        proc=Path("/proc")/str(s.proc.pid)
        def fds(): return len(list((proc/"fd").iterdir()))
        def rss():
            return int(next(line.split()[1] for line in (proc/"status").read_text().splitlines()
                            if line.startswith("VmRSS:")))
        def churn(n):
            payload=b"X"*65536
            for i in range(n):
                with s.connect() as p:
                    p.sendall(frame(3,payload))
                    self.assertEqual(response(p),(3,payload))
        def settle(target):
            until=time.monotonic()+4
            while time.monotonic()<until and fds()!=target: time.sleep(.02)
            self.assertEqual(fds(),target,"FD count did not return to baseline")
        baseline=fds()
        churn(30); settle(baseline); first=rss()
        for _ in range(3):
            churn(100); settle(baseline)
        # Sustained persistent traffic, then check resource return after disconnect.
        # Optional explicit 600-second run (invoke Python directly, not CTest timeout).
        seconds=int(os.environ.get("REACTORNET_SOAK_SECONDS","5"))
        self.assertGreaterEqual(seconds,1)
        self.assertLessEqual(seconds,3600)
        payload=b"z"*65536
        with s.connect() as peer:
            until=time.monotonic()+seconds
            while time.monotonic()<until:
                peer.sendall(frame(3,payload))
                self.assertEqual(response(peer),(3,payload))
        settle(baseline)
        last=rss()
        # ASan deliberately retains quarantined allocations; normal RSS threshold applies
        # only to unsanitized builds. Other checks and sanitizer diagnostics still run.
        if not any(part in ("build-address","build-thread","build-undefined") for part in EXE.parts):
            self.assertLessEqual(last-first,32768,f"RSS growth {last-first} KiB")
        m=s.stop()
        self.assertEqual(m["accepted"],m["closed"])

    def test_shutdown_while_worker_busy(self):
        for sig in (signal.SIGINT,signal.SIGTERM):
            with self.subTest(sig=sig):
                s=self.server("--workers","1","--benchmark-cpu-rounds","10000000","--log-level","quiet")
                with s.connect() as p:
                    p.sendall(frame(1))
                    self.assertEqual(response(p),(2,b""))
                    p.sendall(frame(5,b"pending"))
                    time.sleep(.005)
                    m=s.stop(sig)
                    # Shutdown drains worker tasks only, not pending network output.
                    self.assertGreaterEqual(m["submitted"],2,"CPU request was not submitted before stop")
                    self.assertEqual(m["submitted"],m["completed"])
                    self.assertEqual(m["active"],0)
                    self.assertEqual(m["inflight"],0)
                    self.assertEqual(m["accepted"],m["closed"])


if __name__=="__main__":
    EXE=Path(sys.argv[1]).resolve()
    unittest.main(argv=[sys.argv[0]],verbosity=2)
