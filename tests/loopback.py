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


def receive_packet(connection):
    size, version, kind, reserved = struct.unpack("!IBBH", receive_exactly(connection, 8))
    assert 8 <= size <= 61448 and version == 1 and reserved == 0
    return kind, receive_exactly(connection, size - 8)


def lobby_result(connection, kind, payload=b"", expected=b"OK"):
    connection.sendall(frame(kind, payload))
    assert receive_packet(connection) == (19, expected)


def lobby_snapshot(connection):
    kind, payload = receive_packet(connection)
    assert kind == 20
    return payload.decode("ascii").splitlines()


def verify_lobby(address):
    with (socket.create_connection(address, timeout=5) as host,
          socket.create_connection(address, timeout=5) as guest,
          socket.create_connection(address, timeout=5) as observer):
        lobby_result(host, 14, b"arena", expected=b"ERR sign_in_required")
        lobby_result(host, 12, b"alice")
        assert lobby_snapshot(host) == ["ROOMS 0", "CURRENT none"]
        lobby_result(guest, 12, b"alice", expected=b"ERR nickname_taken")
        lobby_result(guest, 12, b"bob")
        assert lobby_snapshot(guest) == ["ROOMS 0", "CURRENT none"]
        lobby_result(observer, 12, b"eve")
        assert lobby_snapshot(observer) == ["ROOMS 0", "CURRENT none"]

        lobby_result(host, 14, b"arena")
        assert lobby_snapshot(host) == [
            "ROOMS 1", "ROOM 1 arena 1/8 waiting", "CURRENT 1 arena waiting host=alice", "PLAYER alice waiting"]
        for peer in (guest, observer):
            assert lobby_snapshot(peer) == ["ROOMS 1", "ROOM 1 arena 1/8 waiting", "CURRENT none"]
        lobby_result(host, 17, expected=b"ERR need_two_players")
        lobby_result(guest, 15, b"0", expected=b"ERR invalid_room_id")
        lobby_result(guest, 15, b"99", expected=b"ERR room_not_found")

        lobby_result(guest, 15, b"1")
        for peer in (host, guest):
            assert lobby_snapshot(peer) == [
                "ROOMS 1", "ROOM 1 arena 2/8 waiting", "CURRENT 1 arena waiting host=alice",
                "PLAYER alice waiting", "PLAYER bob waiting"]
        assert lobby_snapshot(observer) == ["ROOMS 1", "ROOM 1 arena 2/8 waiting", "CURRENT none"]
        lobby_result(guest, 17, expected=b"ERR host_required")
        lobby_result(host, 17, expected=b"ERR players_not_ready")

        for participant, name in ((host, "alice"), (guest, "bob")):
            lobby_result(participant, 16)
            assert f"PLAYER {name} ready" in lobby_snapshot(host)
            assert f"PLAYER {name} ready" in lobby_snapshot(guest)
            assert lobby_snapshot(observer)[-1] == "CURRENT none"

        lobby_result(host, 17)
        for peer in (host, guest, observer):
            assert "ROOM 1 arena 2/8 started" in lobby_snapshot(peer)
        lobby_result(observer, 15, b"1", expected=b"ERR room_started")

        host.close()
        assert lobby_snapshot(guest) == [
            "ROOMS 1", "ROOM 1 arena 1/8 started", "CURRENT 1 arena started host=bob", "PLAYER bob ready"]
        assert lobby_snapshot(observer) == ["ROOMS 1", "ROOM 1 arena 1/8 started", "CURRENT none"]

        lobby_result(guest, 18)
        for peer in (guest, observer):
            assert lobby_snapshot(peer) == ["ROOMS 0", "CURRENT none"]
        observer.sendall(frame(13))
        assert lobby_snapshot(observer) == ["ROOMS 0", "CURRENT none"]

        lobby_result(guest, 14, b"new_room")
        assert lobby_snapshot(guest)[-1] == "PLAYER bob waiting"
        assert lobby_snapshot(observer) == ["ROOMS 1", "ROOM 2 new_room 1/8 waiting", "CURRENT none"]
        lobby_result(observer, 14, b"other_room")
        assert lobby_snapshot(guest) == [
            "ROOMS 2", "ROOM 2 new_room 1/8 waiting", "ROOM 3 other_room 1/8 waiting",
            "CURRENT 2 new_room waiting host=bob", "PLAYER bob waiting"]
        assert lobby_snapshot(observer)[-2:] == ["CURRENT 3 other_room waiting host=eve", "PLAYER eve waiting"]
        guest.close()
        assert lobby_snapshot(observer) == [
            "ROOMS 1", "ROOM 3 other_room 1/8 waiting", "CURRENT 3 other_room waiting host=eve",
            "PLAYER eve waiting"]
        lobby_result(observer, 18)
        assert lobby_snapshot(observer) == ["ROOMS 0", "CURRENT none"]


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
            verify_lobby(address)
            subprocess.run([client, match[1], "integration test"], check=True, timeout=10)
        finally:
            process.terminate()
            process.wait(timeout=5)


if __name__ == "__main__":
    main()
