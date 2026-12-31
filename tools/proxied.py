"""A program between BloodQL and MariaDB says hello as MySQL, as ProxySQL does. The server behind it is still known for what it is."""
import json
import os
import socket
import struct
import sys
import tempfile
import threading

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import arriving
import files
import lab

HELLO = b"8.0.30"
LONG_PASSWORD, TLS = 1, 1 << 11


def whole(s, n):
    data = b""
    while len(data) < n:
        more = s.recv(n - len(data))
        if not more:
            raise OSError("closed")
        data += more
    return data


def hello(packet):
    """The first packet of the server with another version, and without a word of what only MariaDB says there."""
    end = packet.index(b"\0", 1)
    rest = bytearray(packet[end + 1:])
    low = struct.unpack_from("<H", rest, 13)[0]
    struct.pack_into("<H", rest, 13, (low | LONG_PASSWORD) & ~TLS)
    rest[21 + 6:21 + 10] = bytes(4)
    return packet[:1] + HELLO + b"\0" + bytes(rest)


def carry(a, b):
    try:
        while data := a.recv(65536):
            b.sendall(data)
    except OSError:
        pass
    for s in (a, b):
        try:
            s.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass


def between(port):
    """Listens on a port of its own for the server on `port`."""
    door = socket.create_server(("127.0.0.1", 0))

    def serve():
        while True:
            try:
                near, _ = door.accept()
            except OSError:
                return
            try:
                far = socket.create_connection(("127.0.0.1", port))
                head = whole(far, 4)
                said = hello(whole(far, int.from_bytes(head[:3], "little")))
                near.sendall(len(said).to_bytes(3, "little") + head[3:] + said)
            except OSError:
                near.close()
                continue
            for pair in ((near, far), (far, near)):
                threading.Thread(target=carry, args=pair, daemon=True).start()

    threading.Thread(target=serve, daemon=True).start()
    return door.getsockname()[1]


def main():
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        env = arriving.settle(home)
        servers = {"behind 10.6": "ma106", "behind 11.4": "ma114", "behind 13.1": "ma131", "behind MySQL": "my84"}
        with open(f"{home}/config/connections.toml", "a") as f:
            for name, server in servers.items():
                port = between(lab.SERVERS[server][0])
                f.write(f'[[connection]]\nid = "{name}"\nname = "{name}"\nengine = "mysql"\nlabel = "local"\nchanges = "ask"\nagents = "read"\nhost = "127.0.0.1"\nport = "{port}"\ndatabase = "shop"\nuser = "root"\nencryption = "off"\npassword_from = "printf {lab.PASSWORD}"\n')
        agent = files.Agent(env)
        for name, server in servers.items():
            maria = server != "my84"
            good, said = agent.tool("list_tables", connection=name)
            files.check("MARIA-20", f"The tables of a server {name} are listed", good and "orders" in said, said)
            good, said = agent.tool("describe_table", connection=name, table="orders")
            files.check("MARIA-20", f"A table {name} tells its columns", good and "id" in said, said)
            good, said = agent.tool("run_query", connection=name, sql="select version()")
            files.check("MARIA-20", f"Queries run {name}", good and ("MariaDB" in said) == maria, said)
            good, said = agent.tool("get_sizes", connection=name)
            files.check("MARIA-20", f"Sizes are told {name}", good and "orders" in said, said)
    return files.failed


if __name__ == "__main__":
    sys.exit(1 if main() else 0)
