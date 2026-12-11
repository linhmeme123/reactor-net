#!/usr/bin/env python3
"""Same wire behavior across all compared architectures, and real benchmark CLI."""
from pathlib import Path
import socket
import sys
import unittest
from milestone5_helpers import Server,frame,response,digest,run_bench


class BaselineTests(unittest.TestCase):
    def server(self,exe,*flags):
        s=Server(exe,*flags); self.addCleanup(s.close); return s

    def test_shared_protocol_and_cpu_extension(self):
        payload=b"aBc\x00\xff"
        rounds=1000
        expected=digest(payload,rounds)
        for exe in SERVERS:
            with self.subTest(exe=exe.name):
                s=self.server(exe,"--log-level","quiet","--benchmark-cpu-rounds",str(rounds))
                with s.connect() as peer:
                    for kind,body,want in ((1,b"",(2,b"")),(3,payload,(3,payload)),
                          (4,payload,(4,b"ABC\x00\xff")),(5,payload,(5,expected)),
                          (3,b"z"*65536,(3,b"z"*65536))):
                        req=frame(kind,body)
                        peer.sendall(req[:3]); peer.sendall(req[3:])
                        self.assertEqual(response(peer),want)
                    peer.shutdown(socket.SHUT_WR)
                    self.assertEqual(peer.recv(1),b"")
                m=s.stop()
                self.assertEqual(m["submitted"],5)
                self.assertEqual(m["completed"],5)
                self.assertEqual(m["accepted"],m["closed"])
                self.assertGreater(m["bytes_received"],65536)

    def test_extension_disabled_by_default(self):
        for exe in SERVERS:
            with self.subTest(exe=exe.name):
                s=self.server(exe,"--log-level","quiet")
                with s.connect() as peer:
                    peer.sendall(frame(5,b"test"))
                    peer.shutdown(socket.SHUT_WR)
                    try:
                        self.assertEqual(peer.recv(1),b"")
                    except ConnectionResetError:
                        pass
                s.ping()
                m=s.stop()
                self.assertGreaterEqual(m["protocol_errors"],1)

    def test_benchmark_count_duration_mixed_and_blocking_limit(self):
        for exe in SERVERS:
            with self.subTest(exe=exe.name):
                s=self.server(exe,"--benchmark-cpu-rounds","1000","--log-level","quiet")
                rc,data=run_bench(CLIENT,s,"--requests","24","--type","mixed",
                                  "--cpu-rounds","1000","--seed","17")
                self.assertEqual(rc,0,data)
                self.assertEqual(data["measurement"]["successful"],24)
                self.assertEqual(data["measurement"]["by_type"]["ping"]["attempted"],12)
                self.assertEqual(data["measurement"]["by_type"]["cpu"]["attempted"],12)
                rc,data=run_bench(CLIENT,s,"--duration","1","--connections","2",
                                  "--type","echo","--warmup","1","--timeout","250")
                if exe.name=="reactor-net-blocking":
                    self.assertEqual(rc,2,data)
                    self.assertGreater(data["measurement"]["timed_out"],0)
                else:
                    self.assertEqual(rc,0,data)
                    self.assertGreater(data["measurement"]["successful"],0)
                    self.assertGreater(data["warmup"]["successful"],0)
                s.stop()


if __name__=="__main__":
    SERVERS=[Path(arg).resolve() for arg in sys.argv[1:4]]
    CLIENT=Path(sys.argv[4]).resolve()
    unittest.main(argv=[sys.argv[0]],verbosity=2)
