"""Runs the tests of the keyring, SSH, proxies and client keys with all of these made only for this run."""

import concurrent.futures
import contextlib
import glob
import os
import re
import signal
import socket
import sqlite3
import subprocess
import sys
import tempfile
import threading
import time

import proxies

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# Opens the key that is made for one run and thrown away after it.
PHRASE = "lab phrase"


# What a computer with an old system has, and which server of the lab brings that library along.
OLD_SQLITE = {"old331": "ms19", "old334": "my84", "old337": "ms22"}


def old_sqlite(home, name):
    """A folder from which Python takes the old SQLite of a server in the lab."""
    import lab
    folder = f"{home}/{name}-python"
    os.mkdir(folder)
    server = lab.ours(OLD_SQLITE[name])
    there = lab.docker("exec", server, "sh", "-c", "ls /usr/lib64/libsqlite3.so.0 /usr/lib/x86_64-linux-gnu/libsqlite3.so.0 2>/dev/null; true").stdout.split()[0]
    lab.docker("cp", "-L", f"{server}:{there}", f"{folder}/old.so")
    with open(f"{folder}/_sqlite3.py", "w") as f:
        f.write(f"__file__ = '{folder}/old.so'\n")
    return folder


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def running(words):
    return subprocess.run(["pgrep", "-f", words], capture_output=True, text=True).stdout.split()


def soon(true):
    until = time.time() + 3
    while time.time() < until:
        if true():
            return True
        time.sleep(0.05)
    return False


def nothing_left(home):
    """The tests end with tunnels open, just as an app that crashes does."""
    return soon(lambda: not running(f"ssh -F {home}/config"))


def killed_with_the_app(home):
    """A program that was started the way a tunnel is, by something that is then killed without a warning."""
    with open(f"{home}/app.c", "w") as f:
        f.write('#include "process.h"\n#include <unistd.h>\n'
                f'int main(void) {{ const char *a[] = {{ "tail", "-f", "{home}/known", 0 }}; start_program(a); pause(); }}\n')
    engines = os.path.join(ROOT, "app", "engines")
    subprocess.run(["cc", "-I", engines, "-o", f"{home}/app", f"{home}/app.c", f"{engines}/process.c"], check=True)
    app = subprocess.Popen([f"{home}/app"])
    began = soon(lambda: running(f"tail -f {home}/known"))
    app.kill()
    app.wait()
    return began and soon(lambda: not running(f"tail -f {home}/known") and not running("bloodql-guard"))


@contextlib.contextmanager
def ssh_server(home):
    """An SSH server that only this run can use, and an `ssh` of its own in `home`/bin that knows it under a few names."""
    for key, phrase in (("host", ""), ("person", ""), ("locked", PHRASE), ("bare", ""), ("carried", ""), *((old, "") for old in OLD_SQLITE)):
        subprocess.run(["ssh-keygen", "-q", "-t", "ed25519", "-N", phrase, "-f", f"{home}/{key}"], check=True)
    port = free_port()
    allowed = "".join(open(f"{home}/{key}.pub").read() for key in ("person", "locked", "carried"))
    # Whoever comes with this key finds a computer without Python.
    allowed += 'command="echo sh: python3: not found >&2; exit 127" ' + open(f"{home}/bare.pub").read()
    # And with one of these a computer whose SQLite is some years old.
    for key in OLD_SQLITE:
        allowed += f'environment="PYTHONPATH={old_sqlite(home, key)}" ' + open(f"{home}/{key}.pub").read()
    with open(f"{home}/host.pub") as f:
        host = f.read()
    files = {
        "allowed": allowed,
        "known": f"[127.0.0.1]:{port} {host}",
        "server": f"Port {port}\nListenAddress 127.0.0.1\nHostKey {home}/host\nAuthorizedKeysFile {home}/allowed\n"
                  f"StrictModes no\nUsePAM no\nPasswordAuthentication no\nPermitUserEnvironment yes\nPidFile none\nLogLevel ERROR\n",
        "config": f"Host bloodql-lab bloodql-code\n HostName 127.0.0.1\n Port {port}\n"
                  f"Host bloodql-refused\n HostName 127.0.0.1\n Port 1\n"
                  f"Host bloodql-locked\n HostName 127.0.0.1\n Port {port}\n IdentityFile {home}/locked\n"
                  f"Host bloodql-new\n HostName 127.0.0.1\n Port {port}\n HostKeyAlias new.example.com\n"
                  f"Host lab breaks\n HostName 127.0.0.1\n Port {port}\n"
                  f"Host slow\n HostName 127.0.0.1\n Port {port}\n ProxyCommand python3 {ROOT}/tools/slow_line.py %h %p 40\n"
                  f"Host bare\n HostName 127.0.0.1\n Port {port}\n IdentityFile {home}/bare\n"
                  f"Host carried\n HostName 127.0.0.1\n Port {port}\n IdentityFile {home}/carried.pub\n IdentityAgent SSH_AUTH_SOCK\n"
                  + "".join(f"Host {key}\n HostName 127.0.0.1\n Port {port}\n IdentityFile {home}/{key}\n" for key in OLD_SQLITE) +
                  f"Host * !bloodql-locked !bare !carried{''.join(f' !{key}' for key in OLD_SQLITE)}\n IdentityFile {home}/person\n"
                  f"Host *\n IdentitiesOnly yes\n IdentityAgent none\n StrictHostKeyChecking ask\n UserKnownHostsFile {home}/known\n GlobalKnownHostsFile none\n",
    }
    for name, text in files.items():
        with open(f"{home}/{name}", "w") as f:
            f.write(text)
    os.mkdir(f"{home}/bin")
    # A server that wants a code from a phone needs the login service of the whole computer. So this one asks for the code itself.
    with open(f"{home}/bin/ssh", "w") as f:
        f.write(f"""#!/bin/sh
case "$*" in *bloodql-code)
    for i in 1 2 3; do
        code=$("$SSH_ASKPASS" "(ana@bloodql-code) Verification code: ") || exit 255
        [ "$code" = 123456 ] && break
        [ $i = 3 ] && echo "Permission denied (keyboard-interactive)." >&2 && exit 255
    done;;
esac
exec /usr/bin/ssh -F {home}/config "$@"
""")
    os.chmod(f"{home}/bin/ssh", 0o700)
    # Only the agent has this key, so nobody gets in with it who does not ask that one.
    agent = subprocess.Popen(["ssh-agent", "-D", "-a", f"{home}/agent"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    soon(lambda: os.path.exists(f"{home}/agent"))
    subprocess.run(["ssh-add", "-q", f"{home}/carried"], check=True, env={**os.environ, "SSH_AUTH_SOCK": f"{home}/agent"})
    os.unlink(f"{home}/carried")
    server = subprocess.Popen(["/usr/bin/sshd", "-D", "-e", "-f", f"{home}/server"], stderr=subprocess.DEVNULL)
    try:
        time.sleep(0.5)
        yield
    finally:
        for one in (server, agent):
            one.terminate()
            one.wait()


def far_doors(home):
    """The lab's servers behind sockets, and one behind an IPv6 address, whose port it gives back."""
    def carry(a, b):
        with contextlib.suppress(OSError):
            while data := a.recv(65536):
                b.sendall(data)
        for one in (a, b):
            with contextlib.suppress(OSError):
                one.shutdown(socket.SHUT_RDWR)

    def serve(ear, port):
        while True:
            near, _ = ear.accept()
            far = socket.create_connection(("127.0.0.1", port))
            threading.Thread(target=carry, args=(near, far), daemon=True).start()
            threading.Thread(target=carry, args=(far, near), daemon=True).start()

    six = socket.socket(socket.AF_INET6)
    six.bind(("::1", 0))
    ears = [(six, 56419)]
    for name, port in ((".s.PGSQL.5439", 56419), ("mysql.sock", 56484)):
        ear = socket.socket(socket.AF_UNIX)
        ear.bind(f"{home}/{name}")
        ears.append((ear, port))
    for ear, port in ears:
        ear.listen()
        threading.Thread(target=serve, args=(ear, port), daemon=True).start()
    return str(six.getsockname()[1])


def client_key(home):
    """A client certificate that the servers of the lab accept, whose key is locked with a passphrase."""
    ca = os.path.join(ROOT, "build", "lab", "certificates", "ca")
    for words in (["req", "-new", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256", "-subj", "/CN=ana", "-passout", f"pass:{PHRASE}", "-keyout", "client.key", "-out", "client.csr"],
                  ["x509", "-req", "-in", "client.csr", "-CA", f"{ca}.crt", "-CAkey", f"{ca}.key", "-set_serial", "7", "-days", "30", "-out", "client.crt"]):
        subprocess.run(["openssl", *words], check=True, capture_output=True, cwd=home)
    os.chmod(f"{home}/client.key", 0o600)


def ways(home):
    """Runs the tests of proxies and tunnels, and looks whether a program that made one is still there."""
    client_key(home)
    proxies.start()
    ran = with_keyring(home, "app/ways_tests.blood")
    print("NET-07 pass" if soon(lambda: not running("proxies.py (forward|work)")) else "NET-07 FAIL", flush=True)
    sys.exit(ran.returncode)


def browser(home):
    """Runs the tests of signing in on a page. The browser goes there by itself, and first tells the company how to let it in."""
    client_key(home)
    os.mkdir(f"{home}/bin")
    with open(f"{home}/bin/xdg-open", "w") as f:
        f.write(f"""#!/bin/sh
echo "$1" >> {home}/opened
[ -e {home}/next ] && curl -s "http://127.0.0.1:56644/next?$(cat {home}/next)" && rm {home}/next
exec curl -s -L -c /dev/null --cacert {ROOT}/build/lab/certificates/ca.crt -o {home}/page "$1"
""")
    os.chmod(f"{home}/bin/xdg-open", 0o700)
    sys.exit(with_keyring(home, "app/browser_tests.blood").returncode)


def far(home):
    """Runs the tests of a SQLite file on another computer. The line breaks whenever there is a file called `break`."""
    make = {
        "shop.db": "create table orders (id integer primary key, name text not null, price real, note);"
                   "with recursive n(i) as (select 1 union all select i + 1 from n where i < 5000) insert into orders select i, 'order ' || i, i * 1.1, case i % 5 when 0 then null when 1 then i when 2 then i / 3.0 when 3 then x'00ff10' else 'words' end from n;"
                   "create table kinds (a integer, b REAL, c TEXT, d BLOB, e DECIMAL(10,2), f, g boolean);"
                   "insert into kinds values (1, 1.5, 'x', x'deadbeef', 12.30, null, 1), (-9223372036854775808, 0.1, 'naïve ☂', x'', '1e5', 'mixed', 0), (null, null, null, null, null, null, null), ('text', 'text', 5, 5, 5, 5.0, 5);"
                   "create table \"Ünïcode täble\" (\"a b\" text); insert into \"Ünïcode täble\" values ('ok');",
        "old.db": "create table people (id integer primary key, name text not null unique, born date, boss int references people(id), check (name <> ''));"
                  "create table visits (person int references people(id) on delete cascade, day date, note text default 'none', primary key (person, day)) without rowid;"
                  "create index visits_day on visits (day desc); create index some on people (born) where born is not null; create view adults as select name from people where born < '2008-01-01';"
                  "create trigger tidy after delete on people begin delete from visits where person = old.id; end;"
                  "create virtual table notes using fts5(words); insert into notes values ('red tulips'); create table notes_old (words text);"
                  "create table \"odd 'name\" (\"a b\" text); insert into people values (1, 'Ann', '1990-01-01', null), (2, 'Bob', '2010-01-01', 1); insert into visits values (1, '2026-01-01', 'a');",
        "edit.db": "create table t (id integer primary key, v text); insert into t values (1, 'one'), (2, 'two');",
    }
    many = "create table t (id integer primary key, v text); with recursive n(i) as (select 1 union all select i + 1 from n where i < 20000) insert into t select i, 'row ' || i || hex(randomblob(40)) from n;"
    make.update({"break.db": many, "back.db": many, "wal.db": "pragma journal_mode = wal;" + many})
    for name, sql in make.items():
        with contextlib.closing(sqlite3.connect(f"{home}/{name}")) as db:
            db.executescript(sql)
    with contextlib.closing(sqlite3.connect(f"{home}/slow.db")) as db:
        db.executescript(make["shop.db"])
    with open(f"{home}/many.csv", "w") as f:
        f.write("id,name,price\n" + "".join(f"{i},order {i},{i * 1.25}\n" for i in range(1, 50_001)))
    with open(f"{home}/many.sql", "w") as f:
        f.write("create table said (id integer primary key, v text);\n" + "".join(f"insert into said values ({i}, 'line {i}');\n" for i in range(1, 1000)))
    scripts = {
        # A PRAGMA only works before the transaction, and the trigger has a `;` of its own.
        "good": "pragma foreign_keys = off;\nbegin;\ncreate table a (id integer primary key, b int references a);\ninsert into a values (1, 99);\n"
                "create trigger t after insert on a begin update a set b = 1 where id = new.id; end;\ninsert into a values (2, 5);\nselect * from a;\ncommit;\n",
        "bad": "create table a (id integer primary key);\ninsert into a values (1);\n\ninsert into a values (1);\ninsert into nowhere values (2);\n\\connect x\ninsert into a values (3);\nselec 1;\n"
               + "".join(f"insert into a values ({i % 700});\n" for i in range(10, 1300)),
    }
    for name, words in scripts.items():
        with open(f"{home}/{name}.sql", "w") as f:
            f.write(words)
        for where in ("here", "there"):
            for skip in ("stop", "go"):
                sqlite3.connect(f"{home}/{name}-{skip}-{where}.db").executescript("create table first (x);").close()
    with open(f"{home}/client.txt", "w") as f:
        f.write("These are words and no database. " * 40)
    over = threading.Event()

    def breaks():
        while not over.wait(0.02):
            if os.path.exists(f"{home}/break"):
                for pid in running(f"ssh -F {home}/config.* breaks "):
                    os.kill(int(pid), signal.SIGKILL)
                os.unlink(f"{home}/break")

    threading.Thread(target=breaks, daemon=True).start()
    with ssh_server(home):
        ran = with_keyring(home, "app/far_tests.blood")
        # Neither here nor there anything goes on running, and no copy lies around.
        print("FAR-07 pass" if soon(lambda: not running(f"ssh -F {home}/config") and not running("compile.b.read.int.b.readline")) and not glob.glob("/tmp/bloodql-copy-*") else "FAR-07 FAIL", flush=True)
    over.set()
    sys.exit(ran.returncode)


def ends_soon(home, seconds):
    """A certificate for the server that ends in so many seconds. Gives its name from where the others are."""
    others = os.path.join(ROOT, "build", "lab", "certificates")
    with open(f"{home}/brief.ext", "w") as f:
        f.write("subjectAltName=DNS:localhost,IP:127.0.0.1\nbasicConstraints=CA:FALSE\n")
    until = time.strftime("%Y%m%d%H%M%SZ", time.gmtime(time.time() + seconds))
    for words in (["req", "-new", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256", "-nodes", "-subj", "/CN=brief", "-keyout", "brief.key", "-out", "brief.csr"],
                  ["x509", "-req", "-in", "brief.csr", "-CA", f"{others}/ca.crt", "-CAkey", f"{others}/ca.key", "-set_serial", "8", "-not_before", "20240101000000Z", "-not_after", until, "-extfile", "brief.ext", "-out", "brief.crt"]):
        subprocess.run(["openssl", *words], check=True, capture_output=True, cwd=home)
    return os.path.join(home, "brief")


def trust(home):
    """Runs the tests of certificates. A file called `swap-`, a server and what it shall have is done and then removed."""
    import lab
    over = threading.Event()

    def asks(sql):
        lab.docker("exec", "-i", lab.ours("pg14"), "psql", "-X", "-U", "postgres", "-q", input=sql)

    def swap(asked):
        server, what = asked.removeprefix("swap-").split("-", 1)
        if what == "any" or what.startswith("TLS"):
            lowest, highest = ("TLSv1.2", "") if what == "any" else (what, what)
            asks(f"alter system set ssl_min_protocol_version = '{lowest}';\nalter system set ssl_max_protocol_version = '{highest}';\nselect pg_reload_conf();")
            # A busy server takes longer. Whoever connects after this one sees the same.
            def speaks():
                got = subprocess.run(["psql", "host=127.0.0.1 port=56414 dbname=shop user=postgres sslmode=require", "-XtAc", "select version from pg_stat_ssl where pid = pg_backend_pid()"],
                                     capture_output=True, text=True, env={**os.environ, "PGPASSWORD": lab.PASSWORD}).stdout.strip()
                return got == (highest or "TLSv1.3")
            for _ in range(6):
                if soon(speaks):
                    break
            else:
                raise RuntimeError(f"pg14 did not change to {what}")
        elif lab.is_mysql(server) and what == "expired":
            # MySQL refuses to take one that is over already, so it gets one that ends right after. On a busy disk that can be too soon.
            for seconds in (4, 15, 60):
                ends = time.time() + seconds + 1
                try:
                    lab.use_certificate(server, ends_soon(home, seconds))
                    break
                except (lab.Refused, subprocess.CalledProcessError):
                    if seconds == 60:
                        raise
            time.sleep(max(0, ends - time.time()))
        else:
            lab.use_certificate(server, what)
        # A reload is only asked for, and takes a moment to arrive.
        time.sleep(0.5)
        os.unlink(f"{home}/{asked}")

    def swaps():
        begun = {}
        with concurrent.futures.ThreadPoolExecutor(4) as pool:
            while not over.wait(0.02):
                for asked in os.listdir(home):
                    if re.fullmatch(r"swap-\w+-(any|TLSv1\.\d|good|expired|self-signed|wrong-name|unknown)", asked) and (asked not in begun or begun[asked].done()):
                        if asked in begun and begun[asked].exception():
                            print(asked, begun[asked].exception(), flush=True)
                            return
                        begun[asked] = pool.submit(swap, asked)

    rules = "/var/lib/postgresql/data/pg_hba.conf"
    line = "host all md5_test all md5"
    asks("drop role if exists md5_test;\nset password_encryption = 'md5';\ncreate role md5_test login password 'lab-only';")
    lab.docker("exec", "-u", "postgres", lab.ours("pg14"), "sh", "-c", f"grep -q '{line}' {rules} || sed -i '1i {line}' {rules}")
    asks("select pg_reload_conf();")
    proxies.serve(56515, lambda s: proxies.pump(s, proxies.reach("127.0.0.1", 56414)), "::1")
    threading.Thread(target=swaps, daemon=True).start()
    # The settings of a system whose own OpenSSL has a module that ours does not, so every test here runs beside them.
    with open(f"{home}/openssl.cnf", "w") as f:
        f.write("openssl_conf = all\n[all]\nproviders = modules\n[modules]\nelsewhere = there\n[there]\nactivate = 1\nmodule = /usr/lib64/ossl-modules/elsewhere.so\n")
    try:
        ran = with_keyring(home, "app/trust_tests.blood", limit=600, OPENSSL_CONF=f"{home}/openssl.cnf")
    finally:
        over.set()
        for server in ("pg14", "my84", "ma106", "ma131", "ch24", "ms22", "ms25s"):
            lab.use_certificate(server, "good")
        asks("alter system reset ssl_min_protocol_version;\nalter system reset ssl_max_protocol_version;\ndrop role if exists md5_test;\nselect pg_reload_conf();")
    sys.exit(ran.returncode)


def with_keyring(home, tests, limit=120, **more):
    env = {**os.environ, "PATH": f"{home}/bin:{os.environ['PATH']}", "XDG_RUNTIME_DIR": home,
           "XDG_DATA_HOME": f"{home}/data", "XDG_CONFIG_HOME": f"{home}/config-home",
           "BLOODQL_LAB_TOOLS": os.path.join(ROOT, "tools"), "BLOODQL_LAB_CERTIFICATES": os.path.join(ROOT, "build", "lab", "certificates"), **more}
    for name in ("DBUS_SESSION_BUS_ADDRESS", "GNOME_KEYRING_CONTROL", "SSH_AUTH_SOCK", "WAYLAND_DISPLAY", "DISPLAY"):
        env.pop(name, None)
    script = ("printf test | gnome-keyring-daemon --unlock --components=secrets >/dev/null 2>&1; "
              f". bin/env; blood test {tests} --timeout={limit}")
    return subprocess.run(["dbus-run-session", "--", "sh", "-c", script], cwd=ROOT, env=env, timeout=3 * limit + 40)


def main():
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        os.chmod(home, 0o700)
        if sys.argv[1:] == ["ways"]:
            ways(home)
        if sys.argv[1:] == ["trust"]:
            trust(home)
        if sys.argv[1:] == ["browser"]:
            browser(home)
        if sys.argv[1:] == ["far"]:
            far(home)
        os.environ["BLOODQL_LAB_SIX"] = far_doors(home)
        with ssh_server(home):
            ran = with_keyring(home, "app/secret_tests.blood")
            print("SSH-03 pass" if nothing_left(home) and killed_with_the_app(home) else "SSH-03 FAIL", flush=True)
    sys.exit(ran.returncode)


if __name__ == "__main__":
    main()
