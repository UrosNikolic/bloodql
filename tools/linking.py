#!/usr/bin/env python3
"""Makes links with every rule for deletes and changes in real databases, and reads them back through BloodQL.

It also makes tables without any foreign keys in all four, to see the same links guessed in each of them.
"""
import os
import re
import sqlite3
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

import files
import lab

# Everything here ends in _test, so that other checks pass over it.
BASE = {"": "linking_test", "_bare": "linking_bare_test"}
SERVERS = {"postgres": (lab.PG, lab.PG_PORT, "postgres"), "mysql": (lab.MY, lab.MY_PORT, "root"), "clickhouse": ("ch26", 56426, "default")}
# The way SQL says it, and what BloodQL calls it in DBML.
RULES = ["cascade", "set null", "set default", "restrict", "no action"]


def run(kind, sql, base):
    server = SERVERS[kind][0]
    if kind == "postgres":
        got = lab.psql(server, "-qtAc", sql, database=base or "postgres")
    elif kind == "mysql":
        got = lab.mysql(server, "-Ne", sql, database=base)
    else:
        got = lab.clickhouse(server, "--multiquery", "--query", sql, database=base or "default")
    if got.returncode != 0:
        raise SystemExit(f"{kind}: {got.stderr.strip()[:400]}")


def rules(kind):
    """One table for each pair of rules this database knows."""
    known = [one for one in RULES if not (kind == "mysql" and one == "set default")]
    return [(gone, moved) for gone in known for moved in known]


def pairs(kind):
    whole = "integer" if kind == "sqlite" else "int"
    sql = [f"create table parents (id {whole} primary key)"]
    for i, (gone, moved) in enumerate(rules(kind)):
        sql.append(f"create table child_{i} (id {whole} primary key, parent_id {whole}, foreign key (parent_id) references parents (id) on delete {gone} on update {moved})")
    return ";\n".join(sql)


def bare(kind):
    """An online shop with no keys that point anywhere, the way many real databases look."""
    end = {"clickhouse": " engine = MergeTree order by id"}.get(kind, "")
    key = "Int32" if kind == "clickhouse" else "int primary key" if kind != "sqlite" else "integer primary key"
    plain, text = ("Int32", "String") if kind == "clickhouse" else ("int", "varchar(80)") if kind != "sqlite" else ("integer", "text")
    return ";\n".join([
        f"create table buyers (id {key}, name {text}){end}",
        f"create table sales (id {key}, buyer_id {plain}, total {plain}){end}",
        f"create table sale_lines (id {key}, sale_id {plain}, product_id {plain}, note_id {plain}){end}",
        f"create table products (id {key}, title {text}, parent_id {plain}){end}"])


# Only these, since some of the databases show everything that is on the server.
ONLY = ", ".join(f"{BASE['_bare']}.{name}" for name in ("buyers", "sales", "sale_lines", "products"))


def links(text):
    """Every link of a DBML, with what it says about deletes and changes."""
    got = {}
    for one, other, said in re.findall(r"^Ref[^:\n]*: (\S+) [>-] (\S+)(?: \[(.*)\])?", text, re.M):
        # The last two parts are the table and its column.
        ends = tuple(".".join(end.replace('"', "").split(".")[-2:]) for end in (one, other))
        got[ends] = dict(part.split(": ") for part in said.split(", ")) if said else {}
    return got


def main():
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        env = dict(os.environ, BLOODQL_HOME=f"{home}/config", XDG_CONFIG_HOME=f"{home}/xdg", HOME=home, PATH=f"{home}/bin:{os.environ['PATH']}")
        os.makedirs(f"{home}/config")
        os.mkdir(f"{home}/bin")
        # A stand-in for the system's keyring, so the real one is never asked.
        with open(f"{home}/bin/secret-tool", "w") as f:
            f.write(f"#!/bin/sh\nprintf %s {lab.PASSWORD}\n")
        os.chmod(f"{home}/bin/secret-tool", 0o755)
        with open(f"{home}/config/connections.toml", "w") as f:
            for part in ("", "_bare"):
                for kind, (_, port, user) in SERVERS.items():
                    f.write(f'[[connection]]\nid = "{kind}{part}"\nname = "{kind}{part}"\nengine = "{kind}"\nlabel = "local"\nchanges = "allow"\nagents = "read"\nhost = "127.0.0.1"\nport = "{port}"\ndatabase = "{BASE[part]}"\nuser = "{user}"\nencryption = "off"\n')
                f.write(f'[[connection]]\nid = "sqlite{part}"\nname = "sqlite{part}"\nengine = "sqlite"\nlabel = "local"\nchanges = "allow"\nagents = "read"\nfile = "{home}/lab{part}.db"\n')

        def prepare(kind):
            for part, sql in (("", None if kind == "clickhouse" else pairs(kind)), ("_bare", bare(kind))):
                if kind == "sqlite":
                    with sqlite3.connect(f"{home}/lab{part}.db") as lite:
                        lite.executescript(sql)
                    continue
                run(kind, f"drop database if exists {BASE[part]}", None)
                run(kind, f"create database {BASE[part]}", None)
                if sql:
                    run(kind, sql, BASE[part])

        kinds = [*SERVERS, "sqlite"]
        agent = None
        try:
            with ThreadPoolExecutor(4) as pool:
                list(pool.map(prepare, kinds))
            agent = files.Agent(env)
            wrong = {}
            for kind in kinds:
                if kind == "clickhouse":
                    continue
                good, text = agent.tool("get_diagram", connection=kind, format="dbml")
                got = {ends: said for ends, said in links(text).items() if ends[0].startswith("child_")}
                want = rules(kind)
                if not good or len(got) != len(want):
                    wrong[kind] = (len(got), len(want), text[:300])
                    continue
                for i, (gone, moved) in enumerate(want):
                    said = got.get((f"child_{i}.parent_id", "parents.id"), {"none": ""})
                    if said.get("delete", "no action") != gone or said.get("update", "no action") != moved:
                        wrong[f"{kind} {gone}, {moved}"] = said
            files.check("MAP-33", "What a delete and a change do is read from PostgreSQL, MySQL and SQLite as it was written", not wrong, wrong)

            wrong = {}
            for kind in kinds:
                on = kind + "_bare"
                only = ONLY if kind in ("mysql", "clickhouse") else ONLY.replace(BASE["_bare"] + ".", "")
                good, text = agent.tool("get_diagram", connection=on, tables=only)
                shown = re.findall(r"\|\|\.\.o\{", text)
                if not good or len(shown) != 4:
                    wrong[kind] = text[-500:]
                # Keeping one and removing one is remembered, and the database itself stays as it was.
                kept, _ = agent.tool("settle_link", connection=on, **{"from": "sales.buyer_id", "to": "buyers.id", "keep": "true"})
                gone, _ = agent.tool("settle_link", connection=on, **{"from": "products.parent_id", "to": "products.id", "keep": "false"})
                _, after = agent.tool("get_diagram", connection=on, tables=only)
                dotted = len(re.findall(r"\|\|\.\.o\{", after))
                _, dbml = agent.tool("get_diagram", connection=on, tables=only, format="dbml")
                full = set(links(dbml))
                if not kept or not gone or dotted != 2 or full != {("sales.buyer_id", "buyers.id")}:
                    wrong[f"{kind} settled"] = (kept, gone, dotted, full)
            files.check("MAP-34", "The same links are guessed in all four databases, and an answer is remembered", not wrong, wrong)

            wrong = {}
            for kind in kinds:
                on = kind + "_bare"
                at = f"{BASE['_bare']}." if kind in ("mysql", "clickhouse") else ""
                way = {"from": f"{at}sale_lines", "to": f"{at}products"}
                link = {"from": f"{at}sale_lines.product_id", "to": f"{at}products.id"}
                before = agent.tool("find_path", connection=on, **way)
                kept = agent.tool("settle_link", connection=on, keep="true", **link)
                after = agent.tool("find_path", connection=on, **way)
                odd = agent.tool("settle_link", connection=on, keep="true", **dict(link, **{"from": f"{at}sale_lines.nothing"}))
                gone = agent.tool("settle_link", connection=on, keep="false", **link)
                last = agent.tool("find_path", connection=on, **way)
                if not (before[0] and "guessed from the names" in before[1] and kept[0] and after[0] and "join" in after[1] and "guessed" not in after[1]
                        and not odd[0] and "nothing" in odd[1] and gone[0] and "product_id" not in last[1]):
                    wrong[kind] = (before, kept, after, odd, gone, last)
            files.check("AGENT-17", "An agent settles a guessed link in all four databases, and a path stops calling it a guess", not wrong, wrong)
        finally:
            if agent:
                agent.run.stdin.close()
                agent.run.wait(20)
            for kind in SERVERS:
                for part in ("", "_bare"):
                    run(kind, f"drop database if exists {BASE[part]}", None)
    return 1 if files.failed else 0


if __name__ == "__main__":
    sys.exit(main())
