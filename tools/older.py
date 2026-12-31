"""Opens the folder of every version that people have with the one that is here, and goes back again. Nothing may be lost.

    python3 tools/older.py            every version that has a tag and came out
    python3 tools/older.py 0.9.4      only this one
"""
import concurrent.futures
import json
import os
import re
import shutil
import sqlite3
import subprocess
import sys
import tarfile
import tempfile
import time
import tomllib
import urllib.error
import urllib.request

import measure
import updates

ROOT = measure.ROOT
KEPT = os.path.join(ROOT, "build", "older")
NEW = os.path.join(ROOT, "build", "pack", "BloodQL")

CONNECTIONS = """
[[connection]]
id = "shop"
name = "Shop"
engine = "sqlite"
label = "local"
changes = "allow"
agents = "read"
file = "{shop}"

[[connection]]
id = "far"
name = "Clinic, \\"live\\""
engine = "postgres"
label = "production"
changes = "name"
host = "db.example.com"
port = "5433"
database = "clinic"
user = "ana"
encryption = "required"
ssh = "ana@jump.example.com"
"""
SCHEDULE = '[[schedule]]\nid = "a1"\nconnection = "shop"\nquery = "Reports/People"\nminute = "0"\nhour = "9"\nday = "*"\nmonth = "*"\nweekday = "1-5"\n'
WANTED = {"theme": '"catppuccin-mocha"', "follow": "false", "rows": "500", "motion": "false", "vim": "true", "log_days": "30", "sql_wide": "90"}

# Versions with a tag that nobody ever got.
NEVER_OUT = {"1.4.0"}


def package(version):
    """The files of a version never change, so each is fetched once."""
    folder = os.path.join(KEPT, version)
    if not os.path.exists(f"{folder}/BloodQL/bloodql"):
        os.makedirs(folder, exist_ok=True)
        ask = urllib.request.Request(f"https://bloodql.com/releases/{version}/BloodQL-linux-x86_64.tar.gz", headers={"User-Agent": "curl/8"})
        with urllib.request.urlopen(ask, timeout=60) as answer, tarfile.open(fileobj=answer, mode="r|gz") as t:
            t.extractall(folder, filter="data")
    assert updates.version_of(f"{folder}/BloodQL") == version
    return f"{folder}/BloodQL"


def waits(version):
    """Whether nobody can get this version yet."""
    if os.path.exists(f"{KEPT}/{version}/BloodQL/bloodql"):
        return False
    try:
        package(version)
    except urllib.error.HTTPError as error:
        if error.code == 404:
            return True
        raise
    return False


class Folder:
    def __init__(self, base):
        self.home = f"{base}/run/home"
        os.makedirs(self.home)
        self.shop = f"{base}/shop.db"
        with sqlite3.connect(self.shop) as db:
            db.executescript("create table people (id integer primary key, name text, joined text);" + "".join(f"insert into people (name, joined) values ('P{i}', '2026-0{i % 9 + 1}-03');" for i in range(60)))
        self.display = measure.Display(f"{base}/run")
        self.display.env.update(HOME=self.home, BLOODQL_UPDATES="http://127.0.0.1:9")

    def write(self, name, text):
        with open(f"{self.home}/{name}", "w") as f:
            f.write(text)

    def open(self, app, seconds=1.6):
        """Opens the window, closes it like a person does, and says whether that went well."""
        run = subprocess.Popen([f"{app}/bloodql"], env=self.display.env, cwd="/", stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(seconds)
        subprocess.run(["wtype", "-s", "150", "-M", "ctrl", "-k", "q"], env=self.display.env)
        try:
            return run.wait(6) == 0
        except subprocess.TimeoutExpired:
            run.kill()
            run.wait()
            return False

    def ask(self, app, *calls):
        """What an agent hears from this version, one answer for each call."""
        lines = [{"jsonrpc": "2.0", "id": 0, "method": "initialize", "params": {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": "older", "version": "1"}}}]
        lines += [{"jsonrpc": "2.0", "id": i + 1, "method": "tools/call", "params": {"name": n, "arguments": a}} for i, (n, a) in enumerate(calls)]
        said = subprocess.run([f"{app}/bloodql", "mcp"], input="".join(json.dumps(x) + "\n" for x in lines), env=self.display.env, capture_output=True, text=True, timeout=30).stdout
        answers = {a["id"]: a for a in map(json.loads, said.splitlines()) if "id" in a}
        return [answers.get(i + 1, {}).get("result", {}).get("content", [{}])[0].get("text", "nothing") for i in range(len(calls))]

    def kept(self):
        """Everything a person has made, as the files have it."""
        out = {}
        for name in ("settings", "connections", "schedules"):
            with open(f"{self.home}/{name}.toml", "rb") as f:
                out[name] = tomllib.load(f)
        # Written in two ways over time, which every version since the second one reads alike.
        out["settings"]["motion"] = {False: "off", True: "system"}.get(out["settings"]["motion"], out["settings"]["motion"])
        for name in ("queries", "boards"):
            for where, _, files in os.walk(f"{self.home}/{name}"):
                for one in files:
                    with open(f"{where}/{one}") as f:
                        out[os.path.relpath(f"{where}/{one}", self.home)] = f.read()
        return out


def lost(before, after, at=""):
    """What was in `before` and is gone or different in `after`. More than before is fine."""
    if isinstance(before, dict):
        return [x for k, v in before.items() if k not in ("version", "query") for x in (lost(v, after[k], f"{at}/{k}") if isinstance(after, dict) and k in after else [f"{at}/{k} is gone"])]
    if isinstance(before, list) and isinstance(after, list) and len(before) == len(after):
        return [x for i, v in enumerate(before) for x in lost(v, after[i], f"{at}/{i}")]
    return [] if before == after else [f"{at} was {str(before)[:60]!r} and is {str(after)[:60]!r}"]


READ = [("list_connections", {}), ("list_queries", {}), ("read_query", {"name": "Reports/People"}), ("read_board", {"name": "Health"}), ("run_query", {"connection": "Shop", "sql": "select count(*) as n from people"})]


def there_and_back(version):
    said = []
    check = lambda title, good, about="": said.append(("APP-08", f"{version}: {title}", good, about))
    old = package(version)
    with tempfile.TemporaryDirectory(prefix="bloodql-") as base:
        f = Folder(base)
        try:
            f.write("connections.toml", CONNECTIONS.format(shop=f.shop))
            f.write("schedules.toml", SCHEDULE)
            check("It opens", f.open(old))
            with open(f"{f.home}/settings.toml") as s:
                text = s.read()
            for name, value in WANTED.items():
                text, n = re.subn(rf"^{name} = .*$", f"{name} = {value}", text, flags=re.M)
                assert n == 1, f"{version} has no {name}"
            f.write("settings.toml", text)
            code = f.ask(old, ("starter_board", {"connection": "Shop", "about": "health"}))[0]
            code = code[code.find("board"):] if "board" in code else code
            os.makedirs(f"{f.home}/queries/Reports", exist_ok=True)
            f.write("queries/Reports/People.sql", "select * from people\nwhere name like :name -- ✓")
            saved = f.ask(old, ("save_board", {"name": "Health", "code": code, "connection": "Shop"}))
            check("It saves a board", all("aved" in x for x in saved), saved)
            f.open(old)
            mine, heard = f.kept(), f.ask(old, *READ)
            check("It has everything to begin with", mine["settings"]["rows"] == 500 and len(mine["connections"]["connection"]) == 2 and any(k.startswith("queries/") for k in mine) and any(k.startswith("boards/") for k in mine) and "60" in heard[4], (list(mine), heard[4]))

            check("The new one opens", f.open(NEW))
            gone = lost(mine, f.kept())
            check("The new one keeps every setting, connection, query, board and schedule", not gone, gone[:4])
            now = f.ask(NEW, *READ)
            check("The new one reads all of them", now[2] == heard[2] and now[3] == heard[3] and "60" in now[4] and "Reports/People" in now[1] and "Clinic" in now[0], now)
            f.ask(NEW, ("save_query", {"name": "Made later", "sql": "select 1"}))
            later = f.kept()

            check("It opens again after going back", f.open(old))
            gone = lost(mine, f.kept())
            check("Going back keeps everything too", not gone, gone[:4])
            back = f.ask(old, *READ)
            check("It reads what it had and what was made since", back[2:4] == heard[2:4] and "60" in back[4] and "Made later" in back[1], back)
            f.open(NEW)
            gone = lost(later, f.kept())
            check("And the way to the new one stays open", not gone, gone[:4])
        except Exception as error:
            check("It ran to its end", False, repr(error))
        finally:
            f.display.close()
    return said


def main():
    updates.package()
    tags = subprocess.run(["git", "tag", "--list", "v*"], cwd=ROOT, capture_output=True, text=True).stdout.split()
    list_of = sys.argv[1:] or sorted((t[1:] for t in tags if "-" not in t and t[1:] not in NEVER_OUT), key=lambda v: [int(x) for x in v.split(".")])
    if not list_of:
        updates.check("APP-08", "There are older versions to try", False)
    # The newest tag comes before its files do. Every other version has to be there.
    if not sys.argv[1:] and list_of and waits(list_of[-1]):
        print(f"{list_of.pop()} is not published yet")
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        for said in pool.map(there_and_back, list_of):
            for one in said:
                updates.check(*one)
    return 1 if updates.failed else 0


if __name__ == "__main__":
    sys.exit(main())
