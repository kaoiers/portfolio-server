"""Exercise the Windows server using an independent implementation of the wire format."""

import concurrent.futures
import re
import socket
import struct
import subprocess
import sys


def frame(kind, payload=b""):
    return struct.pack("!IBBH", 8 + len(payload), 1, kind, 0) + payload


def receive_exactly(connection, count):
    result = bytearray()
    while len(result) < count:
        chunk = connection.recv(count - len(result))
        if not chunk:
            raise AssertionError("Connection closed before complete response")
        result.extend(chunk)
    return bytes(result)


def exchange(address, index):
    with socket.create_connection(address, timeout=5) as connection:
        payload = bytes([index, 0, 255]) * 20480
        request = frame(3, payload)
        # Separate writes exercise the stream path. Codec tests cover each exact split point.
        connection.sendall(request[:3])
        connection.sendall(request[3:100])
        connection.sendall(request[100:] + frame(1) + frame(3))
        expected = frame(4, payload) + frame(2) + frame(4)
        if receive_exactly(connection, len(expected)) != expected:
            raise AssertionError("Wrong response bytes or order")


def verify_invalid(address):
    with socket.create_connection(address, timeout=5) as connection:
        connection.sendall(struct.pack("!IBBH", 7, 1, 1, 0))
        try:
            response = connection.recv(1)
        except ConnectionResetError:
            return
        if response:
            raise AssertionError("Server replied to a malformed frame")


def main():
    server, client = sys.argv[1:]
    with subprocess.Popen([server, "0"], stdout=subprocess.PIPE, text=True) as process:
        try:
            startup = process.stdout.readline()
            match = re.fullmatch(r"Listening on 127\.0\.0\.1:(\d+)\n", startup)
            if not match:
                raise AssertionError(f"Unexpected server startup output: {startup!r}")
            address = ("127.0.0.1", int(match[1]))
            verify_invalid(address)
            with concurrent.futures.ThreadPoolExecutor(max_workers=8) as executor:
                list(executor.map(lambda index: exchange(address, index), range(16)))
            subprocess.run([client, match[1], "integration test"], check=True, timeout=10)
        finally:
            process.terminate()
            process.wait(timeout=5)


if __name__ == "__main__":
    main()
