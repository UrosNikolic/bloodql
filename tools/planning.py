#!/usr/bin/env python3
"""Reads schemas that real databases wrote, and runs what BloodQL makes of them in all four kinds of databases.

The files in tests/plans came from pg_dump, mysqldump, ClickHouse and the shell of SQLite. The databases here are
started for this check only and thrown away after it, since a schema of a plan is a whole database in some of them.
"""
import glob
import os
import re
import sqlite3
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor

import files
import lab

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PLANS = os.path.join(ROOT, "tests", "plans")
KINDS = {"pg": "postgres", "my": "mysql", "ch": "clickhouse", "lite": "sqlite", "shop.dbml": "postgres"}
OWN = {"mysql": ("mysql", "sys", "information_schema", "performance_schema"), "clickhouse": ("system", "INFORMATION_SCHEMA", "information_schema", "default")}
SERVERS = {"postgres": ("pg19", ["-e", f"POSTGRES_PASSWORD={lab.PASSWORD}"]), "mysql": ("my84", ["-e", f"MYSQL_ROOT_PASSWORD={lab.PASSWORD}", "--tmpfs", "/var/lib/mysql"]),
           "clickhouse": ("ch26", ["-e", f"CLICKHOUSE_PASSWORD={lab.PASSWORD}"])}


def called(kind):
    return f"bloodql-lab-plan-{kind}-{os.getpid()}"


def inside(kind, command, text=None):
    return subprocess.run(["docker", "exec", "-i", called(kind)] + command, input=text, text=True, capture_output=True)


def ask(kind, sql, base=None):
    if kind == "postgres":
        return inside(kind, ["psql", "-h", "127.0.0.1", "-U", "postgres", "-qtA", "-v", "ON_ERROR_STOP=1", base or "postgres"], sql)
    if kind == "mysql":
        got = inside(kind, ["mysql", "--default-character-set=utf8mb4", "-h", "127.0.0.1", "-uroot", f"-p{lab.PASSWORD}", "-N", base or "mysql"], sql)
        got.stderr = "\n".join(line for line in got.stderr.splitlines() if "Using a password" not in line)
        return got
    return inside(kind, ["clickhouse-client", "--password", lab.PASSWORD, "-n", "-d", base or "default"], sql)


def start(kind):
    server, settings = SERVERS[kind]
    subprocess.run(["docker", "run", "-d", "--rm", "--name", called(kind), *settings, lab.SERVERS[server][1]], check=True, capture_output=True)
    for _ in range(240):
        # MySQL and Postgres start twice, and only the second time they listen here.
        if ask(kind, "select 1").stdout.strip() == "1":
            return
        time.sleep(0.25)
    raise SystemExit(f"{kind} did not start")


def bases(kind):
    return [one for one in ask(kind, "show databases").stdout.split("\n") if one and one not in OWN[kind]]


def tables(kind):
    """How many tables and links there are now."""
    if kind == "clickhouse":
        return int(ask(kind, "select count() from system.tables where database not in ('system', 'INFORMATION_SCHEMA', 'information_schema')").stdout), 0
    if kind == "postgres":
        got = ask(kind, "select (select count(*) from pg_class c join pg_namespace n on n.oid = c.relnamespace where c.relkind in ('r', 'p') and n.nspname not in ('pg_catalog', 'information_schema')), (select count(*) from pg_constraint where contype = 'f')", "plan_test").stdout
        return tuple(int(one) for one in got.strip().split("|"))
    got = ask(kind, "select (select count(*) from information_schema.tables where table_schema not in ('mysql', 'sys', 'information_schema', 'performance_schema')), (select count(*) from information_schema.referential_constraints where constraint_schema <> 'sys')").stdout
    return tuple(int(one) for one in got.strip().split("\t"))


def make(kind, sql):
    """Runs a script in an empty database. Gives what went wrong, what is there, and the schema as the database writes it."""
    if kind == "sqlite":
        base = sqlite3.connect(":memory:")
        try:
            base.executescript(sql)
        except sqlite3.Error as why:
            return str(why), (0, 0), ""
        names = [row[0] for row in base.execute("select name from sqlite_schema where type = 'table' and name not like 'sqlite_%'")]
        links = sum(len({row[0] for row in base.execute(f"pragma foreign_key_list(\"{name.replace(chr(34), chr(34) * 2)}\")")}) for name in names)
        return "", (len(names), links), "".join(f"{row[0]};\n" for row in base.execute("select sql from sqlite_schema where sql is not null"))
    if kind == "postgres":
        ask(kind, "drop database if exists plan_test")
        ask(kind, "create database plan_test")
    else:
        # A name that other databases lean on cannot go first.
        for _ in range(4):
            for one in bases(kind):
                ask(kind, f"drop database `{one.replace('`', '``')}`")
        ask(kind, "create database plan_test")
    ran = ask(kind, sql, "plan_test")
    if ran.returncode != 0:
        return ran.stderr.strip()[:600], (0, 0), ""
    if kind == "postgres":
        text = inside(kind, ["pg_dump", "-U", "postgres", "-s", "plan_test"]).stdout
    elif kind == "mysql":
        names = bases(kind)
        text = inside(kind, ["mysqldump", "-uroot", f"-p{lab.PASSWORD}", "--no-data", "--databases", *names]).stdout
    else:
        text = ask(kind, "select create_table_query || ';' from system.tables where database not in ('system', 'INFORMATION_SCHEMA', 'information_schema') format TSVRaw").stdout
    return "", tables(kind), text


def plain(text):
    """What a schema says, without the places it is in and the order it is told in."""
    text = re.sub(r'\b(public|plan_test)\.', "", text)
    return sorted(line.strip() for line in text.splitlines() if line.strip())


def large(agent):
    """The 640 tables of the lab, read from one file."""
    dump = subprocess.run(["docker", "exec", lab.container("pg19"), "pg_dump", "-U", "postgres", "-s", "big_company"], capture_output=True, text=True).stdout
    path = os.path.join(agent.home, "large.sql")
    with open(path, "w") as f:
        f.write(dump)
    began = time.monotonic()
    good, said = agent.tool("plan_schema", file=path, engine="sqlite")
    took = time.monotonic() - began
    if good and "Saved as " in said:
        with open(said.split("Saved as ")[1].split(".sql")[0] + ".sql") as f:
            said = f.read()
    want = len(re.findall(r"^CREATE TABLE ", dump, re.M))
    why, (many, links), _ = make("sqlite", said)
    return good and not why and many == want and links == len(re.findall(r"FOREIGN KEY", dump)) and took < 1.0, f"{many} of {want} tables, {links} links, {took:.2f} s. {why}"


def main():
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        env = dict(os.environ, BLOODQL_HOME=f"{home}/config", XDG_CONFIG_HOME=f"{home}/xdg", HOME=home)
        os.makedirs(f"{home}/config")
        agent = files.Agent(env)
        agent.home = home
        wrong, again, worded = {}, {}, {}
        try:
            with ThreadPoolExecutor(3) as pool:
                list(pool.map(start, SERVERS))
            paths = sorted(glob.glob(f"{PLANS}/*"))
            plans = {}
            for path in paths:
                name = os.path.basename(path)
                good, words = agent.tool("plan_schema", file=path, format="dbml")
                plans[name] = words
                for kind in SERVERS.keys() | {"sqlite"}:
                    ok, sql = agent.tool("plan_schema", file=path, engine=kind)
                    # Written as DBML and read again it has to be the same plan.
                    same, second = agent.tool("plan_schema", code=words, engine=kind)
                    if not (good and ok and same):
                        wrong[f"{name} {kind}"] = sql
                        continue
                    if name != "shop.dbml" and plain(re.sub(r"'(\w+)'::[\w.]+", r"'\1'", sql.lower())) != plain(second.lower()):
                        worded[f"{name} {kind}"] = sorted(set(plain(sql.lower())) ^ set(plain(second.lower())))[:6]
                    plans[name, kind] = sql

            def work(kind):
                for path in paths:
                    name = os.path.basename(path)
                    if (name, kind) not in plans:
                        continue
                    sql = plans[name, kind]
                    want = len(re.findall(r"^create table ", sql, re.M)), 0 if kind == "clickhouse" else len(re.findall(r"foreign key \(", sql))
                    why, got, written = make(kind, sql)
                    if why or got != want:
                        wrong[f"{name} in {kind}"] = f"{got} for {want}. {why}"
                    elif next(k for start, k in KINDS.items() if name.startswith(start)) == kind:
                        yield name, written

            with ThreadPoolExecutor(4) as pool:
                made = [pair for all_of in pool.map(lambda kind: list(work(kind)), [*SERVERS, "sqlite"]) for pair in all_of]
            for name, written in made:
                good, words = agent.tool("plan_schema", code=written, format="dbml", engine=next(k for start, k in KINDS.items() if name.startswith(start)))
                # Somebody wrote this one by hand, and a database has names of its own for its types.
                if name.endswith(".dbml"):
                    continue
                if not good or plain(words) != plain(plans[name]):
                    again[name] = sorted(set(plain(words)) ^ set(plain(plans[name])))[:8]
            files.check("PLAN-02", "What pg_dump, mysqldump, ClickHouse and SQLite wrote runs in all four databases", not wrong, wrong)
            files.check("PLAN-03", "A schema made from a plan is that plan, and DBML in between changes nothing", not again and not worded, (again, worded))
            # Every way in, every way out, and what an agent is told when it gets something wrong.
            shop = open(f"{PLANS}/shop.dbml").read()
            off = []
            for asked, right, said in [
                (dict(code=shop), True, "create table"), (dict(code=shop, engine="mysql"), True, "auto_increment"),
                (dict(file=f"{PLANS}/lite_library.sql"), True, "create table"), (dict(code=shop, format="dbml"), True, "Ref: "),
                (dict(code=shop, format="mermaid"), True, "erDiagram"), (dict(code=shop.replace("]", "", 1)), False, "Line "),
                (dict(code="create table a (id int references b (id));"), True, "1 link points at"), (dict(code="select 1"), False, "no create table"),
                (dict(code=shop, format="docx"), False, "format is one of"), (dict(code=shop, engine="oracle"), False, "engine"),
                *[(dict(code=shop, format=form), True, f"diagram.{form}") for form in ("svg", "png", "pdf")]]:
                good, words = agent.tool("plan_schema", **asked)
                if good != right or said not in words:
                    off.append((str(asked)[-60:], good, words[:160]))
            files.check("AGENT-16", "An agent gets a plan as SQL, DBML, Mermaid or a file, and a mistake names its line", not off, off)
            good, said = large(agent)
            files.check("PLAN-04", "A dump of 640 tables is read and written in under a second", good, said)
        finally:
            agent.run.stdin.close()
            agent.run.wait(20)
            for kind in SERVERS:
                subprocess.run(["docker", "stop", "-t", "1", called(kind)], capture_output=True)
    return 1 if files.failed else 0


if __name__ == "__main__":
    sys.exit(main())
