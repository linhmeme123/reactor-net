#!/usr/bin/env python3
"""Protocol integration: test_reactor.py <server> [protocol-client]."""

import concurrent.futures
import contextlib
import os
from pathlib import Path
import signal
import socket
import struct
import subprocess
import sys
import time
import unittest

HEADER = struct.Struct("!HBBI")
MAX_PAYLOAD = 65536


def frame(kind, payload=b""):
    return HEADER.pack(0x524E, 1, kind, len(payload)) + payload


def recv_exact(sock, size):
    result = bytearray()
    while len(result) < size:
        chunk = sock.recv(min(65536, size - len(result)))
        if not chunk:
            raise AssertionError("Server closed before sending the complete frame")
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
            [str(SERVER), str(port)], stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE, text=True,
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

    def receive(self, client):
        magic, version, kind, size = HEADER.unpack(recv_exact(client, HEADER.size))
        self.assertEqual((magic, version), (0x524E, 1))
        self.assertLessEqual(size, MAX_PAYLOAD)
        return kind, recv_exact(client, size)

    def echo(self, payload):
        with self.connect() as client:
            client.sendall(frame(3, payload))
            self.assertEqual(self.receive(client), (3, payload))

    def test_ping_echo_uppercase_and_empty_payloads(self):
        with self.connect() as client:
            for kind, payload, expected in (
                (1, b"", (2, b"")),
                (3, b"hello\x00\xff", (3, b"hello\x00\xff")),
                (4, b"Mixed Case 123", (4, b"MIXED CASE 123")),
                (3, b"", (3, b"")),
                (4, b"", (4, b"")),
            ):
                client.sendall(frame(kind, payload))
                self.assertEqual(self.receive(client), expected)

    def test_fragmented_header_payload_and_coalesced_requests(self):
        with self.connect() as client:
            encoded = frame(3, b"fragmented")
            for byte in encoded:
                client.sendall(bytes([byte]))
                time.sleep(0.001)
            self.assertEqual(self.receive(client), (3, b"fragmented"))
            client.sendall(frame(1) + frame(3, b"second") + frame(4, b"third"))
            for expected in ((2, b""), (3, b"second"), (4, b"THIRD")):
                self.assertEqual(self.receive(client), expected)

    def test_idle_clients_do_not_block_concurrent_requests(self):
        with contextlib.ExitStack() as stack:
            idle_clients = [stack.enter_context(self.connect()) for _ in range(8)]
            with concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
                list(pool.map(self.echo, [os.urandom(32768) for _ in range(8)]))
            for client in idle_clients:
                client.sendall(frame(1))
                self.assertEqual(self.receive(client), (2, b""))

    def test_large_binary_stream_and_half_close(self):
        payload = os.urandom(2 * 1024 * 1024)
        encoded = b"".join(frame(3, payload[i:i + MAX_PAYLOAD])
                           for i in range(0, len(payload), MAX_PAYLOAD))
        with self.connect() as client:
            with concurrent.futures.ThreadPoolExecutor(max_workers=1) as pool:
                sending = pool.submit(send_and_finish, client, encoded)
                self.assertEqual(recv_exact(client, len(encoded)), encoded)
                self.assertEqual(client.recv(1), b"")
                sending.result(timeout=5)

    def test_slow_reader_does_not_block_another_client(self):
        payload = os.urandom(4 * 1024 * 1024)
        encoded = b"".join(frame(3, payload[i:i + MAX_PAYLOAD])
                           for i in range(0, len(payload), MAX_PAYLOAD))
        with socket.socket() as slow_client:
            slow_client.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 32768)
            slow_client.settimeout(5)
            slow_client.connect(("127.0.0.1", self.port))
            with concurrent.futures.ThreadPoolExecutor(max_workers=1) as pool:
                sending = pool.submit(send_and_finish, slow_client, encoded)
                time.sleep(0.05)
                self.echo(b"another client remains responsive")
                self.assertEqual(recv_exact(slow_client, len(encoded)), encoded)
                self.assertEqual(slow_client.recv(1), b"")
                sending.result(timeout=5)

    def test_invalid_frames_only_close_the_offending_client(self):
        invalid_frames = [
            HEADER.pack(0, 1, 1, 0),
            HEADER.pack(0x524E, 2, 1, 0),
            HEADER.pack(0x524E, 1, 0x42, 0),
            HEADER.pack(0x524E, 1, 3, MAX_PAYLOAD + 1),
            frame(1, b"PING must be empty"),
            frame(2),
            frame(0xFF),
            b"RN\x01",
            HEADER.pack(0x524E, 1, 3, 10) + b"abc",
        ]
        for invalid in invalid_frames:
            with self.subTest(frame=invalid):
                with self.connect() as client:
                    client.sendall(invalid)
                    client.shutdown(socket.SHUT_WR)
                    try:
                        self.assertEqual(client.recv(1), b"")
                    except ConnectionResetError:
                        pass
                with self.connect() as healthy:
                    healthy.sendall(frame(1))
                    self.assertEqual(self.receive(healthy), (2, b""))

    def test_sigint_closes_clients_and_allows_same_port_restart(self):
        port = self.port
        with self.connect() as client:
            client.sendall(frame(1))
            self.assertEqual(self.receive(client), (2, b""))
            self.assertEqual(self.stop_server(signal.SIGINT), 0)
            self.assertEqual(client.recv(1), b"")
        self.start_server(port)
        self.echo(b"after restart")

    def test_rejects_invalid_port_and_occupied_port(self):
        for port in ("70000", "not-a-port", str(self.port)):
            with self.subTest(port=port):
                result = subprocess.run([str(SERVER), port],
                                        capture_output=True, timeout=3)
                self.assertNotEqual(result.returncode, 0)
        self.echo(b"original server still works")

    def test_cpp_protocol_client(self):
        result = subprocess.run(
            [str(CLIENT), "127.0.0.1", str(self.port)],
            input=b"PING\nECHO hello reactor\nUPPERCASE Mixed Case\nQUIT\n",
            capture_output=True, timeout=10,
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout,
                         b"PONG\nECHO hello reactor\nUPPERCASE MIXED CASE\n")


if __name__ == "__main__":
    if len(sys.argv) not in (2, 3):
        raise SystemExit("Usage: test_reactor.py <server> [protocol-client]")
    SERVER = Path(sys.argv[1]).resolve()
    CLIENT = Path(sys.argv[2]).resolve() if len(sys.argv) == 3 else SERVER.parent / "protocol_client"
    unittest.main(argv=[sys.argv[0]], verbosity=2)
