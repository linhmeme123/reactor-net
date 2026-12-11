"""Shared process and RNP driver for actual TCP integration tests."""
import json
from pathlib import Path
import signal
import socket
import struct
import subprocess
import tempfile
import time

HEADER=struct.Struct("!HBBI")


def frame(kind,payload=b""):
    return HEADER.pack(0x524e,1,kind,len(payload))+payload


def exact(sock,n):
    result=bytearray()
    while len(result)<n:
        part=sock.recv(n-len(result))
        if not part:
            raise EOFError(f"EOF after {len(result)}/{n} bytes")
        result.extend(part)
    return bytes(result)


def response(sock):
    magic,version,kind,sz=HEADER.unpack(exact(sock,8))
    if (magic,version)!=(0x524e,1) or sz>65536:
        raise AssertionError("Invalid response header")
    return kind,exact(sock,sz)


def digest(payload,rounds):
    mask=(1<<64)-1
    v=14695981039346656037
    for b in payload:
        v=((v^b)*1099511628211)&mask
    for _ in range(rounds):
        v^=v>>12; v^=(v<<25)&mask; v^=v>>27
        v=(v*2685821657736338717)&mask
    return v.to_bytes(8,"big")


class Server:
    def __init__(self,exe,*flags):
        self.tmp=tempfile.TemporaryDirectory()
        self.path=Path(self.tmp.name)
        self.log=self.path/"server.log"
        self.metrics=self.path/"server.json"
        self.proc=None
        try:
            with self.log.open("w") as out:
                self.proc=subprocess.Popen([str(exe),"--port","0","--metrics",str(self.metrics),*flags],
                                           stdout=out,stderr=subprocess.STDOUT)
            until=time.monotonic()+10
            while time.monotonic()<until:
                if self.proc.poll() is not None:
                    raise AssertionError("Server startup failed: "+self.log.read_text())
                for line in self.log.read_text().splitlines():
                    if line.startswith("READY "):
                        self.port=int(line.split()[1])
                        return
                time.sleep(.02)
            raise AssertionError("Server readiness timeout: "+self.log.read_text())
        except BaseException:
            self.close()
            raise

    def connect(self):
        return socket.create_connection(("127.0.0.1",self.port),timeout=5)

    def stop(self,sig=signal.SIGTERM):
        if self.proc.poll() is None:
            self.proc.send_signal(sig)
        status=self.proc.wait(timeout=15)
        if status!=0:
            raise AssertionError(f"Server exited {status}: {self.log.read_text()}")
        return json.loads(self.metrics.read_text())

    def close(self):
        if self.proc and self.proc.poll() is None:
            self.proc.terminate()
            try: self.proc.wait(timeout=15)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                self.proc.wait()
        self.tmp.cleanup()

    def ping(self):
        with self.connect() as s:
            s.sendall(frame(1))
            assert response(s)==(2,b"")


def run_bench(client,server,*args):
    with tempfile.TemporaryDirectory() as directory:
        out=Path(directory)/"client.json"
        rc=subprocess.run([str(client),"--host","127.0.0.1","--port",str(server.port),
                           "--output",str(out),*args],capture_output=True,text=True,timeout=30)
        if not out.exists():
            raise AssertionError(f"No metrics: {rc.returncode} {rc.stderr}")
        data=json.loads(out.read_text())
        m=data["measurement"]
        assert m["attempted"]==m["successful"]+m["failed"]+m["timed_out"]
        assert m["latency"]["count"]==m["successful"]
        return rc.returncode,data
