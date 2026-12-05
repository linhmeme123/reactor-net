#!/usr/bin/env python3
"""Kiểm thử TCP thật: python3 tests/test_reactor.py build/reactor-net-epoll."""

import concurrent.futures
import contextlib
import os
from pathlib import Path
import signal
import socket
import subprocess
import sys
import time
import unittest


def recv_exact(sock, size):
    result = bytearray()
    while len(result) < size:
        chunk = sock.recv(min(65536, size - len(result)))
        if not chunk:
            raise AssertionError("Server closed before echoing all bytes")
        result.extend(chunk)
    return bytes(result)


def send_and_finish(sock, payload):
    sock.sendall(payload)
    sock.shutdown(socket.SHUT_WR)


class ReactorIntegrationTests(unittest.TestCase):
    def setUp(self):
        self.process = None
        self.addCleanup(self.stop_server)
        self.start_server()

    def start_server(self, port=None):
        if port is None:
            with socket.socket() as reservation:
                reservation.bind(("127.0.0.1", 0))
                port = reservation.getsockname()[1]
        self.port = port
        self.process = subprocess.Popen(
            [str(SERVER), str(port)],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
            text=True,
        )
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            if self.process.poll() is not None:
                self.fail("Server did not start: " + self.process.stderr.read())
            try:
                with self.connect():
                    return
            except OSError:
                time.sleep(0.02)
        self.fail("Server did not listen within 5 seconds")

    def stop_server(self, sig=signal.SIGTERM):
        if self.process is None:
            return None
        process = self.process
        self.process = None
        try:
            if process.poll() is None:
                process.send_signal(sig)
            return process.wait(timeout=3)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()
            raise
        finally:
            process.stderr.close()

    def connect(self):
        return socket.create_connection(("127.0.0.1", self.port), timeout=5)

    def echo(self, payload):
        with self.connect() as client:
            client.sendall(payload)
            self.assertEqual(recv_exact(client, len(payload)), payload)

    def test_idle_clients_do_not_block_concurrent_echoes(self):
        with contextlib.ExitStack() as stack:
            idle_clients = [stack.enter_context(self.connect()) for _ in range(8)]
            payloads = [os.urandom(32768) for _ in range(8)]
            with concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
                list(pool.map(self.echo, payloads))
            # Những client mở trước đó vẫn dùng được sau lượt echo đồng thời.
            for client in idle_clients:
                client.sendall(b"still connected")
                self.assertEqual(recv_exact(client, 15), b"still connected")

    def test_large_binary_echo_and_half_close(self):
        payload = os.urandom(2 * 1024 * 1024)
        with self.connect() as client:
            with concurrent.futures.ThreadPoolExecutor(max_workers=1) as pool:
                sending = pool.submit(send_and_finish, client, payload)
                self.assertEqual(recv_exact(client, len(payload)), payload)
                self.assertEqual(client.recv(1), b"")
                sending.result(timeout=5)

    def test_slow_reader_does_not_block_another_client(self):
        payload = os.urandom(4 * 1024 * 1024)
        with socket.socket() as slow_client:
            slow_client.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 32768)
            slow_client.settimeout(5)
            slow_client.connect(("127.0.0.1", self.port))
            with concurrent.futures.ThreadPoolExecutor(max_workers=1) as pool:
                sending = pool.submit(send_and_finish, slow_client, payload)
                time.sleep(0.05)  # Cho server ghi tới khi client chậm gây áp lực.
                # Client này chưa đọc echo; client khác vẫn phải nhận được echo.
                self.echo(b"another client remains responsive")
                self.assertEqual(recv_exact(slow_client, len(payload)), payload)
                self.assertEqual(slow_client.recv(1), b"")
                sending.result(timeout=5)

    def test_sigint_closes_clients_and_allows_same_port_restart(self):
        port = self.port
        with self.connect() as client:
            client.sendall(b"before restart")
            self.assertEqual(recv_exact(client, 14), b"before restart")
            self.assertEqual(self.stop_server(signal.SIGINT), 0)
            self.assertEqual(client.recv(1), b"")
        self.start_server(port)
        self.echo(b"after restart")

    def test_rejects_invalid_port_and_occupied_port(self):
        for port in ("70000", "not-a-port", str(self.port)):
            with self.subTest(port=port):
                result = subprocess.run(
                    [str(SERVER), port], capture_output=True, timeout=3
                )
                self.assertNotEqual(result.returncode, 0)
        self.echo(b"original server still works")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("Usage: python3 tests/test_reactor.py <server-executable>")
    SERVER = Path(sys.argv[1]).resolve()
    unittest.main(argv=[sys.argv[0]], verbosity=2)
