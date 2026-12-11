#!/usr/bin/env python3
"""Controlled TCP peer challenges benchmark response validation and timeout accounting."""
import json
from pathlib import Path
import socket
import subprocess
import sys
import threading
import time
import unittest
from milestone5_helpers import frame,exact,HEADER


class BenchmarkClientTests(unittest.TestCase):
    def run_peer(self,mode):
        errors=[]
        with socket.socket() as listener:
            listener.bind(("127.0.0.1",0)); listener.listen()
            listener.settimeout(5)
            port=listener.getsockname()[1]
            def peer():
                try:
                    with listener.accept()[0] as s:
                        s.settimeout(5)
                        head=exact(s,8)
                        _,_,kind,n=HEADER.unpack(head)
                        payload=exact(s,n)
                        if mode=="timeout":
                            time.sleep(.4)
                        elif mode=="truncated":
                            s.sendall(head[:4])
                        elif mode=="corrupt":
                            s.sendall(frame(kind,bytes([payload[0]^1])+payload[1:]))
                        else:
                            for byte in frame(kind,payload): s.sendall(bytes([byte]))
                except BaseException as e:
                    errors.append(e)
            thread=threading.Thread(target=peer,daemon=True); thread.start()
            try:
                timeout="100" if mode=="timeout" else "2000"
                result=subprocess.run([str(EXE),"--port",str(port),"--requests","1","--type","echo",
                                       "--payload-size","64","--timeout",timeout],capture_output=True,
                                      text=True,timeout=8)
            finally:
                thread.join(6)
            self.assertFalse(thread.is_alive())
            if errors: raise errors[0]
            m=json.loads(result.stdout)["measurement"]
            self.assertEqual(m["attempted"],1)
            self.assertEqual(m["successful"]+m["failed"]+m["timed_out"],1)
            if mode=="fragmented":
                self.assertEqual(result.returncode,0)
                self.assertEqual(m["successful"],1)
            else:
                self.assertEqual(result.returncode,2)
                self.assertEqual(m["timed_out"] if mode=="timeout" else m["failed"],1)
                if mode=="corrupt": self.assertEqual(m["invalid_responses"],1)

    def test_validation(self):
        for mode in ("fragmented","corrupt","truncated","timeout"):
            with self.subTest(mode=mode): self.run_peer(mode)

    def test_connection_refused(self):
        # Reserve a port without listening: the kernel must reject connects.
        with socket.socket() as reserved:
            reserved.bind(("127.0.0.1",0))
            result=subprocess.run([str(EXE),"--port",str(reserved.getsockname()[1]),"--requests","1"],
                                  capture_output=True,text=True,timeout=6)
        self.assertEqual(result.returncode,2,result.stderr)
        m=json.loads(result.stdout)["measurement"]
        self.assertEqual(m["connection_failures"],1)
        self.assertEqual(m["attempted"],0)
        self.assertIsNone(m["error_rate"])
        self.assertIsNone(m["latency"]["p99_ms"])

    def test_arguments(self):
        for args in ([],["--duration","0"],["--requests","1","--duration","1"],
                     ["--requests","1","--connections","10001"],["--requests","1","--payload-size","65537"],
                     ["--requests","1","--port","0"]):
            result=subprocess.run([str(EXE),*args],capture_output=True,timeout=3)
            self.assertNotEqual(result.returncode,0,args)
        self.assertEqual(subprocess.run([str(EXE),"--help"],capture_output=True,timeout=3).returncode,0)


if __name__=="__main__":
    EXE=Path(sys.argv[1]).resolve()
    unittest.main(argv=[sys.argv[0]],verbosity=2)
