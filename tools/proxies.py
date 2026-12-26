"""Small proxies for tests, on this computer only.

    tools/proxies.py forward PORT HOST SERVER_PORT    a program that makes a tunnel, and talks a lot
"""

import base64
import os
import select
import socket
import subprocess
import sys
import threading
import time

USER, PASSWORD = "ana", "p:w/1"
# Only the proxy knows this name, as in a private network.
INSIDE = {"db.internal": "127.0.0.1"}


def pump(a, b):
    ways = {a: b, b: a}
    try:
        while ways:
            for one in select.select(list(ways), [], [])[0]:
                data = one.recv(65536)
                if not data:
                    ways.pop(one).shutdown(socket.SHUT_WR)
                    continue
                ways[one].sendall(data)
    except (OSError, KeyError):
        pass
    finally:
        a.close()
        b.close()


def exactly(s, n):
    out = b""
    while len(out) < n:
        more = s.recv(n - len(out))
        if not more:
            raise OSError("gone")
        out += more
    return out


def reach(host, port):
    return socket.create_connection((INSIDE.get(host, host), port), 5)


def socks(s, signed):
    ways = exactly(s, exactly(s, 2)[1])
    want = 2 if signed else 0
    if want not in ways:
        s.sendall(b"\x05\xff")
        return
    s.sendall(bytes([5, want]))
    if signed:
        user = exactly(s, exactly(s, 2)[1]).decode()
        password = exactly(s, exactly(s, 1)[0]).decode()
        good = (user, password) == (USER, PASSWORD)
        s.sendall(bytes([1, 0 if good else 1]))
        if not good:
            return
    kind = exactly(s, 4)[3]
    host = socket.inet_ntoa(exactly(s, 4)) if kind == 1 else socket.inet_ntop(socket.AF_INET6, exactly(s, 16)) if kind == 4 else exactly(s, exactly(s, 1)[0]).decode()
    port = int.from_bytes(exactly(s, 2), "big")
    try:
        there = reach(host, port)
    except socket.gaierror:
        s.sendall(b"\x05\x04\x00\x01" + bytes(6))
        return
    except OSError:
        s.sendall(b"\x05\x05\x00\x01" + bytes(6))
        return
    s.sendall(b"\x05\x00\x00\x03\x04name\x00\x01")
    pump(s, there)


def http(s, signed):
    asked = b""
    while not asked.endswith(b"\r\n\r\n"):
        asked += exactly(s, 1)
    lines = asked.decode().split("\r\n")
    if signed and f"Proxy-Authorization: Basic {base64.b64encode(f'{USER}:{PASSWORD}'.encode()).decode()}" not in lines:
        s.sendall(b"HTTP/1.1 407 Proxy Authentication Required\r\nProxy-Authenticate: Basic\r\n\r\n")
        return
    host, port = lines[0].split(" ")[1].rsplit(":", 1)
    try:
        there = reach(host.strip("[]"), int(port))
    except OSError:
        s.sendall(b"HTTP/1.1 502 Bad Gateway\r\n\r\n")
        return
    s.sendall(b"HTTP/1.1 200 Connection established\r\nVia: lab\r\n\r\n")
    pump(s, there)


def serve(port, what, host="127.0.0.1"):
    # Another check may still have it, and on a busy computer that takes a while.
    until = time.time() + 300
    while True:
        try:
            door = socket.create_server((host, port), family=socket.AF_INET6 if ":" in host else socket.AF_INET)
            break
        except OSError:
            if time.time() > until:
                raise
            time.sleep(0.5)

    def guest(s):
        try:
            what(s)
        except OSError:
            pass
        finally:
            s.close()

    def loop():
        while True:
            try:
                s, _ = door.accept()
            except OSError:
                return
            threading.Thread(target=guest, args=(s,), daemon=True).start()

    threading.Thread(target=loop, daemon=True).start()
    return door


OPEN = []


def start():
    """One that takes anybody and one that wants a user, for each kind. A second try finds those of the first."""
    if not OPEN:
        OPEN.extend([serve(56511, lambda s: socks(s, False)), serve(56512, lambda s: socks(s, True)),
                     serve(56513, lambda s: http(s, False)), serve(56514, lambda s: http(s, True))])
    return OPEN


def main():
    if sys.argv[1] == "forward":
        # The work is done by a program that this one starts, as with the AWS command line.
        sys.exit(subprocess.run([sys.executable, __file__, "work", *sys.argv[2:]]).returncode)
    port, host, server_port = int(sys.argv[2]), sys.argv[3], int(sys.argv[4])
    serve(port, lambda s: pump(s, reach(host, server_port)))
    while True:
        # Far more than a pipe holds, so it would stop here if nobody listened.
        os.write(2, b"INF still here\n" * 1000)
        threading.Event().wait(0.02)


if __name__ == "__main__":
    main()
