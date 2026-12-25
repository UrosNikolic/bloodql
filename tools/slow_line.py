"""A line on which every word takes a while, for `ProxyCommand`. Usage: slow_line.py HOST PORT MILLISECONDS_ONE_WAY"""
import os
import queue
import socket
import sys
import threading
import time

wait = float(sys.argv[3]) / 1000
far = socket.create_connection((sys.argv[1], int(sys.argv[2])))
far.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)


def carry(read, write, ended):
    """What is read goes on after `wait`, and what comes in between is on its way at the same time."""
    road = queue.Queue()

    def arrive():
        while True:
            at, data = road.get()
            time.sleep(max(0.0, at - time.monotonic()))
            if not data:
                return ended()
            write(data)

    threading.Thread(target=arrive, daemon=True).start()
    while True:
        data = read(65536)
        road.put((time.monotonic() + wait, data))
        if not data:
            return


def whole(data):
    while data:
        data = data[os.write(1, data):]


threading.Thread(target=carry, args=(lambda n: os.read(0, n), far.sendall, lambda: far.shutdown(socket.SHUT_WR)), daemon=True).start()
carry(far.recv, whole, lambda: os._exit(0))
time.sleep(wait + 1)
