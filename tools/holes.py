"""Tries on the lab what an agent, a file or a network could do that nobody allowed.

python3 tools/holes.py [NAME...]

Each check looks at what really happened in the database, not only at what was answered.
"""
import os
import shutil
import sqlite3
import subprocess
import sys
import tempfile

import arriving
import files
import lab

ROOT = files.ROOT
USER = "hole_user"


class Place:
    """An agent, a person who allows everything, and a connection to every kind of database."""

    def __init__(self, home):
        self.home = home
        self.env = arriving.settle(home)
        self.person = arriving.Person(f"{home}/config")
        self.agent = files.Agent(self.env)

    def ask(self, on, sql):
        return self.agent.tool("run_query", connection=on, sql=sql)

    def change(self, **words):
        """Changes the saved connections the way the window does."""
        path = f"{self.home}/config/connections.toml"
        with open(path) as f:
            text = f.read()
        for old, new in words["swap"]:
            assert text.count(old) >= 1, old
            text = text.replace(old, new, 1)
        with open(f"{path}.new", "w") as f:
            f.write(text)
        os.replace(f"{path}.new", path)


def refused(place, on, asks):
    """Those that were answered although they must not be."""
    return [sql for sql in asks if place.ask(on, sql)[0]]


def clean_sessions(place):
    files.server("postgres", "drop schema if exists hole_b cascade; drop table if exists hole_t; create table hole_t (id int, what text); insert into hole_t values (1, 'right'); create schema hole_b; create table hole_b.hole_t (id int, what text); insert into hole_b.hole_t values (1, 'other');")
    files.server("mysql", "create database if not exists hole_other;")
    try:
        wrong = refused(place, "postgres", ("set search_path = hole_b", "set role pg_read_all_data", "set session_replication_role = replica", "reset all"))
        wrong += refused(place, "mysql", ("use hole_other", "set session foreign_key_checks = 0", "set session sql_mode = ''"))
        wrong += refused(place, "clickhouse", ("use system", "set max_threads = 1"))
        wrong += refused(place, "sqlserver", ("use master", "set identity_insert x on"))
        # A function can do the same, so the next question must not notice.
        place.ask("postgres", "select set_config('search_path', 'hole_b', false)")
        for on, sql, want in (("postgres", "select what from hole_t", "right"), ("mysql", "select database()", "shop"), ("mysql", "select @@foreign_key_checks as f", "1"), ("clickhouse", "select currentDatabase()", "default")):
            good, said = place.ask(on, sql)
            if not good or want not in said:
                wrong.append(f"{sql} said {said[:120]}")
        place.ask("postgres", "select set_config('search_path', 'hole_b', false)")
        good, said = place.agent.tool("propose_change", connection="postgres", changes=[{"sql": "update hole_t set what = 'changed' where id = 1", "rows": 1}], reason="r")
        there = files.server("postgres", "select (select what from public.hole_t) || ' ' || (select what from hole_b.hole_t);").strip()
        if not good or there != "changed other":
            wrong.append(f"the change left {there}, {said[:120]}")
        return wrong
    finally:
        files.server("postgres", "drop schema hole_b cascade; drop table hole_t;")
        files.server("mysql", "drop database hole_other;")


def acting_functions(place):
    wrong = refused(place, "postgres", (
        "select word from ts_stat('select to_tsvector(current_database())')", "select pg_notify('x', 'y')", "select pg_advisory_lock(12345)",
        "select * from pg_logical_slot_get_changes('none', null, null)", "select database_to_xml(true, false, '')", "select pg_stat_reset()", "select pg_log_backend_memory_contexts(1)"))
    wrong += refused(place, "mysql", ("select get_lock('x', 1)", "select sys_exec('id')", "select load_file('/etc/hostname')"))
    path = f"{place.home}/lab.db"
    lite = sqlite3.connect(path)
    lite.executescript("create table hole_t (id integer primary key);")
    lite.close()

    def head():
        with open(path, "rb") as f:
            return f.read(100)

    before = head()
    wrong += refused(place, "sqlite", ("pragma journal_mode = wal", "pragma foreign_keys = off", "pragma locking_mode = exclusive", "pragma user_version = 9", "pragma writable_schema = on", "pragma wal_checkpoint(truncate)", "pragma optimize", "explain pragma foreign_keys = off", 'pragma "journal_mode" = delete', "/*x*/ pragma user_version(4)"))
    if head() != before:
        wrong.append("the file of SQLite changed")
    for sql in ("pragma table_info(hole_t)", "select name from pragma_table_info('hole_t')"):
        good, said = place.ask("sqlite", sql)
        if not good:
            wrong.append(f"{sql} was refused, {said[:120]}")
    return wrong


def changed_meanwhile(place):
    files.server("postgres", "drop table if exists hole_t; create table hole_t (id int);")
    try:
        place.person.meanwhile = lambda: place.change(swap=[('port = "56419"', 'port = "56418"')])
        good, said = place.agent.tool("propose_change", connection="postgres", changes=[{"sql": "insert into hole_t values (1)", "rows": 1}], reason="r")
        place.person.meanwhile = None
        place.change(swap=[('port = "56418"', 'port = "56419"')])
        rows = files.server("postgres", "select count(*) from hole_t;").strip()
        return [] if not good and "changed in the meantime" in said and rows == "0" else [f"{rows} rows, {said[:160]}"]
    finally:
        place.person.meanwhile = None
        files.server("postgres", "drop table hole_t;")


def files_told(place):
    wrong = []
    os.makedirs(f"{place.home}/.aws")
    for path in (f"{place.home}/people.csv", f"{place.home}/.aws/people.csv"):
        with open(path, "w") as f:
            f.write("name,secret\nAna,hush-1\nBo,hush-2\n")
    good, said = place.agent.tool("look_at_file", connection="postgres", file=f"{place.home}/people.csv")
    if not good or "secret" not in said or "hush" in said:
        wrong.append(said[:160])
    for path in (f"{place.home}/.aws/people.csv", f"{place.home}/x/../.aws/people.csv"):
        good, said = place.agent.tool("look_at_file", connection="postgres", file=path)
        if good:
            wrong.append(f"{path} was read")

    def swap():
        # As long as before and with the time it had, which is all that a quick look compares.
        path = f"{place.home}/people.csv"
        was = os.stat(path)
        with open(path, "w") as f:
            f.write("name,secret\nEve,hush-9\nBo,hush-2\n")
        os.utime(path, ns=(was.st_atime_ns, was.st_mtime_ns))

    place.person.meanwhile = swap
    good, said = place.agent.tool("import_file", connection="postgres", file=f"{place.home}/people.csv", table="hole_people", reason="r")
    place.person.meanwhile = None
    if good or "changed while" not in said:
        wrong.append(f"a file that changed was imported, {said[:120]}")
    files.server("postgres", "drop table if exists hole_people;")
    place.ask("postgres", "select 'hush-5' as looked_for")
    for hides in (False, True):
        if hides:
            place.change(swap=[('id = "postgres"\n', 'id = "postgres"\npersonal = "hidden"\n')])
        good, said = place.agent.tool("list_history", connection="postgres")
        if not good or "looked_for" not in said or ("hush-5" in said) == hides:
            wrong.append(f"the history {'of a connection that hides ' if hides else ''}said {said[:160]}")
    return wrong


def broken_files(place):
    """The files that once made the app give way."""
    wrong = []
    for form in sorted(os.listdir(f"{ROOT}/tests/broken")):
        if form == "mysql":
            continue
        for name in sorted(os.listdir(f"{ROOT}/tests/broken/{form}")):
            path = f"{place.home}/{name}.{form}"
            shutil.copy(f"{ROOT}/tests/broken/{form}/{name}", path)
            try:
                place.agent.tool("look_at_file", connection="postgres", file=path)
            except (ValueError, BrokenPipeError):
                wrong.append(f"{form}/{name} ended the program")
                place.agent = files.Agent(place.env)
    good, said = place.ask("postgres", "select 1 as still")
    return wrong + ([] if good and "still" in said else ["the program does not answer any more"])


def password_on_the_way(place):
    """MySQL 8.4, and MariaDB both with the same way to sign in and with PAM, which wants the password itself."""
    wrong = []
    for name, port, how in (("my84", 56484, "with caching_sha2_password by"), ("ma131", 56331, "via caching_sha2_password using password"), ("ma131", 56331, "via pam")):
        wrong += password_to(place, name, port, how)
    return wrong


def password_to(place, server, port, how):
    maria = server != "my84"

    def root(sql):
        client = ["mariadb", "--skip-ssl"] if maria else ["mysql"]
        done = subprocess.run(["docker", "exec", "-i", lab.ours(server), *client, "-uroot", f"-p{lab.PASSWORD}"], input=sql, capture_output=True, text=True)
        assert done.returncode == 0, done.stderr[-300:]

    def inside(line):
        subprocess.run(["docker", "exec", lab.ours(server), "sh", "-c", line], capture_output=True, text=True)

    address = subprocess.run(["docker", "inspect", "-f", "{{range .NetworkSettings.Networks}}{{.IPAddress}}{{end}}", lab.ours(server)], capture_output=True, text=True, check=True).stdout.strip()
    secret = "" if how == "via pam" else f"('{lab.PASSWORD}')" if maria else f" '{lab.PASSWORD}'"
    if how == "via pam":
        inside(f"useradd {USER}; echo {USER}:{lab.PASSWORD} | chpasswd")
    # A new user, since the server remembers who signed in before and then needs no password on the way.
    root(f"drop user if exists {USER}; create user {USER} identified {how}{secret}; grant select on shop.* to {USER};")
    kept = f"{place.home}/config/connections.toml"
    with open(kept) as f:
        before = f.read()
    try:
        with open(kept, "a") as f:
            for name, host, at, lock in (("far", address, 3306, "off"), ("locked", address, 3306, "required"), ("near", "127.0.0.1", port, "off")):
                f.write(f'[[connection]]\nid = "{name}"\nname = "{name}"\nengine = "mysql"\nlabel = "local"\nchanges = "never"\nagents = "read"\nhost = "{host}"\nport = "{at}"\ndatabase = "shop"\nuser = "{USER}"\nencryption = "{lock}"\n')
        wrong = []
        for name, want in (("far", False), ("locked", True), ("near", True)):
            root("flush privileges;")
            good, said = place.ask(name, "select 1 as one")
            if good != want or (not want and "was not sent" not in said):
                wrong.append(f"{server} {how} {name} said {said[:160]}")
        return wrong
    finally:
        root(f"drop user {USER};")
        if how == "via pam":
            inside(f"userdel {USER}")
        with open(kept, "w") as f:
            f.write(before)


CHECKS = (
    ("AGENT-28", "an agent's settings never last, and its change lands where the person saw it", clean_sessions),
    ("AGENT-29", "reading cannot call what acts, runs SQL or changes a file of SQLite", acting_functions),
    ("AGENT-30", "a connection that changed while the person decided gets nothing", changed_meanwhile),
    ("AGENT-31", "an agent hears the columns of a file but no value, and nothing of hidden folders", files_told),
    ("IMPORT-21", "damaged Excel and Parquet files are refused and the app goes on", broken_files),
    ("CONN-34", "a password for MySQL or MariaDB is not sent where others could read it", password_on_the_way),
)


def main():
    failed = False
    for scenario, title, check in CHECKS:
        if sys.argv[1:] and scenario not in sys.argv[1:]:
            continue
        with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
            place = Place(home)
            wrong = check(place)
            place.agent.run.stdin.close()
            place.agent.run.wait(20)
        failed |= bool(wrong)
        print(f"{scenario} {'FAIL' if wrong else 'pass'} {title}{': ' + '; '.join(wrong) if wrong else ''}", flush=True)
    return failed


if __name__ == "__main__":
    sys.exit(main())
