"""Signs in to SQL Server with an account of Windows, a Kerberos ticket and an access token. A server in front of the real one
checks who it is with code of its own, and lets only the right ones through, which then work with the real server."""
import base64
import ctypes
import ctypes.util
import hashlib
import hmac
import os
import re
import shutil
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
from sends_on import CERTIFICATES, exactly, message, packet

check = files.check
wide = lambda text: text.encode("utf-16-le")


def md4(data):
    turn = lambda x, n: ((x << n) | (x >> (32 - n))) & 0xffffffff
    s = [0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476]
    data = data + b"\x80" + bytes(-(len(data) + 9) % 64) + struct.pack("<Q", len(data) * 8)
    for at in range(0, len(data), 64):
        x, (a, b, c, d) = struct.unpack("<16I", data[at:at + 64]), s
        for i in range(16):
            a, b, c, d = d, turn((a + ((b & c) | (~b & d)) + x[i]) & 0xffffffff, (3, 7, 11, 19)[i % 4]), b, c
        for i in range(16):
            a, b, c, d = d, turn((a + ((b & c) | (b & d) | (c & d)) + x[i // 4 + i % 4 * 4] + 0x5a827999) & 0xffffffff, (3, 5, 9, 13)[i % 4]), b, c
        for i in range(16):
            a, b, c, d = d, turn((a + (b ^ c ^ d) + x[int(f"{i:04b}"[::-1], 2)] + 0x6ed9eba1) & 0xffffffff, (3, 9, 11, 15)[i % 4]), b, c
        s = [(one + two) & 0xffffffff for one, two in zip(s, (a, b, c, d))]
    return struct.pack("<4I", *s)


class Windows:
    """Knows one account the way a domain does."""

    def __init__(self, domain, user, password, signs=True):
        self.domain, self.user, self.password, self.signs = domain, user, password, signs

    def start(self, first):
        assert first[:12] == b"NTLMSSP\0\1\0\0\0", first[:12]
        self.first, self.asked = first, os.urandom(8)
        pairs = b"".join(struct.pack("<HH", kind, len(value)) + value for kind, value in
                         [(9, wide("cifs/elsewhere")), (10, b"L" * 16), (2, wide(self.domain)), (1, wide("DB"))] + ([(7, struct.pack("<Q", 133_000_000_000_000_000))] if self.signs else [])) + bytes(4)
        name = wide(self.domain)
        self.said = b"NTLMSSP\0" + struct.pack("<IHHII", 2, len(name), len(name), 56, 0x22898205) + self.asked + bytes(8) + struct.pack("<HHI", len(pairs), len(pairs), 56 + len(name)) + bytes(8) + name + pairs
        return self.said, None

    def go_on(self, answer):
        part = lambda at: answer[struct.unpack("<I", answer[at + 4:at + 8])[0]:][:struct.unpack("<H", answer[at:at + 2])[0]]
        user, domain, proof = part(36).decode("utf-16-le"), part(28).decode("utf-16-le"), part(20)
        key = lambda secret, data: hmac.new(secret, data, hashlib.md5).digest()
        owner = key(md4(wide(self.password)), wide(user.upper() + domain))
        # Which server this is for is not for the server to say, or somebody between could use the proof somewhere else.
        good = wide("cifs/elsewhere") not in answer and b"L" * 16 not in answer
        good = good and user == self.user and domain == self.domain and proof[:16] == key(owner, self.asked + proof[16:])
        if good and self.signs:
            good = answer[72:88] == key(key(owner, proof[:16]), self.first + self.said + answer[:72] + bytes(16) + answer[88:])
        return None, f"{domain}\\{user}" if good else None


class Buffer(ctypes.Structure):
    _fields_ = [("length", ctypes.c_size_t), ("value", ctypes.c_void_p)]


class Tickets:
    """Takes tickets, with the library of the system."""
    lib = None

    def __init__(self):
        Tickets.lib = Tickets.lib or ctypes.CDLL("libgssapi_krb5.so.2")
        self.context = ctypes.c_void_p()

    def start(self, given):
        small, who, back = ctypes.c_uint32(), ctypes.c_void_p(), Buffer()
        kept = ctypes.create_string_buffer(given, len(given))
        have = Buffer(len(given), ctypes.cast(kept, ctypes.c_void_p))
        big = self.lib.gss_accept_sec_context(ctypes.byref(small), ctypes.byref(self.context), None, ctypes.byref(have), None, ctypes.byref(who), None, ctypes.byref(back), None, None, None)
        said = ctypes.string_at(back.value, back.length) if back.length else None
        if big & 0xffff0000:
            return None, None
        if big & 1:
            return said, None
        name = Buffer()
        self.lib.gss_display_name(ctypes.byref(small), who, ctypes.byref(name), None)
        return said, ctypes.string_at(name.value, name.length).decode()

    go_on = start


class Secure:
    """A line that is encrypted inside packets at first, the way SQL Server begins."""

    def __init__(self, line, tls, into, out):
        self.line, self.tls, self.into, self.out, self.lock = line, tls, into, out, threading.Lock()

    def shake(self):
        while True:
            try:
                self.tls.do_handshake()
                break
            except ssl.SSLWantReadError:
                if self.out.pending:
                    self.line.sendall(packet(18, self.out.read()))
                self.into.write(message(self.line))
        if self.out.pending:
            self.line.sendall(packet(18, self.out.read()))

    def recv(self, n):
        while True:
            with self.lock:
                try:
                    return self.tls.read(n)
                except ssl.SSLWantReadError:
                    pass
                except ssl.SSLError:
                    return b""
            got = self.line.recv(65536)
            if not got:
                return b""
            with self.lock:
                self.into.write(got)

    def send(self, data):
        with self.lock:
            self.tls.write(data)
            out = self.out.read()
        self.line.sendall(out)


def rules(side):
    out = ssl.SSLContext(side)
    out.maximum_version = ssl.TLSVersion.TLSv1_2
    if side == ssl.PROTOCOL_TLS_SERVER:
        out.load_cert_chain(f"{CERTIFICATES}/good.crt", f"{CERTIFICATES}/good.key")
    else:
        out.check_hostname, out.verify_mode = False, ssl.CERT_NONE
    return out


class Door:
    """Stands in front of a real server. `keeper` makes one that decides who somebody is, or it is the token that counts."""

    def __init__(self, server, keeper):
        self.server, self.keeper, self.seen, self.wrong = lab.SERVERS[server][0], keeper, [], []
        self.ear = socket.create_server(("127.0.0.1", 0))
        self.port = self.ear.getsockname()[1]
        threading.Thread(target=self.serve, daemon=True).start()

    def serve(self):
        while True:
            line, _ = self.ear.accept()
            threading.Thread(target=self.guest, args=(line,), daemon=True).start()

    def inside(self, login):
        """The same sign-in as the administrator, to the real server."""
        out = bytearray(login)
        if out[27] & 0x10:
            # The token goes no further, so that the rest fits into the one packet that a sign-in may have at first.
            del out[struct.unpack("<H", out[56:58])[0]:]
        out[25] &= 0x7f
        out[27] &= 0xef
        for field, text in ((40, wide("sa")), (44, bytes(((b >> 4 | b << 4) & 255) ^ 0xa5 for b in wide(lab.STRONG)))):
            out[field:field + 4] = struct.pack("<HH", len(out), len(text) // 2)
            out += text
        out[56:60] = bytes(4)
        out[78:82] = struct.pack("<HH", len(out), 0)
        out[:4] = struct.pack("<I", len(out))
        line = socket.create_connection(("127.0.0.1", self.server))
        line.sendall(packet(18, bytes([0, 0, 11, 0, 6, 1, 0, 17, 0, 1, 255]) + bytes([16, 0, 0, 0, 0, 0, 1])))
        message(line)
        into, to = ssl.MemoryBIO(), ssl.MemoryBIO()
        real = Secure(line, rules(ssl.PROTOCOL_TLS_CLIENT).wrap_bio(into, to), into, to)
        real.shake()
        real.send(packet(16, bytes(out)))
        return real

    def guest(self, line):
        try:
            hello = message(line)
            token = isinstance(self.keeper, str)
            asked = any(hello[i] == 6 for i in range(0, hello.index(255), 5))
            if token != asked:
                self.wrong.append(f"asked {asked}")
            if token:
                line.sendall(packet(4, bytes([0, 0, 16, 0, 6, 1, 0, 22, 0, 1, 6, 0, 23, 0, 1, 255]) + bytes([16, 0, 0, 0, 0, 0, 1, 1])))
            else:
                line.sendall(packet(4, bytes([0, 0, 11, 0, 6, 1, 0, 17, 0, 1, 255]) + bytes([16, 0, 0, 0, 0, 0, 1])))
            into, out = ssl.MemoryBIO(), ssl.MemoryBIO()
            guest = Secure(line, rules(ssl.PROTOCOL_TLS_SERVER).wrap_bio(into, out, server_side=True), into, out)
            guest.shake()
            login = message(guest)
            field = lambda at: struct.unpack("<HH", login[at:at + 4])
            if struct.unpack("<I", login[:4])[0] != len(login) or field(40)[1] or field(44)[1]:
                self.wrong.append("the length, or a user or a password beside the proof")
            if token:
                at = struct.unpack("<I", login[field(56)[0]:][:4])[0]
                size, kind, echo, long = login[at + 1:at + 5], login[at], login[at + 5], struct.unpack("<I", login[at + 6:at + 10])[0]
                if not login[27] & 0x10 or kind != 2 or echo != 3 or struct.unpack("<I", size)[0] != long + 5 or login[at + 10 + long:] != b"\xff":
                    self.wrong.append("the shape of the token")
                who = "token" if login[at + 10:at + 10 + long].decode("utf-16-le") == self.keeper else None
            else:
                if not login[25] & 0x80:
                    self.wrong.append("not marked as an account of Windows")
                keeper, (at, size) = self.keeper(), field(78)
                back, who = keeper.start(login[at:at + size])
                while back and not who:
                    guest.send(packet(4, b"\xed" + struct.pack("<H", len(back)) + back))
                    head = exactly(guest, 8)
                    if head[0] != 17:
                        self.wrong.append(f"a packet of kind {head[0]}")
                    back, who = keeper.go_on(exactly(guest, struct.unpack(">H", head[2:4])[0] - 8))
            self.seen.append(who)
            if who == "drips":
                # A little at a time, and never the end of it.
                began = time.monotonic()
                try:
                    while time.monotonic() - began < 60:
                        guest.send(struct.pack(">BBHHBB", 4, 0, 25, 0, 1, 0) + b"\xab" + struct.pack("<HIBBHBBI", 14, 1, 1, 0, 0, 0, 0, 1))
                        time.sleep(0.3)
                finally:
                    self.lasted = time.monotonic() - began
            if not who:
                text, name = wide("Login failed for this account."), wide("DB")
                body = struct.pack("<IBBH", 18456, 1, 14, len(text) // 2) + text + bytes([2]) + name + b"\0" + struct.pack("<I", 1)
                guest.send(packet(4, b"\xaa" + struct.pack("<H", len(body)) + body + b"\xfd\x02\0" + bytes(10)))
                line.recv(1)
                return
            real = self.inside(login)

            def carry(a, b):
                try:
                    while got := a.recv(65536):
                        b.send(got)
                except (OSError, ssl.SSLError):
                    pass
                for one in (a, b):
                    try:
                        one.line.shutdown(socket.SHUT_RDWR)
                    except OSError:
                        pass
            threading.Thread(target=carry, args=(guest, real), daemon=True).start()
            carry(real, guest)
        except (EOFError, OSError, ssl.SSLError):
            pass
        except Exception as why:
            self.wrong.append(repr(why))
        finally:
            line.close()


def said(port, user, password, host="localhost", **more):
    """What an agent is told that asks who it is there."""
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        with open(f"{home}/secret", "w") as f:
            f.write(password)
        with open(f"{home}/connections.toml", "w") as f:
            f.write(f'[[connection]]\nid = "p"\nname = "p"\nengine = "sqlserver"\nagents = "read"\nhost = "{host}"\nport = "{port}"\ndatabase = "master"\nencryption = "required"\n')
            f.write((f"user = '{user}'\n" if user else "") + (f'password_from = "cat {home}/secret"\n' if password else ""))
        env = {**os.environ, "BLOODQL_HOME": home, "HOME": home, "KRB5CCNAME": f"FILE:{home}/none", **more}
        arriving.Person(home)
        return files.Agent(env).tool("run_query", connection="p", sql="select 'came in' as word, max(object_id) as n from sys.all_objects")


def windows():
    names = [("CORP", "ana", "Lab-only-3"), ("corp.example.com", "Žofia Müller", "pässwört 🔑 " + "x" * 60), ("DB", "ÿ", "")]
    for signs in (True, False):
        wrong = []
        for domain, user, password in names[:2] if signs else names[:1]:
            door = Door("ms22", lambda: Windows(domain, user, password, signs))
            good, words = said(door.port, f"{domain}\\{user}", password)
            if not good or "came in" not in words or door.wrong or door.seen != [f"{domain}\\{user}"]:
                wrong.append((user, door.seen, door.wrong, words))
        check("MSSQL-47", f"an account of Windows signs in with its password{'' if signs else ', also at a server that signs nothing'}", not wrong, wrong)
    door = Door("ms22", lambda: Windows("CORP", "ana", "Lab-only-3"))
    good, words = said(door.port, "CORP\\ana", "wrong")
    check("MSSQL-47", "a wrong password is refused in the words of the server", not good and "Login failed" in words and not any(door.seen) and not door.wrong, f"{door.seen} {door.wrong} {words}")

    class Odd(Windows):
        def start(self, first):
            whole, _ = super().start(first)
            return self.how(whole), None
    wrong = []
    for name, how in (("half", lambda w: w[:30]), ("another kind", lambda w: w[:8] + b"\3" + w[9:]), ("outside", lambda w: w[:44] + b"\xff\xff\xff\x7f" + w[48:]), ("a pair that is too long", lambda w: w[:-10] + b"\xff\xff" + w[-8:]), ("one byte", lambda w: b"N")):
        one = type("One", (Odd,), {"how": staticmethod(how)})
        door = Door("ms22", lambda: one("CORP", "ana", "Lab-only-3", signs=False))
        good, words = said(door.port, "CORP\\ana", "Lab-only-3")
        if good or ("could not read" not in words and "Login failed" not in words):
            wrong.append((name, words))
    check("MSSQL-47", "a server that asks in a broken way gets no answer that breaks anything", not wrong, wrong)


def drips():
    class Drips(Windows):
        def go_on(self, answer):
            return None, "drips"
    door = Door("ms22", lambda: Drips("CORP", "ana", "Lab-only-3"))
    began = time.monotonic()
    good, words = said(door.port, "CORP\\ana", "Lab-only-3")
    took = time.monotonic() - began
    check("MSSQL-57", "a server that never comes to an end while signing in is left after a while", not good and 15 < took < 28, f"{took:.1f} s {words}")


def token():
    part = lambda text: base64.urlsafe_b64encode(text.encode()).decode().rstrip("=")
    word = ".".join((part('{"typ":"JWT","alg":"none"}'), part('{"aud":"https://database.windows.net/","name":"ana"}' + " " * 1500), "lab"))
    door = Door("ms22", word)
    good, words = said(door.port, "", word)
    check("MSSQL-49", "an access token signs in", good and "came in" in words and not door.wrong, f"{door.wrong} {words}")
    door = Door("ms22", word + "x")
    good, words = said(door.port, "", word)
    check("MSSQL-49", "a token that does not hold is refused, and never told", not good and "Login failed" in words and word[:40] not in words, words)
    good, words = said(lab.SERVERS["ms22"][0], "", "not-a-token")
    check("MSSQL-49", "a password without a user is not sent anywhere", not good and "Enter the SQL Server login" in words, words)
    good, words = said(lab.SERVERS["ms22"][0], "", word)
    check("MSSQL-49", "a server that knows no tokens says so itself", not good and len(words) > 20 and word[:40] not in words, words)


def tickets():
    if not all(shutil.which(one) for one in ("krb5kdc", "kdb5_util", "kadmin.local", "kinit")):
        print("  known MSSQL-48   this computer has no Kerberos server to try tickets with")
        return
    with tempfile.TemporaryDirectory(prefix="bloodql-krb-") as home, socket.create_server(("127.0.0.1", 0)) as free:
        port = free.getsockname()[1]
        free.close()
        with open(f"{home}/krb5.conf", "w") as f:
            f.write(f"[libdefaults]\ndefault_realm = LAB.TEST\ndns_lookup_kdc = false\ndns_lookup_realm = false\nrdns = false\n[realms]\nLAB.TEST = {{\nkdc = 127.0.0.1:{port}\n}}\n")
        with open(f"{home}/kdc.conf", "w") as f:
            f.write(f"[kdcdefaults]\nkdc_listen = 127.0.0.1:{port}\nkdc_tcp_listen = 127.0.0.1:{port}\n[realms]\nLAB.TEST = {{\ndatabase_name = {home}/db\nkey_stash_file = {home}/stash\nacl_file = {home}/acl\n}}\n")
        cache = {"KRB5_CONFIG": f"{home}/krb5.conf", "KRB5CCNAME": f"FILE:{home}/cache"}
        env = {**os.environ, **cache, "KRB5_KDC_PROFILE": f"{home}/kdc.conf", "KRB5_KTNAME": f"FILE:{home}/keys"}
        os.environ.update({k: env[k] for k in ("KRB5_CONFIG", "KRB5_KTNAME")})
        os.environ["KRB5RCACHENAME"] = "none:"
        run = lambda *words, given="": subprocess.run(words, env=env, input=given, capture_output=True, text=True, check=True).stdout
        door = Door("ms22", Tickets)
        away = Door("ms22", Tickets)
        run("kdb5_util", "create", "-s", "-r", "LAB.TEST", "-P", "lab-only")
        for what in ("addprinc -pw Lab-only-3 ana", f"addprinc -randkey MSSQLSvc/localhost:{door.port}", f"ktadd -k {home}/keys MSSQLSvc/localhost:{door.port}"):
            run("kadmin.local", "-r", "LAB.TEST", "-q", what)
        kdc = subprocess.Popen(["krb5kdc", "-n", "-P", f"{home}/pid"], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            for _ in range(50):
                try:
                    socket.create_connection(("127.0.0.1", port), 1).close()
                    break
                except OSError:
                    time.sleep(0.05)
            good, words = said(door.port, "", "", **cache)
            check("MSSQL-48", "without a ticket it says how to get one", not good and "kinit" in words and f"MSSQLSvc/localhost:{door.port}" in words, words)
            run("kinit", "ana", given="Lab-only-3\n")
            good, words = said(door.port, "", "", **cache)
            check("MSSQL-48", "the ticket of the computer signs in", good and "came in" in words and door.seen == ["ana@LAB.TEST"] and not door.wrong, f"{door.seen} {door.wrong} {words}")
            good, words = said(door.port, "", "", host="127.0.0.1", **cache)
            check("MSSQL-48", "a number instead of a name finds the name first", good and "came in" in words and not door.wrong, f"{door.seen} {door.wrong} {words}")
            good, words = said(away.port, "", "", **cache)
            check("MSSQL-48", "a server the directory does not know is told apart", not good and f"MSSQLSvc/localhost:{away.port}" in words and not away.seen, words)
        finally:
            kdc.terminate()
            kdc.wait()


def published():
    """The proof itself, against the example of MS-NLMP 4.2.4 and the ones of RFC 1320. Then with half a million broken questions."""
    code = r"""
#include "signin.c"
#include <stdio.h>
void secret_wipe(char *t) { free(t); }
char *copy_text(const char *s) { return strdup(s); }
static void hex(const void *d, size_t n) { for (size_t i = 0; i < n; i++) printf("%02x", ((const uint8_t *)d)[i]); puts(""); }
int main(void) {
    uint8_t out[16];
    const char *words[] = { "", "abc", "12345678901234567890123456789012345678901234567890123456789012345678901234567890" };
    for (int i = 0; i < 3; i++) { md4((const uint8_t *)words[i], strlen(words[i]), out); hex(out, 16); }
    Buf said = { 0 }, hello = { 0 }, answer = { 0 };
    static const uint8_t asked[] = { 1, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef }, ours[8] = { 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa };
    tds_add(&said, "NTLMSSP", 8); tds_put(&said, 2, 4); tds_put(&said, 0, 8); tds_put(&said, 0xe28a8233, 4);
    tds_add(&said, asked, 8); tds_put(&said, 0, 8); tds_put(&said, 36, 2); tds_put(&said, 36, 2); tds_put(&said, 48, 4);
    tds_put(&said, 2, 2); tds_put(&said, 12, 2); tds_utf16(&said, "Domain"); tds_put(&said, 1, 2); tds_put(&said, 12, 2); tds_utf16(&said, "Server"); tds_put(&said, 0, 4);
    if (!ntlm_answer(&answer, &hello, &said, "Domain", "User", "Password", ours, 0)) return 1;
    const uint8_t *p = (const uint8_t *)answer.data;
    hex(p + tds_le(p + 16, 4), 24);
    hex(p + tds_le(p + 24, 4), 16);
    srand(1);
    for (int i = 0; i < 500000; i++) {
        Buf odd = { 0 };
        tds_add(&odd, said.data, said.len);
        for (int n = rand() % 4; n >= 0; n--) odd.data[12 + (size_t)rand() % (odd.len - 12)] = (char)(rand() % 3 ? rand() : 255);
        odd.len -= rand() % 4 ? 0 : (size_t)rand() % odd.len;
        odd.data = realloc(odd.data, odd.len ? odd.len : 1);
        answer.len = 0;
        ntlm_answer(&answer, &hello, &odd, "Domain", "User", "Password", ours, 0);
        free(odd.data);
    }
    puts("whole");
    fflush(stdout);
    _Exit(0);
}
"""
    want = "31d6cfe0d16ae931b73c59d7e0c089c0 a448017aaf21d8525fc10ae87aa6729d e33b4ddc9c38f2199c3e7b164fcc0536 86c35097ac9cec102554764a57cccc19aaaaaaaaaaaaaaaa 68cd0ab851e51c96aabc927bebef6a1c whole"
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        with open(f"{home}/proof.c", "w") as f:
            f.write(code)
        made = subprocess.run(["cc", "-std=c11", "-O1", "-g", "-w", "-D_GNU_SOURCE", "-fsanitize=address,undefined", "-fno-sanitize-recover=all", f"-I{ROOT}/app/engines", f"{home}/proof.c", f"{ROOT}/app/engines/tds.c", "-lssl", "-lcrypto", "-ldl", "-o", f"{home}/proof"], capture_output=True, text=True)
        ran = subprocess.run([f"{home}/proof"], capture_output=True, text=True) if made.returncode == 0 else made
        check("MSSQL-47", "the proof is the one that Microsoft publishes, and broken questions do no harm", ran.stdout.split() == want.split(), ran.stdout + ran.stderr[-1500:])


def main():
    published()
    waits = threading.Thread(target=drips)
    waits.start()
    windows()
    token()
    tickets()
    waits.join()
    return 1 if files.failed else 0


if __name__ == "__main__":
    sys.exit(main())
