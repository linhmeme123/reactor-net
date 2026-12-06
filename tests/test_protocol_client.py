#!/usr/bin/env python3
"""Test C++ client với TCP peer kiểm soát được: không cần epoll/Linux."""

from pathlib import Path
import socket
import struct
import subprocess
import sys
import threading
import time
import unittest

HEADER = struct.Struct("!HBBI")


def frame(kind, payload=b""):
    return HEADER.pack(0x524E, 1, kind, len(payload)) + payload


def receive_exact(sock, length):
    data = bytearray()
    while len(data) < length:
        chunk = sock.recv(length - len(data))
        if not chunk:
            raise AssertionError("Client closed before sending the complete request")
        data.extend(chunk)
    return bytes(data)


class ProtocolClientTests(unittest.TestCase):
    def exchange(self, commands, requests, responses, fragmented=False):
        failures = []
        listener = socket.socket()
        listener.bind(("127.0.0.1", 0))
        listener.listen()
        listener.settimeout(5)
        port = listener.getsockname()[1]

        def peer():
            try:
                with listener:
                    client, _ = listener.accept()
                    with client:
                        client.settimeout(5)
                        for expected, response in zip(requests, responses):
                            header = receive_exact(client, HEADER.size)
                            magic, version, kind, size = HEADER.unpack(header)
                            self.assertEqual((magic, version), (0x524E, 1))
                            self.assertLessEqual(size, 65536)
                            self.assertEqual((kind, receive_exact(client, size)), expected)
                            if fragmented:
                                for byte in response:
                                    client.sendall(bytes([byte]))
                                    time.sleep(0.001)
                            else:
                                client.sendall(response)
                        if not requests:
                            self.assertEqual(client.recv(1), b"")
            except BaseException as error:
                failures.append(error)

        thread = threading.Thread(target=peer, daemon=True)
        thread.start()
        try:
            result = subprocess.run([str(CLIENT), "127.0.0.1", str(port)],
                                    input=commands, capture_output=True, timeout=8)
        finally:
            thread.join(timeout=6)
            listener.close()
        self.assertFalse(thread.is_alive(), "TCP peer did not finish")
        if failures:
            raise failures[0]
        return result

    def test_multiple_commands_on_one_connection(self):
        result = self.exchange(
            b"HELP\nping\nECHO hello world\nUPPERCASE Mixed Case\nECHO\nQUIT\n",
            [(1, b""), (3, b"hello world"), (4, b"Mixed Case"), (3, b"")],
            [frame(2), frame(3, b"hello world"), frame(4, b"MIXED CASE"), frame(3)],
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, b"PONG\nECHO hello world\nUPPERCASE MIXED CASE\nECHO\n")

    def test_fragmented_response(self):
        result = self.exchange(b"ECHO fragmented\n", [(3, b"fragmented")],
                               [frame(3, b"fragmented")], fragmented=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, b"ECHO fragmented\n")

    def test_invalid_response_headers(self):
        invalid = [HEADER.pack(0, 1, 2, 0), HEADER.pack(0x524E, 2, 2, 0),
                   HEADER.pack(0x524E, 1, 0x42, 0), HEADER.pack(0x524E, 1, 3, 65537)]
        for response in invalid:
            with self.subTest(response=response):
                result = self.exchange(b"PING\n", [(1, b"")], [response])
                self.assertNotEqual(result.returncode, 0)
                self.assertIn(b"Invalid response header", result.stderr)

    def test_truncated_responses(self):
        for response in (b"RN\x01", HEADER.pack(0x524E, 1, 3, 10) + b"abc"):
            with self.subTest(response=response):
                result = self.exchange(b"ECHO test\n", [(3, b"test")], [response])
                self.assertNotEqual(result.returncode, 0)

    def test_unexpected_response(self):
        for response in (frame(3), frame(2, b"bad"), frame(0xFF, b"error")):
            with self.subTest(response=response):
                result = self.exchange(b"PING\n", [(1, b"")], [response])
                self.assertNotEqual(result.returncode, 0)
                self.assertIn(b"Unexpected response", result.stderr)

    def test_payload_limit_and_local_command_validation(self):
        payload = b"x" * 65536
        result = self.exchange(b"ECHO " + payload + b"\nQUIT\n", [(3, payload)], [frame(3, payload)])
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, b"ECHO " + payload + b"\n")
        for commands in (b"PING payload\nQUIT\n", b"UNKNOWN\nQUIT\n",
                         b"ECHO " + payload + b"x\nQUIT\n"):
            with self.subTest(prefix=commands[:20]):
                self.assertNotEqual(self.exchange(commands, [], []).returncode, 0)

    def test_cli_usage(self):
        result = subprocess.run([str(CLIENT), "--help"], capture_output=True, timeout=3)
        self.assertEqual(result.returncode, 0)
        self.assertIn(b"UPPERCASE", result.stdout)
        for port in ("0", "70000", "abc"):
            result = subprocess.run([str(CLIENT), "127.0.0.1", port],
                                    capture_output=True, timeout=3)
            self.assertNotEqual(result.returncode, 0)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("Usage: python3 tests/test_protocol_client.py <protocol-client>")
    CLIENT = Path(sys.argv[1]).resolve()
    unittest.main(argv=[sys.argv[0]], verbosity=2)
