"""The test databases. Everything here runs in containers this file starts and labels itself.

    bin/lab up [NAME ...]        start all test servers but SQL Server, or the named ones, with data in them
    bin/lab down [NAME ...]      stop and remove them
    bin/lab status               list them
    bin/lab link NAME            print the link to connect to one
    bin/lab psql NAME [ARG ...]  open the server's own psql, which our client is checked against
    bin/lab break NAME HOW       cut, slow, stop, or expire-cert
    bin/lab fix NAME             undo every break

SQL Server is ms19, ms22, ms25 and ms25s, which takes nothing but strict encryption. Starting one accepts Microsoft's terms for the Developer edition, so it has to be named.
"""

import base64
import concurrent.futures
import hashlib
import hmac
import os
import re
import secrets
import subprocess
import sys
import tempfile
import time

import duck

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CERTIFICATES = os.path.join(ROOT, "build", "lab", "certificates")
# The image that has tc in it.
HELPER = "bloodql-lab-helper"
LABEL = "co.bloodql.lab"
PASSWORD = "lab-only"
# SQL Server refuses a password without a large letter and a number.
STRONG = "Lab-only-1"
ORDERS = 10_000

# Fixed versions, so a failure is never caused by a server that changed by itself.
SERVERS = {
    "pg94": (56504, "postgres:9.4.26-alpine@sha256:59208fe6e5a2d2868fcc935b4a034192b5bf868e144e4a117826f3782282bd8e"),
    "pg95": (56505, "postgres:9.5-alpine@sha256:b1d91bceef1fbbd64ea5d8afc3d257fbc4ffe23c5b3425ccc72b52f9c500fbb6"),
    "pg96": (56506, "postgres:9.6-alpine@sha256:8342bcb43446694428ec6594e72e4299692854f0fc3aca090b0ab46f4c7f32a1"),
    "pg10": (56510, "postgres:10-alpine@sha256:63cfb6eac6b362c7c994f22c3804c61b31898cf0cb52f8e7e86bd99a244f4366"),
    "pg11": (56511, "postgres:11-alpine@sha256:ea50b9fd617b66c9135816a4536cf6e0697d4eea7014a7194479c95f6edd5ef9"),
    "pg12": (56512, "postgres:12-alpine@sha256:7c8f4870583184ebadf7f17a6513620aac5f365a7938dc6a6911c1d5df2f481a"),
    "pg13": (56513, "postgres:13-alpine@sha256:fb9065b6e3e213bdc07edd372a5b2a26245840b7fb65d1fd8b6700106d51805c"),
    "pg14": (56414, "postgres:14-alpine@sha256:e7d9e6aac7fe3232f7661da103aebc0ce38b04105b46af5e9edd5ef6bc343f20"),
    "pg15": (56415, "postgres:15-alpine@sha256:9b8a3e9df409af98166c2faa940273f65a7a09fe4d5639c12027106aaaf3f8c1"),
    "pg16": (56416, "postgres:16-alpine@sha256:e7642ac3e515e24afb33f63eb6a21f3326e4c0ae6110129f5ef206ee48502c93"),
    "pg17": (56417, "postgres:17-alpine@sha256:84962f84a57fd2e6333de040999ad81cb6497e10bbf428579955fec06c5db325"),
    "pg18": (56418, "postgres:18-alpine@sha256:8b91ad9fee480dd9c050dd82285299bd6922db2a7cf19afb00fdb936ec561ce5"),
    "pg19": (56419, "postgres:19-alpine@sha256:6b82e2d3451fb17269ec8993e3aaad8e02f8d729c8c207a0a3cb83a3e938b6b8"),
    "my80": (56480, "mysql:8.0@sha256:7dcddc01f13bab2f15cde676d44d01f61fc9f99fe7785e86196dfc07d358ae2b"),
    "my84": (56484, "mysql:8.4@sha256:40cbe63f35f4ebcf8261d4bf3eceabce8a7d0043fef38b36315206a0c91a60ea"),
    "my9": (56490, "mysql:9@sha256:5f4a2cb7e07ec00c119d129fea05b4f6013017ff1967eec9754c33dbb076be96"),
    "ma106": (56306, "mariadb:10.6@sha256:75079c0fb96894284d00d035bc4bef94234814f6f6c28b79877bc69d3285d760"),
    "ma1011": (56311, "mariadb:10.11@sha256:c337adf7a93246ddfda55015e45c8c7a0c7cb04674e4fcde7f8c471dd4f1cf71"),
    "ma114": (56314, "mariadb:11.4@sha256:a106fece95d9c406df814614fb6c7922df0687a04b38810c794223e12758eca0"),
    "ma118": (56318, "mariadb:11.8@sha256:2b25eed044d8a905fc485627cd479a424b44561ae5f5a39b63cc3e89edbb20d8"),
    "ma131": (56331, "mariadb:13.1@sha256:396c449ce655b679f6abca2ecbcf7c2dfe1df233b3f22d83f2db17d5fcd1006c"),
    "ch24": (56424, "clickhouse/clickhouse-server:24.8@sha256:1ffa82edee000a42c09313bd9f1293d94c570aee74babc1b3ca9983a35fa597b"),
    "ch26": (56426, "clickhouse/clickhouse-server@sha256:30aaf1793584875cc525690af0bb7c8efe96523fc1346e03a29fd9345e1a292d"),
    "ms19": (56619, "mcr.microsoft.com/mssql/server@sha256:e3c2c8911e8f28802fc739927755be889bb28576442a639275f2cf6c4a3dce5e"),
    "ms22": (56622, "mcr.microsoft.com/mssql/server@sha256:aa8b3d8c1fcfbc2613c30c9f47df4cdb83cca7d1af3793809be23d9268dc8aff"),
    "ms25": (56625, "mcr.microsoft.com/mssql/server@sha256:8b39805405ae65bd6342cc9e848ee8fe33f7af819b85899654610c368ebfb901"),
    # The same once more, which hangs up on whoever does not speak TDS 8, the strict encryption.
    "ms25s": (56635, "mcr.microsoft.com/mssql/server@sha256:8b39805405ae65bd6342cc9e848ee8fe33f7af819b85899654610c368ebfb901"),
    # Its HTTPS, where everybody shows who they are, is twenty above that.
    "tr484": (56584, "trinodb/trino:484@sha256:0d22d9d4333a49dbb3194118d9a14e6726ed90f7eb76afdfe883df90a8b6ece1"),
}
# What the pretend company behind the sign-in of Trino runs on.
COMPANY = "python:3-alpine@sha256:0f9552bb28711333da16915ec146f5e6bb44a7fdac9ced15dc17c2e0206346dd"


class Refused(Exception):
    pass


def docker(*arguments, check=True, **options):
    done = subprocess.run(["docker", *arguments], capture_output=True, text=True, **options)
    if check and done.returncode:
        raise Refused(done.stderr.strip() or done.stdout.strip())
    return done


def container(name):
    if name not in SERVERS:
        raise Refused(f"{name} is not a lab server. They are {', '.join(SERVERS)}.")
    return f"bloodql-lab-{name}"


def ours(name):
    """The container, but only if this lab made it. Nothing else is ever stopped, changed or removed."""
    full = container(name)
    label = docker("inspect", "-f", '{{index .Config.Labels "' + LABEL + '"}}', full, check=False)
    if label.returncode:
        return None
    if label.stdout.strip() != name:
        raise Refused(f"A container called {full} exists, but the lab did not start it, so it is left alone.")
    return full


def running(name):
    full = ours(name)
    return bool(full) and docker("inspect", "-f", "{{.State.Running}} {{.State.Paused}}", full).stdout.split() == ["true", "false"]


def is_mysql(name):
    """MySQL and MariaDB, which speak the same language on the line."""
    return name.startswith(("my", "ma"))


def is_mariadb(name):
    return name.startswith("ma")


def is_clickhouse(name):
    return name.startswith("ch")


def is_sqlserver(name):
    return name.startswith("ms")


def is_trino(name):
    return name.startswith("tr")


def link(name, database="shop", user=None, password=None):
    container(name)
    if is_sqlserver(name):
        return f"sqlserver://{user or 'sa'}:{password or STRONG}@127.0.0.1:{SERVERS[name][0]}/{database}"
    password = PASSWORD if password is None else password
    if is_mysql(name):
        return f"mysql://{user or 'root'}:{password}@127.0.0.1:{SERVERS[name][0]}/{database}"
    if is_clickhouse(name):
        return f"clickhouse://{user or 'default'}:{password}@127.0.0.1:{SERVERS[name][0]}/{database}"
    if is_trino(name):
        return f"trino://{user or 'reader'}@127.0.0.1:{SERVERS[name][0]}/{database}"
    user = user or "postgres"
    return f"postgres://{user}:{password}@127.0.0.1:{SERVERS[name][0]}/{database}"


def psql(name, *arguments, database="shop", **options):
    full = ours(name)
    if not full:
        raise Refused(f"{name} is not running. Start it with bin/lab up {name}")
    interactive = ["-i"] if "input" in options else []
    return docker("exec", *interactive, "-e", "PGTZ=UTC", full, "psql", "-X", "-U", "postgres", "-d", database, *arguments, **options)


def mysql(name, *arguments, database="shop", **options):
    full = ours(name)
    if not full:
        raise Refused(f"{name} is not running. Start it with bin/lab up {name}")
    interactive = ["-i"] if "input" in options else []
    return docker("exec", *interactive, "-e", f"MYSQL_PWD={PASSWORD}", full, *(["mariadb", "--skip-ssl"] if is_mariadb(name) else ["mysql"]), "--default-character-set=utf8mb4", "-uroot", *([database] if database else []), *arguments, **options)


def clickhouse(name, *arguments, database="shop", **options):
    full = ours(name)
    if not full:
        raise Refused(f"{name} is not running. Start it with bin/lab up {name}")
    interactive = ["-i"] if "input" in options else []
    return docker("exec", *interactive, full, "clickhouse-client", "--password", PASSWORD, "--database", database, *arguments, **options)


def sqlserver(name, *arguments, database="shop", **options):
    full = ours(name)
    if not full:
        raise Refused(f"{name} is not running. Start it with bin/lab up {name}")
    # -b ends with an error when a statement fails, -I takes "names in quotes" as the app does, and -f is the encoding.
    trust = ["-Ns", "-J", "/var/opt/mssql/lab.crt"] if name == "ms25s" else ["-C"]
    return docker("exec", "-i", "-e", f"SQLCMDPASSWORD={STRONG}", full, "/opt/mssql-tools18/bin/sqlcmd", "-b", "-I", *trust, "-S", "127.0.0.1", "-U", "sa", "-d", database,
                  "-h", "-1", "-W", "-f", "65001", *arguments, **options)


def trino_key(full):
    """Gives a new server a key of its own that tokens are signed with."""
    with tempfile.NamedTemporaryFile("wb") as copy:
        copy.write(base64.b64encode(secrets.token_bytes(48)))
        copy.flush()
        os.chmod(copy.name, 0o644)
        docker("cp", copy.name, f"{full}:/etc/trino/jwt.key")


def trino_company(name):
    """Starts the pretend company whose sign-in this server asks, and writes the settings with the address it has now."""
    full, company = container(name), container(name) + "-company"
    with open(os.path.join(ROOT, "lab", "trino", "signs.py")) as f:
        script = f.read()
    if docker("inspect", company, check=False).returncode:
        docker("run", "-d", "--name", company, "--label", f"{LABEL}={name}-company", "-p", "127.0.0.1:56644:8000", COMPANY, "python3", "-c", script)
    docker("start", company)
    address = docker("inspect", "-f", "{{.NetworkSettings.Networks.bridge.IPAddress}}", company).stdout.strip()
    with open(os.path.join(ROOT, "lab", "trino", "config.properties")) as f:
        settings = f.read().replace("COMPANY", address)
    with tempfile.NamedTemporaryFile("w") as copy:
        copy.write(settings)
        copy.flush()
        os.chmod(copy.name, 0o644)
        docker("cp", copy.name, f"{full}:/etc/trino/config.properties")
        docker("cp", os.path.join(CERTIFICATES, "ca.crt"), f"{full}:/etc/trino/clients.pem")


def trino_token(full):
    """Writes a token for the reader. Every checkout of BloodQL has its own copy, for the one server they share."""
    key = base64.b64decode(docker("exec", full, "cat", "/etc/trino/jwt.key").stdout)
    plain = lambda data: base64.urlsafe_b64encode(data).rstrip(b"=")
    said = plain(b'{"alg":"HS256","typ":"JWT"}') + b"." + plain(b'{"sub":"reader"}')
    os.makedirs(os.path.join(ROOT, "build", "lab"), exist_ok=True)
    with open(os.path.join(ROOT, "build", "lab", "trino.token"), "wb") as f:
        f.write(said + b"." + plain(hmac.new(key, said, hashlib.sha256).digest()))


def trino(name, *arguments, database="shop", **options):
    full = ours(name)
    if not full:
        raise Refused(f"{name} is not running. Start it with bin/lab up {name}")
    interactive = ["-i"] if "input" in options else []
    return docker("exec", *interactive, full, "trino", "--server", "http://127.0.0.1:8080", "--user", "reader", "--catalog", database, *arguments, **options)


def openssl(*arguments):
    subprocess.run(["openssl", *arguments], check=True, capture_output=True, cwd=CERTIFICATES)


def make_certificates():
    """A private authority, one good certificate, and one for each way a certificate can be wrong."""
    if os.path.exists(os.path.join(CERTIFICATES, "done")):
        return
    os.makedirs(CERTIFICATES, exist_ok=True)

    def authority(name):
        openssl("req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256", "-nodes", "-days", "3650",
                "-subj", f"/CN=BloodQL lab {name}", "-keyout", f"{name}.key", "-out", f"{name}.crt",
                "-addext", "basicConstraints=critical,CA:TRUE")

    def certificate(name, signer, names, *dates):
        with open(os.path.join(CERTIFICATES, f"{name}.ext"), "w") as f:
            f.write(f"subjectAltName={names}\nbasicConstraints=CA:FALSE\n")
        openssl("req", "-new", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256", "-nodes",
                "-subj", f"/CN={name}", "-keyout", f"{name}.key", "-out", f"{name}.csr")
        openssl("x509", "-req", "-in", f"{name}.csr", "-CA", f"{signer}.crt", "-CAkey", f"{signer}.key",
                "-CAcreateserial", "-extfile", f"{name}.ext", "-out", f"{name}.crt", *(dates or ("-days", "3650")))

    here = "DNS:localhost,IP:127.0.0.1"
    authority("ca")
    authority("unknown-ca")
    certificate("good", "ca", here)
    certificate("expired", "ca", here, "-not_before", "20240101000000Z", "-not_after", "20240201000000Z")
    certificate("wrong-name", "ca", "DNS:other.example.com")
    certificate("unknown", "unknown-ca", here)
    openssl("req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256", "-nodes", "-days", "3650",
            "-subj", "/CN=localhost", "-addext", f"subjectAltName={here}", "-keyout", "self-signed.key", "-out", "self-signed.crt")
    open(os.path.join(CERTIFICATES, "done"), "w").close()


last_swap = 0


def log(full, since):
    done = subprocess.run(["docker", "logs", "--since", since, full], capture_output=True, text=True)
    return done.stdout + done.stderr


def use_certificate(name, which):
    """Gives a running server another certificate, without restarting it."""
    full = ours(name)
    if is_clickhouse(name):
        # It looks at the time of the file in whole seconds, so two swaps within one of them must not have the same.
        global last_swap
        last_swap = max(int(time.time()), last_swap + 1)
        for kind in ("crt", "key"):
            # The newest image has no shell inside. These keys are worth nothing, so everyone in there may read them.
            with tempfile.NamedTemporaryFile("w") as copy:
                with open(os.path.join(CERTIFICATES, f"{which}.{kind}")) as f:
                    copy.write(f.read())
                copy.flush()
                os.chmod(copy.name, 0o644)
                os.utime(copy.name, (last_swap, last_swap))
                docker("cp", copy.name, f"{full}:/etc/clickhouse-server/lab.{kind}")
        if running(name):
            clickhouse(name, "--query", "system reload config", database="default")
        return
    if is_sqlserver(name):
        # It reads the certificate only when it starts.
        if running(name):
            # What big tests wrote is put in its place first. Otherwise every start does it all again, which took twenty seconds.
            try:
                sqlserver(name, "-Q", "exec sp_msforeachdb 'if ''?'' <> ''tempdb'' and databasepropertyex(''?'', ''status'') = ''online'' begin use [?]; checkpoint end'", database="master")
            except (Refused, subprocess.CalledProcessError):
                pass  # The one with strict encryption lets nobody in while its certificate is a bad one.
        for kind in ("crt", "key"):
            with tempfile.NamedTemporaryFile("w") as copy:
                with open(os.path.join(CERTIFICATES, f"{which}.{kind}")) as f:
                    copy.write(f.read())
                copy.flush()
                os.chmod(copy.name, 0o644)
                docker("cp", copy.name, f"{full}:/var/opt/mssql/lab.{kind}")
        if running(name):
            # Docker's signal to stop never reaches the server, which ends at once when it is told in SQL.
            try:
                if name != "ms25s":
                    sqlserver(name, "-Q", "shutdown with nowait", database="master")
            except (Refused, subprocess.CalledProcessError):
                pass  # The line breaks off together with the server.
            docker("stop", "-t", "0" if name == "ms25s" else "10", full)
            begun = str(int(time.time()))
            docker("start", full)
            wait_until_ready(name)
            # It answers before it has read its databases again, and with a bad certificate only its own log can be asked.
            until = time.time() + 150
            while time.time() < until and "Recovery is complete" not in log(full, begun):
                time.sleep(0.2)
        return
    if is_trino(name):
        # One file with both in it, which it looks at again every minute. A restart takes it at once.
        with tempfile.NamedTemporaryFile("w") as copy:
            for kind in ("key", "crt"):
                with open(os.path.join(CERTIFICATES, f"{which}.{kind}")) as f:
                    copy.write(f.read())
            copy.flush()
            os.chmod(copy.name, 0o644)
            docker("cp", copy.name, f"{full}:/etc/trino/server.pem")
        if running(name):
            docker("restart", "-t", "5", full)
            wait_until_ready(name)
        return
    if is_mariadb(name):
        for kind in ("crt", "key"):
            with tempfile.NamedTemporaryFile("w") as copy:
                with open(os.path.join(CERTIFICATES, f"{which}.{kind}")) as f:
                    copy.write(f.read())
                copy.flush()
                os.chmod(copy.name, 0o644)
                docker("cp", copy.name, f"{full}:/etc/mysql/lab.{kind}")
        if running(name):
            mysql(name, "-e", "flush ssl", database=None)
        return
    if is_mysql(name):
        for kind in ("crt", "key"):
            with open(os.path.join(CERTIFICATES, f"{which}.{kind}")) as f:
                docker("exec", "-i", "-u", "mysql", full, "sh", "-c", f"umask 077; cat > /var/lib/mysql/lab.{kind}", input=f.read())
        # Newer versions refuse a certificate whose authority they do not have.
        authority = {"unknown": "unknown-ca", "self-signed": "self-signed"}.get(which, "ca")
        with open(os.path.join(CERTIFICATES, f"{authority}.crt")) as f:
            docker("exec", "-i", "-u", "mysql", full, "sh", "-c", "cat > /var/lib/mysql/lab-ca.crt", input=f.read())
        mysql(name, "-e", "set persist ssl_ca = '/var/lib/mysql/lab-ca.crt'; set persist ssl_cert = '/var/lib/mysql/lab.crt'; set persist ssl_key = '/var/lib/mysql/lab.key'; alter instance reload tls")
        return
    for kind in ("crt", "key"):
        with open(os.path.join(CERTIFICATES, f"{which}.{kind}")) as f:
            place = f"/var/lib/postgresql/lab.{kind}"
            docker("exec", "-i", "-u", "postgres", full, "sh", "-c", f"umask 077; cat > {place}", input=f.read())
    for setting in ("ssl_cert_file = '/var/lib/postgresql/lab.crt'", "ssl_key_file = '/var/lib/postgresql/lab.key'", "ssl = on"):
        docker("exec", full, "psql", "-X", "-U", "postgres", "-qc", f"alter system set {setting}")
    docker("exec", full, "psql", "-X", "-U", "postgres", "-qAtc", "select pg_reload_conf()")
    if name in ("pg94", "pg95", "pg96"):
        # Before version 10 a server only takes a certificate when it starts.
        docker("restart", "-t", "20", full)
        wait_until_ready(name)


def wait_until_ready(name):
    full = ours(name)
    # The image starts a private server first to set itself up. Only the real one listens on TCP.
    if is_clickhouse(name):
        for _ in range(600):
            # The private server the image sets itself up with does not listen where the health page is asked for.
            if docker("exec", full, "clickhouse-client", "--host", "127.0.0.1", "--password", PASSWORD, "--query", "select 1", check=False).returncode == 0:
                return
            time.sleep(0.1)
        raise Refused(f"{name} did not start. See docker logs {full}")
    if name == "ms25s":
        # Microsoft's own program does not get past an expired certificate here, so the server's log has to do.
        began = docker("inspect", "-f", "{{.State.StartedAt}}", full).stdout.strip()
        for _ in range(900):
            told = docker("logs", "--since", began, full, check=False)
            if "Recovery is complete" in told.stdout + told.stderr:
                return
            time.sleep(0.2)
        raise Refused(f"{name} did not start. See docker logs {full}")
    if is_sqlserver(name):
        for _ in range(900):
            if sqlserver(name, "-l", "2", "-Q", "select 1", database="master", check=False).returncode == 0:
                return
            time.sleep(0.2)
        raise Refused(f"{name} did not start. See docker logs {full}")
    if is_trino(name):
        for _ in range(600):
            if trino(name, "--execute", "select 1", database="tpch", check=False).returncode == 0:
                return
            time.sleep(0.2)
        raise Refused(f"{name} did not start. See docker logs {full}")
    if is_mysql(name):
        for _ in range(900):
            if docker("exec", "-e", f"MYSQL_PWD={PASSWORD}", full, "mariadb" if is_mariadb(name) else "mysql", "-h127.0.0.1", "-uroot", "-e", "select 1", check=False).returncode == 0:
                return
            time.sleep(0.1)
        raise Refused(f"{name} did not start. See docker logs {full}")
    for _ in range(300):
        if docker("exec", full, "pg_isready", "-q", "-h", "127.0.0.1", "-U", "postgres", check=False).returncode == 0:
            return
        time.sleep(0.1)
    raise Refused(f"{name} did not start. See docker logs {full}")


# The PostgreSQL that other tools try things on. BLOODQL_LAB_PG=pg94 runs any of them on another one.
PG = os.environ.get("BLOODQL_LAB_PG", "pg19")
PG_PORT = (56500 if PG in ("pg94", "pg95", "pg96", "pg10", "pg11", "pg12", "pg13") else 56400) + int(PG[3:] if PG in ("pg94", "pg95", "pg96") else PG[2:])


# The same for MySQL. BLOODQL_LAB_MY=ma131 puts MariaDB in its place, whose image from 11 on only has clients with names of its own.
MY = os.environ.get("BLOODQL_LAB_MY", "my9")
MY_PORT = SERVERS[MY][0]
MY_CLIENT = "mariadb" if MY.startswith("ma") else "mysql"


def my_words(sql):
    """SQL written for MySQL, in the words MariaDB knows."""
    return sql.replace("cte_max_recursion_depth", "max_recursive_iterations") if MY_CLIENT == "mariadb" else sql


def words(sql, name=PG):
    """SQL written for a new PostgreSQL, in the words an older one knows."""
    version = 9 if name in ("pg94", "pg95", "pg96") else int(name[2:])
    if version < 10:
        sql = re.sub(r"bigint generated (always|by default) as identity", "bigserial", sql)
    if name == "pg94":
        sql = re.sub(r"jsonb_build_object(\([^()]*\))", r"json_build_object\1::jsonb", sql)
    if version < 12:
        sql = re.sub(r"(bigint|numeric) generated always as \(\w+ \* 2\) stored", r"\1 default 0", sql)
    if version < 13:
        # Nobody can be in a database that goes, and the server only sends them away itself since 13.
        sql = re.sub(r"(drop database (?:if exists )?\"?(\w+)\"?) with \(force\)", r"select pg_terminate_backend(pid) from pg_stat_activity where datname = '\2';\n\1", sql)
    return sql


def script_for(name, file):
    """A script for Postgres without the lines that end in `-- since 12` or `-- before 12` and are for another server."""
    server = int(psql(name, "-qAtc", "show server_version_num").stdout)
    with open(os.path.join(ROOT, "lab", file)) as f:
        lines = f.readlines()
    kept = []
    for line in lines:
        mark = re.search(r"-- (since|before) (\d+)(?:\.(\d+))?$", line.rstrip())
        # 9.5 calls itself 90500, and 12 calls itself 120000.
        if not mark or (server >= int(mark[2]) * 10_000 + int(mark[3] or 0) * 100) == (mark[1] == "since"):
            kept.append(line)
    return "".join(kept)


def add_ways_in(name):
    """One user for every way to sign in that MariaDB has and MySQL does not, each only where the version knows it."""
    if mysql(name, "-Ne", "select user from mysql.user where user = 'edward'").stdout.strip():
        return
    grant = "grant select on shop.* to"
    mysql(name, "-e", f"install soname 'auth_ed25519'; create user edward identified via ed25519 using password('lab-édward'); {grant} edward; grant select on objects.* to edward")
    if name in ("ma118", "ma131"):
        mysql(name, "-e", f"install soname 'auth_parsec'; create user parsival identified via parsec using password('lab-pärsec'); {grant} parsival")
    if name in ("ma114", "ma118", "ma131"):
        mysql(name, "-e", "install soname 'auth_mysql_sha2'")
        # It makes the key that unencrypted lines need only when it starts.
        docker("restart", ours(name))
        wait_until_ready(name)
        mysql(name, "-e", f"create user shandy identified via caching_sha2_password using password('lab-sha'); {grant} shandy")
    # A user of the system inside the container, which PAM asks for the password of.
    docker("exec", ours(name), "sh", "-c", "useradd paula; echo paula:lab-pam | chpasswd; printf 'auth required pam_unix.so\\naccount required pam_unix.so\\n' > /etc/pam.d/mariadb")
    mysql(name, "-e", f"install soname 'auth_pam'; create user paula identified via pam; {grant} paula")


def add_objects(name):
    """A second database with one of every kind of thing in it. Made once, then only read."""
    if is_trino(name):
        return
    if is_clickhouse(name):
        if clickhouse(name, "--query", "exists database objects", database="default").stdout.strip() != "1":
            with open(os.path.join(ROOT, "lab", "objects.clickhouse.sql")) as f:
                clickhouse(name, "--multiquery", "--allow_experimental_projection_optimization", "1", database="default", input=f.read())
        return
    if is_sqlserver(name):
        # The tests make and drop what they need in bloodql_test. The shop is only read.
        have = sqlserver(name, "-Q", "set nocount on; select name from sys.databases", database="master").stdout.split()
        if "bloodql_test" not in have:
            sqlserver(name, "-Q", "create database bloodql_test", database="master")
        if "shop" not in have:
            sqlserver(name, "-Q", "create database shop", database="master")
            with open(os.path.join(ROOT, "lab", "shop.sqlserver.sql")) as f:
                made = sqlserver(name, "-v", f"orders={ORDERS}", "-i", "/dev/stdin", input=f.read(), check=False)
            if made.returncode:
                # Half a shop would be taken for a whole one the next time.
                sqlserver(name, "-Q", "alter database shop set single_user with rollback immediate; drop database shop", database="master")
                raise Refused(f"The shop could not be made in {name}. {made.stdout.strip()}")
        return
    if is_mysql(name):
        if not mysql(name, "-Ne", "show databases like 'objects'").stdout.strip():
            with open(os.path.join(ROOT, "lab", "objects.mariadb.sql" if is_mariadb(name) else "objects.mysql.sql")) as f:
                mysql(name, database=None, input=f.read())
        return
    if psql(name, "-qAtc", "select 1 from pg_database where datname = 'objects'").stdout.strip():
        return
    psql(name, "-qc", "create database objects")
    psql(name, "-q", "-f", "-", database="objects", input=script_for(name, "objects.sql"))


def up(name):
    if running(name):
        add_objects(name)
        if is_trino(name):
            trino_token(container(name))
        return f"{name} is already up"
    full = ours(name)
    if full:
        fix(name)
        return f"{name} is up again"
    port, image = SERVERS[name]
    if is_clickhouse(name):
        docker("create", "--name", container(name), "--label", f"{LABEL}={name}", "-p", f"127.0.0.1:{port}:8123", "-p", f"127.0.0.1:{port + 20}:8443",
               "--ulimit", "nofile=262144:262144", "-e", f"CLICKHOUSE_PASSWORD={PASSWORD}", "-e", "CLICKHOUSE_DEFAULT_ACCESS_MANAGEMENT=1", image)
        docker("cp", os.path.join(ROOT, "lab", "clickhouse.xml"), f"{container(name)}:/etc/clickhouse-server/config.d/lab.xml")
        docker("cp", os.path.join(ROOT, "lab", "clickhouse-users.xml"), f"{container(name)}:/etc/clickhouse-server/users.d/lab.xml")
        use_certificate(name, "good")
        docker("start", container(name))
        wait_until_ready(name)
        clickhouse(name, "--query", "create database shop", database="default")
        with open(os.path.join(ROOT, "lab", "shop.clickhouse.sql")) as f:
            clickhouse(name, "--multiquery", input=f.read().replace("{orders}", str(ORDERS)))
        add_objects(name)
        return f"{name} is up at {link(name)}"
    if is_sqlserver(name):
        docker("create", "--name", container(name), "--label", f"{LABEL}={name}", "-p", f"127.0.0.1:{port}:1433", "--memory", "5g",
               "-e", "ACCEPT_EULA=Y", "-e", "MSSQL_PID=Developer", "-e", f"MSSQL_SA_PASSWORD={STRONG}", "-e", "MSSQL_MEMORY_LIMIT_MB=3072", "-e", "MSSQL_TELEMETRY_ENABLED=false", image)
        docker("cp", os.path.join(ROOT, "lab", "sqlserver-strict.conf" if name == "ms25s" else "sqlserver.conf"), f"{container(name)}:/var/opt/mssql/mssql.conf")
        use_certificate(name, "good")
        docker("start", container(name))
        wait_until_ready(name)
        add_objects(name)
        return f"{name} is up at {link(name)}"
    if is_trino(name):
        # Its catalog called shop is the shop of pg19, so that one has to be there.
        if not running("pg19"):
            up("pg19")
        docker("create", "--name", container(name), "--label", f"{LABEL}={name}", "-p", f"127.0.0.1:{port}:8080", "-p", f"127.0.0.1:{port + 20}:8443",
               "--memory", "4g", "--cpus", "4", "--link", container("pg19"), image)
        docker("cp", os.path.join(ROOT, "lab", "trino") + "/.", f"{container(name)}:/etc/trino")
        trino_key(container(name))
        trino_company(name)
        use_certificate(name, "good")
        docker("start", container(name))
        wait_until_ready(name)
        trino_token(container(name))
        return f"{name} is up at {link(name)}"
    if is_mariadb(name):
        docker("create", "--name", container(name), "--label", f"{LABEL}={name}", "-p", f"127.0.0.1:{port}:3306",
               "-e", f"MARIADB_ROOT_PASSWORD={PASSWORD}", "-e", "MARIADB_DATABASE=shop", image,
               "--innodb-flush-log-at-trx-commit=0", "--ssl-cert=/etc/mysql/lab.crt", "--ssl-key=/etc/mysql/lab.key",
               # The oldest knows no authority, so it refuses every client certificate.
               *([] if name == "ma106" else ["--ssl-ca=/etc/mysql/clients.crt"]),
               # Off unless somebody turns it on, as most servers have it. The oldest and the newest have it on.
               f"--performance-schema={'ON' if name in ('ma106', 'ma131') else 'OFF'}")
        use_certificate(name, "good")
        docker("cp", os.path.join(CERTIFICATES, "ca.crt"), f"{container(name)}:/etc/mysql/clients.crt")
        docker("start", container(name))
        wait_until_ready(name)
        with open(os.path.join(ROOT, "lab", "shop.mysql.sql")) as f:
            mysql(name, input=f"set @orders = {ORDERS};\n" + f.read())
        add_objects(name)
        add_ways_in(name)
        return f"{name} is up at {link(name)}"
    if is_mysql(name):
        old = ["--mysql-native-password=ON"] if name == "my84" else []
        docker("run", "-d", "--name", container(name), "--label", f"{LABEL}={name}", "-p", f"127.0.0.1:{port}:3306",
               "-e", f"MYSQL_ROOT_PASSWORD={PASSWORD}", "-e", "MYSQL_DATABASE=shop", image,
               "--innodb-flush-log-at-trx-commit=0", "--skip-log-bin", *old)
        wait_until_ready(name)
        use_certificate(name, "good")
        with open(os.path.join(ROOT, "lab", "shop.mysql.sql")) as f:
            mysql(name, input=f"set @orders = {ORDERS};\n" + f.read())
        if name != "my9":
            mysql(name, "-e", "create user old_way identified with mysql_native_password by 'lab-old'; grant select on shop.* to old_way")
        add_objects(name)
        return f"{name} is up at {link(name)}"
    docker("run", "-d", "--name", container(name), "--label", f"{LABEL}={name}", "-p", f"127.0.0.1:{port}:5432",
           "-e", f"POSTGRES_PASSWORD={PASSWORD}", "-e", "POSTGRES_DB=shop", image,
           "-c", "fsync=off", "-c", "shared_preload_libraries=pg_stat_statements")
    wait_until_ready(name)
    use_certificate(name, "good")
    psql(name, "-q", "-v", f"orders={ORDERS}", "-f", "-", input=script_for(name, "shop.sql"))
    add_objects(name)
    return f"{name} is up at {link(name)}"


def down(name):
    full = ours(name)
    if not full:
        return f"{name} was not running"
    docker("rm", "-f", "-v", full)
    if is_trino(name):
        docker("rm", "-f", "-v", full + "-company", check=False)
    return f"{name} is gone"


def network(name, *arguments, check=True):
    """Runs tc inside the server's own network, so nothing outside this one container slows down."""
    # Made once and with a good line, because over the slow one it would take minutes to get tc.
    if docker("image", "inspect", HELPER, check=False).returncode:
        docker("build", "-q", "-t", HELPER, "--label", f"{LABEL}=helper", "-", input=f"FROM {SERVERS['pg18'][1]}\nRUN apk add -q --no-cache iproute2-tc\n")
    return docker("run", "--rm", "--label", f"{LABEL}=helper", "--network", f"container:{ours(name)}", "--cap-add", "NET_ADMIN",
                  "--entrypoint", "tc", HELPER, *[word for part in arguments for word in part.split()], check=check)


def break_it(name, how):
    full = ours(name)
    if not full:
        raise Refused(f"{name} is not running. Start it with bin/lab up {name}")
    if how == "cut":
        docker("pause", full)
        return f"{name} no longer answers, though its connections still look open"
    if how == "slow":
        network(name, "qdisc replace dev eth0 root netem delay 2000ms loss 5%")
        return f"{name} answers two seconds late and loses 5% of its packets"
    if how == "stop":
        docker("stop", "-t", "0", full)
        return f"{name} is stopped"
    if how == "expire-cert":
        use_certificate(name, "expired")
        return f"{name} now has an expired certificate"
    raise Refused("It can be broken with cut, slow, stop or expire-cert.")


def fix(name):
    full = ours(name)
    if not full:
        raise Refused(f"{name} is not running. Start it with bin/lab up {name}")
    docker("unpause", full, check=False)
    if is_trino(name):
        trino_company(name)
    docker("start", full)
    wait_until_ready(name)
    if "netem" in network(name, "qdisc show dev eth0").stdout:
        network(name, "qdisc del dev eth0 root")
    use_certificate(name, "good")
    return f"{name} is fixed"


def every(action, names):
    """Runs `action` for several servers at once and prints each result."""
    with concurrent.futures.ThreadPoolExecutor() as pool:
        for line in pool.map(action, names):
            print(line, flush=True)


def main(arguments):
    command, rest = (arguments[0], arguments[1:]) if arguments else ("help", [])
    if command == "up":
        [container(name) for name in rest]
        make_certificates()
        duck.fetch()
        every(up, rest or [name for name in SERVERS if not is_sqlserver(name)])
    elif command == "down":
        [container(name) for name in rest]
        every(down, rest or SERVERS)
    elif command == "status":
        for name in SERVERS:
            print(f"{name}  {'up  ' + link(name) if running(name) else 'down'}")
    elif command == "link" and len(rest) == 1:
        print(link(*rest))
    elif command == "psql" and rest:
        done = psql(*rest)
        sys.stdout.write(done.stdout)
        sys.stderr.write(done.stderr)
    elif command == "break" and len(rest) == 2:
        print(break_it(*rest))
    elif command == "fix" and len(rest) == 1:
        print(fix(*rest))
    else:
        print(__doc__.strip())
        return 0 if command == "help" else 1
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv[1:]))
    except Refused as why:
        print(why, file=sys.stderr)
        sys.exit(1)
