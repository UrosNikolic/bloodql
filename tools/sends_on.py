"""A pretend SQL Server that sends whoever signs in on to another address, as Azure and availability groups do, and the
program itself, used the way an agent does, which has to arrive there."""
import os
import re
import socket
import ssl
import struct
import subprocess
import sys
import tempfile
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import arriving
import files
import lab

check = files.check
CERTIFICATES = os.path.join(ROOT, "build", "lab", "certificates")


def packet(kind, data):
    return struct.pack(">BBHHBB", kind, 1, len(data) + 8, 0, 1, 0) + data


def exactly(line, n):
    out = b""
    while len(out) < n:
        got = line.recv(n - len(out))
        if not got:
            raise EOFError
        out += got
    return out


def message(line):
    out = b""
    while True:
        head = exactly(line, 8)
        out += exactly(line, struct.unpack(">H", head[2:4])[0] - 8)
        if head[1] & 1:
            return out


class Pretend:
    """Takes a sign-in and answers with `where`, which is a host and a port, or bytes that stand where these belong."""

    def __init__(self, where, place="127.0.0.1"):
        self.where, self.guests, self.asked = where, 0, []
        self.ear = socket.create_server((place, 0))
        self.port = self.ear.getsockname()[1]
        threading.Thread(target=self.serve, daemon=True).start()

    def serve(self):
        while True:
            line, _ = self.ear.accept()
            threading.Thread(target=self.guest, args=(line,), daemon=True).start()

    def guest(self, line):
        try:
            message(line)
            line.sendall(packet(4, bytes([0, 0, 11, 0, 6, 1, 0, 17, 0, 1, 255]) + bytes([16, 0, 0, 0, 0, 0, 1])))
            rules = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            rules.maximum_version = ssl.TLSVersion.TLSv1_2
            rules.load_cert_chain(f"{CERTIFICATES}/good.crt", f"{CERTIFICATES}/good.key")
            into, out = ssl.MemoryBIO(), ssl.MemoryBIO()
            tls = rules.wrap_bio(into, out, server_side=True)
            while True:
                try:
                    tls.do_handshake()
                    break
                except ssl.SSLWantReadError:
                    if out.pending:
                        line.sendall(packet(18, out.read()))
                    into.write(message(line))
            line.sendall(packet(18, out.read()))

            class Inside:
                """What comes out of the encryption, as if it were the line."""
                @staticmethod
                def recv(n):
                    while True:
                        try:
                            return tls.read(n)
                        except ssl.SSLWantReadError:
                            got = line.recv(65536)
                            if not got:
                                return b""
                            into.write(got)

            login = message(Inside)
            at, size = struct.unpack("<HH", login[52:56])
            self.asked.append(login[at:at + size * 2].decode("utf-16-le"))
            self.guests += 1
            if isinstance(self.where, bytes):
                place = self.where
            else:
                host, port = self.where
                place = struct.pack("<BHH", 0, port or self.port, len(host)) + host.encode("utf-16-le")
            change = bytes([20]) + struct.pack("<H", len(place)) + place + b"\0\0"
            name = "SQL".encode("utf-16-le")
            hello = bytes([1, 0x74, 0, 0, 4, 3]) + name + bytes([16, 0, 0, 0])
            tls.write(packet(4, b"\xad" + struct.pack("<H", len(hello)) + hello + b"\xe3" + struct.pack("<H", len(change)) + change + b"\xfd" + bytes(12)))
            line.sendall(out.read())
            line.recv(1)
        except (EOFError, OSError, ssl.SSLError):
            pass
        finally:
            line.close()


class Browser:
    """What tells the port of each SQL Server on a computer, on the one address it always has."""

    def __init__(self, answers, lost=0):
        self.answers, self.lost, self.asked = answers, lost, []
        self.ear = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.ear.bind(("127.0.0.1", 1434))
        threading.Thread(target=self.serve, daemon=True).start()

    def serve(self):
        while True:
            try:
                words, who = self.ear.recvfrom(1024)
            except OSError:
                return
            if self.ear.fileno() < 0:
                return
            name = words[1:].rstrip(b"\0").decode()
            self.asked.append((words[0], name))
            if self.lost:
                self.lost -= 1
                continue
            told = self.answers.get(name.upper())
            if told is not None:
                self.ear.sendto(told if isinstance(told, bytes) else b"\x05" + struct.pack("<H", len(told)) + told.encode(), who)


def said(port, more="", sql="select @@servername as server", again=None):
    """What the program says to one question on a connection of its own, twice when `again` does something in between."""
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        env = {**os.environ, "BLOODQL_HOME": home, "HOME": home}
        level = "" if "encryption" in more else 'encryption = "required"\n'
        place = f'host = "127.0.0.1"\nport = "{port}"\n' if isinstance(port, int) else f"host = '{port}'\n"
        with open(f"{home}/connections.toml", "w") as f:
            f.write(f'[[connection]]\nid = "p"\nname = "p"\nengine = "sqlserver"\nagents = "read"\n{place}database = "master"\n'
                    f'user = "sa"\n{level}password_from = "printf {lab.STRONG}"\n{more}\n')
        arriving.Person(home)
        agent = files.Agent(env)
        out = agent.tool("run_query", connection="p", sql=sql)
        if again:
            again(out[1])
            out = agent.tool("run_query", connection="p", sql=sql)
        return out


def name_of(server):
    return subprocess.run(["docker", "inspect", "-f", "{{.Config.Hostname}}", lab.container(server)], capture_output=True, text=True, check=True).stdout.strip()


def instances(real, there):
    """`computer\\instance` instead of a port."""
    known = lambda name, port: f"ServerName;DB;InstanceName;{name};IsClustered;No;Version;16.0.1000.6;{port};;"
    one = Browser({"SHOP": known("SHOP", f"tcp;{real}"), "PIPE": known("PIPE", "np;\\\\DB\\pipe\\sql\\query"), "FAR": known("FAR", "tcp;70000"), "ODD": b"\x05\xff\xff;;;;tcp", "SHORT": b"\x05", "OTHER": b"\x04\x00\x00tcp;1;"}, lost=1)
    good, words = said("localhost\\shop")
    check("MSSQL-45", "an instance is found by its name, also when the first question is lost", good and there in words and one.asked == [(4, "shop"), (4, "shop")], f"{one.asked} {words}")
    good, words = said("127.0.0.1\\SHOP", f'encryption = "full"\nca = "{CERTIFICATES}/ca.crt"')
    check("MSSQL-45", "the certificate is for the computer and not for the instance", good and there in words, words)
    good, words = said("localhost\\SHOP", f'port = "{lab.SERVERS["ms19"][0]}"')
    check("MSSQL-45", "a port that is given counts more than the name", good and name_of("ms19") in words, words)
    wrong = []
    for name, wants in (("PIPE", "takes no connections over the network"), ("FAR", "takes no connections over the network"), ("ODD", "takes no connections over the network"), ("SHORT", "did not say which port"), ("OTHER", "did not say which port")):
        good, words = said(f"localhost\\{name}")
        if good or wants not in words or name not in words:
            wrong.append(f"{name}: {words}")
    began = time.time()
    good, words = said("localhost\\NOBODY")
    if good or "Start SQL Server Browser there, or enter the port." not in words or time.time() - began > 5:
        wrong.append(f"{time.time() - began:.1f} s {words}")
    check("MSSQL-45", "an instance that cannot be reached is refused with what to do about it", not wrong, wrong)
    one.ear.close()
    began = time.time()
    good, words = said("localhost\\SHOP")
    check("MSSQL-45", "nobody who listens is told at once", not good and "did not say which port the instance SHOP has" in words and time.time() - began < 2, f"{time.time() - began:.1f} s {words}")
    good, words = said("localhost\\SHOP", 'proxy = "socks5://127.0.0.1:9"')
    check("MSSQL-45", "through a tunnel the port has to be entered", not good and "Enter it beside the host." in words, words)


def main():
    real, strict = lab.SERVERS["ms22"][0], lab.SERVERS["ms25s"][0]
    there, full = name_of("ms22"), f'encryption = "full"\nca = "{CERTIFICATES}/ca.crt"'

    one = Pretend(("localhost", real))
    good, words = said(one.port)
    check("MSSQL-43", "a sign-in that is sent on arrives at the other server", good and there in words, words)
    check("MSSQL-43", "each server is asked for by the name it was reached under", set(one.asked) == {"127.0.0.1"}, one.asked)
    good, words = said(one.port, full)
    check("MSSQL-43", "a full check holds for both servers", good and there in words, words)
    good, words = said(one.port, 'server_name = "localhost"\n' + full)
    check("MSSQL-43", "the name for the certificate is only for the first of them", good and there in words, words)

    other = Pretend(("localhost", real), "127.0.0.2")
    good, words = said(Pretend(("127.0.0.2", other.port)).port, full)
    check("MSSQL-43", "the other server has to show a certificate of its own name", not good and "is for another name than 127.0.0.2." in words, words)
    good, words = said(Pretend(("127.0.0.1", strict)).port)
    check("MSSQL-43", "the other server may be one that only takes strict encryption", good and name_of("ms25s") in words, words)

    instances(real, there)

    circle = Pretend(("127.0.0.1", 0))
    good, words = said(circle.port)
    check("MSSQL-43", "a server that sends on to itself is given up on", not good and "never arrives" in words and circle.guests <= 12, f"{circle.guests} {words}")
    with socket.create_server(("127.0.0.1", 0)) as ear:
        nobody = ear.getsockname()[1]
    good, words = said(Pretend(("127.0.0.1", nobody)).port)
    check("MSSQL-43", "a refusal names the other server and its port", not good and f"127.0.0.1 on port {nobody}" in words, words)

    text = lambda host, port=1433, protocol=0, n=None: struct.pack("<BHH", protocol, port, len(host) if n is None else n) + host.encode("utf-16-le")
    odd = {"a file": text("/tmp/server.sock"), "spaces": text("a b"), "a setting": text("a' port='1"), "nothing": text(""), "no port": text("localhost", 0),
           "another protocol": text("localhost", real, 1), "more letters than there are": text("localhost", real, 0, 900), "a long name": text("a" * 300), "no bytes": b"", "one byte": b"\0"}
    wrong = []
    for what, place in odd.items():
        good, words = said(Pretend(place).port)
        if good or "could not read" not in words:
            wrong.append(f"{what}: {words}")
    check("MSSQL-43", "an address that is none leads nowhere", not wrong, wrong)

    # The server ends this one session, and the next question opens a new one.
    before = one.guests
    good, words = said(one.port, sql="select @@servername + '#' + convert(varchar(9), @@spid) as server",
                       again=lambda first: lab.sqlserver("ms22", "-Q", f"kill {re.search(r'#([0-9]+)', first)[1]}", database="master"))
    check("MSSQL-43", "a new connection begins at the first address again", good and there in words and one.guests >= before + 2, f"{before} {one.guests} {words}")
    return 1 if files.failed else 0


if __name__ == "__main__":
    sys.exit(main())
