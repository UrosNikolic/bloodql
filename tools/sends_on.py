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


def said(port, more="", sql="select @@servername as server", again=None):
    """What the program says to one question on a connection of its own, twice when `again` does something in between."""
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        env = {**os.environ, "BLOODQL_HOME": home, "HOME": home}
        level = "" if "encryption" in more else 'encryption = "required"\n'
        with open(f"{home}/connections.toml", "w") as f:
            f.write(f'[[connection]]\nid = "p"\nname = "p"\nengine = "sqlserver"\nagents = "read"\nhost = "127.0.0.1"\nport = "{port}"\ndatabase = "master"\n'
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
