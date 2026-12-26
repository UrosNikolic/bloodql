"""Asks the real Cloudflare D1 and the pretend one the same questions, and tells where they differ. Run it before a
release, since the tests are only worth as much as the pretend server is like the real one.

    BLOODQL_D1=account/database python3 tools/d1.py

The token comes from the keyring, saved with
    secret-tool store --label="BloodQL D1 tests" app bloodql-d1-test

It makes tables that begin with bql_check_ in that database and deletes them again. A run writes about 40 rows.
"""
import json
import os
import re
import socket
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request

import real_d1

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
FAKE = "d1-test-token"

BIG = 'select id, name from bql_check_near order by id'
UNION = " union all ".join(["select 1"] * 6)
# Each is a name and the statements that go together.
QUESTIONS = [
    ("make", ["create table bql_check_near (id integer primary key, name text not null, price real, seen blob)", "create table bql_check_log (what text)", "create trigger bql_check_note after insert on bql_check_near begin insert into bql_check_log values (new.name); end"]),
    ("trigger", [("insert into bql_check_near values (cast(?1 as integer), 'a', 0.5, x'00ff')", ["9007199254740993"]), "select changes()"]),
    ("neighbour", [("insert into bql_check_near (id, name) values (cast(?1 as integer), 'b')", ["9007199254740992"])]),
    ("rounded", [BIG]),
    ("marked", ["with q as (select id from bql_check_near order by id) select char(1) || id from q"]),
    ("kinds", ["select 1.0, 1.5, 1e999, null, x'0001ff', 'ž', true, seen from bql_check_near where id > 9007199254740992"]),
    ("same names", ["select 1 as a, 2 as a"]),
    ("nothing", ["select * from bql_check_near where 1 = 0"]),
    ("guard holds", ["update bql_check_near set name = 'c' where name = 'b'", "select case when changes() <> 1 then json_extract('{}', 'bql_conflict_1') end"]),
    ("guard stops", ["update bql_check_near set name = 'd'", "select case when changes() <> 1 then json_extract('{}', 'bql_conflict_1') end"]),
    ("nothing was kept", ["select name from bql_check_near order by id"]),
    ("rows from json", [("insert into bql_check_near (id, name) select value ->> 0, value ->> 1 from json_each(?1) where true on conflict (id) do nothing", ['[[1,"x"],[2,"y"],[9007199254740993,"no"]]']), "select changes()"]),
    ("missing value", ["insert into bql_check_near (id) values (50)"]),
    ("same key", ["insert into bql_check_near (id, name) values (1, 'x')"]),
    ("wrong word", ["selec 1"]),
    ("no table", ["select * from bql_check_nowhere"]),
    ("six in a union", [UNION]),
    ("groups in a union", [f"select * from ({' union all '.join(['select 1'] * 5)}) union all select * from ({' union all '.join(['select 2'] * 5)})"]),
    ("page count", ["select * from pragma_page_count"]),
    ("page size", ["select * from pragma_page_size"]),
    ("version", ["select sqlite_version()"]),
    ("begin", ["begin"]),
    ("attach", ["attach ':memory:' as other"]),
    ("columns of nothing", ["select * from pragma_table_info(null)"]),
    ("links of nothing", ["select * from pragma_foreign_key_list(null)"]),
    ("columns of no name", ["select * from pragma_table_info('')"]),
    ("a table of Cloudflare", ["select * from pragma_table_info('_cf_KV')"]),
    ("links hold", ["select * from pragma_foreign_key_check"]),
    ("links off", ["pragma foreign_keys = off"]),
    ("tidy", ["drop table if exists bql_check_near", "drop table if exists bql_check_log"]),
]


def ask(base, token, statements):
    batch = [{"sql": s, "params": []} if isinstance(s, str) else {"sql": s[0], "params": s[1]} for s in statements]
    request = urllib.request.Request(base, json.dumps({"batch": batch}).encode(), {"Authorization": f"Bearer {token}", "Content-Type": "application/json"})
    try:
        with urllib.request.urlopen(request, timeout=30) as said:
            code, body = said.status, json.loads(said.read())
    except urllib.error.HTTPError as error:
        code, body = error.code, json.loads(error.read())
    if not body.get("success"):
        # Where in the statement it went wrong is not worth pretending.
        return code, re.sub(r" at offset \d+", " at offset N", body["errors"][0]["message"])
    return code, [(one["results"].get("rows"), one["meta"]["changes"]) for one in body["result"]]


def own_tests(address, api=None):
    """What the app has as tests for D1, all of it on the real one. They share one database, so they go one after another."""
    with open(os.path.join(ROOT, "app", "d1_tests.blood")) as f:
        names = re.findall(r'^test "((CF-\d+).*)" \{$', f.read(), re.M)
    bad = 0
    with tempfile.TemporaryDirectory(prefix="bloodql-d1") as folder:
        count = os.path.join(folder, "count")
        env = {**os.environ, "BLOODQL_D1_REAL": address, "BLOODQL_D1_COUNT": count, **({"BLOODQL_D1_API": api} if api else {})}
        for name, scenario in names:
            begun = time.time()
            run = subprocess.run(["blood", "test", f"bloodql.{name}", "--engine", "native", "--timeout=240"], cwd=ROOT, env=env, capture_output=True, text=True)
            told = run.stdout + run.stderr
            good = "passed=1 failed=0" in told
            bad += not good
            print(f"{'pass' if good else 'FAIL'}  {scenario}  {name[len(scenario) + 1:]}, {time.time() - begun:.0f} s", flush=True)
            if not good:
                print("\n".join("      " + line for line in told.splitlines() if not line.startswith("refused ui"))[:3000])
        # What the last one left behind is not in the way of the window.
        os.environ.update({key: env[key] for key in env if key.startswith("BLOODQL_D1_")})
        real_d1.Real(address, os.path.join(folder, "last"))
        if os.path.exists(count):
            with open(count) as f:
                lines = [line.split() for line in f]
            print(f"{len(lines)} journeys, {sum(int(a) for a, _ in lines)} rows written and {sum(int(b) for _, b in lines)} read")
    return bad


def main():
    address = os.environ.get("BLOODQL_D1", "")
    token = subprocess.run(["secret-tool", "lookup", "app", "bloodql-d1-test"], capture_output=True, text=True).stdout.strip()
    if address.count("/") != 1 or not token:
        print("skipped, since BLOODQL_D1 or the token in the keyring is missing")
        return 3
    account, database = address.split("/")
    with tempfile.TemporaryDirectory(prefix="bloodql-d1") as folder, socket.socket() as one:
        one.bind(("127.0.0.1", 0))
        port = one.getsockname()[1]
        one.close()
        server = subprocess.Popen([sys.executable, os.path.join(HERE, "pretend_d1.py"), str(port), os.path.join(folder, "d1.db")], stdout=subprocess.DEVNULL)
        real = f"https://api.cloudflare.com/client/v4/accounts/{account}/d1/database/{database}/raw"
        fake = f"http://127.0.0.1:{port}/client/v4/accounts/acct_1/d1/database/main/raw"
        try:
            for _ in range(50):
                try:
                    socket.create_connection(("127.0.0.1", port), 1).close()
                    break
                except OSError:
                    time.sleep(0.1)
            ask(real, token, QUESTIONS[-1][1])
            bad = 0
            for name, statements in QUESTIONS:
                theirs, ours = ask(real, token, statements), ask(fake, FAKE, statements)
                same = theirs == ours
                bad += not same
                print(f"{'pass' if same else 'FAIL'}  {name}" + ("" if same else f"\n      real     {theirs}\n      pretend  {ours}"))
        finally:
            server.terminate()
    print(f"{len(QUESTIONS) - bad} of {len(QUESTIONS)} are alike")
    bad += own_tests(address)
    import measure

    # The app reads the token from the keyring by itself, so it is never written to a file.
    bus = os.environ.get("DBUS_SESSION_BUS_ADDRESS", "")
    with tempfile.TemporaryDirectory(prefix="bloodql-d1") as folder:
        display = measure.Display(folder)
        try:
            measure.cloud_walk(display, measure.Mouse(display), "CF-13", account, database, "https://api.cloudflare.com", f"DBUS_SESSION_BUS_ADDRESS='{bus}' /usr/bin/secret-tool lookup app bloodql-d1-test")
        finally:
            display.close()
    bad += sum(one["state"] == "FAIL" for one in measure.results)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
