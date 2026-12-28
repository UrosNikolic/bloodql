"""Uses the app like somebody in a hurry, at random. It must never end by itself.

    python3 tools/monkey.py [--on pg19,my84,ch26,ms22] [SECONDS] [SEED…]

Without anything it does eight seeds on files and two on every kind of server.
Every seed does the same things again. With an even seed two agents work beside the person and call every tool there is. The app runs without a network, without a home folder and without the desktop, so nothing
it is made to click can reach anything of the person who runs this. With --on it works in a database of a lab server instead of
files. Then one tunnel leads to that server, and the user it signs in as may only touch that database."""

import concurrent.futures
import json
import os
import random
import select
import socket
import sqlite3
import subprocess
import sys
import tempfile
import threading
import time

import lab
import measure

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TEXTS = ["select 1", "select * from people where name like 'A%'\norder by na", "select p.name, count(*) from people p\njoin orders o on o.person_id = p.id\ngroup by 1",
         "-- žuta kafa ☕\nselect 'ünïcode' as \"naïve\"", "sel", "from ", " where id > :least", "\n\n", "update people set name = 'x' where id = 1", "(", "'", "42", "Å", "drop"]
KEYS = ["Return", "Escape", "Tab", "Down", "Up", "Left", "Right", "Home", "End", "BackSpace", "Delete", "Page_Down", "Page_Up", "F2", "F5", "slash", "space"]
HELD = ["1", "2", "3", "4", "5", "6", "t", "w", "Tab", "Return", "b", "z", "a", "f", "k", "s", "d", "c", "v", "x", "comma", "slash", "e", "p", "i", "j", "l", "g", "Down", "Up", "Left", "Right", "End", "Home", "plus", "minus", "0"]


def database(path):
    with sqlite3.connect(path) as db:
        db.execute("create table people (id integer primary key, name text, about text, born date)")
        db.execute("create table orders (id integer primary key, person_id integer references people, total real, raw blob)")
        db.execute("create view rich as select * from orders where total > 100")
        db.execute('create table "odd "" žuto" (a, b)')
        db.executemany("insert into people (name, about, born) values (?, ?, ?)", [(f"Person {i}", None if i % 7 == 0 else "ž☕\n" * (i % 5), "2020-01-01") for i in range(1500)])
        db.executemany("insert into orders (person_id, total, raw) values (?, ?, ?)", [(1 + i % 1500, i * 1.5, bytes([i % 256] * (i % 9))) for i in range(4000)])


def ground(server, name):
    """An empty database with some tables, and a user who may do anything in it and nothing elsewhere."""
    away(server, name)
    if lab.is_mysql(server):
        lab.mysql(server, "-e", f"create database {name}; create user {name}@'%' identified by '{lab.PASSWORD}'; grant all on {name}.* to {name}@'%'", database=None)
        lab.mysql(server, "-e", """set session cte_max_recursion_depth = 5000;
            create table people (id int primary key auto_increment, name varchar(80), about text, born date);
            create table orders (id int primary key auto_increment, person_id int, total decimal(10, 2), raw blob, extra json, foreign key (person_id) references people (id));
            insert into people (name, about, born) with recursive n as (select 1 i union all select i + 1 from n where i < 1500) select concat('Person ', i), if(i % 7, repeat('ž☕\n', i % 5), null), '2020-01-01' from n;
            insert into orders (person_id, total, raw, extra) with recursive n as (select 1 i union all select i + 1 from n where i < 4000) select 1 + i % 1500, i * 1.5, repeat(char(i % 256), i % 9), json_object('a', i) from n;
            create view rich as select * from orders where total > 100""", database=name)
    elif lab.is_clickhouse(server):
        for text in (f"create database {name}", f"create user {name} identified by '{lab.PASSWORD}'", f"grant all on {name}.* to {name}",
                     f"create table {name}.people (id UInt32, name String, about Nullable(String), born Date) engine = MergeTree order by id",
                     f"create table {name}.orders (id UInt32, person_id UInt32, total Decimal(10, 2), tags Array(String), extra Map(String, UInt32)) engine = MergeTree order by id",
                     f"insert into {name}.people select number, concat('Person ', toString(number)), if(number % 7 = 0, null, repeat('ž☕\\n', number % 5)), '2020-01-01' from numbers(1500)",
                     f"insert into {name}.orders select number, 1 + number % 1500, number * 1.5, ['a', 'ž'], map('a', number) from numbers(4000)",
                     f"create view {name}.rich as select * from {name}.orders where total > 100"):
            lab.clickhouse(server, "--query", text, database="default")
    elif lab.is_sqlserver(server):
        # It owns this database and knows no other. A backup would leave a file that nobody takes away.
        for text, place in ((f"create login {name} with password = '{lab.STRONG}', check_policy = off; create database {name}; alter database {name} set recovery simple", "master"),
                            (f"create user {name} for login {name}; alter role db_owner add member {name}; deny backup database, backup log to {name}", name),
                            ("create schema shop", name),
                            ("""create table people (id int identity primary key, name nvarchar(100), about nvarchar(max), born date, mood varchar(4) check (mood in ('good', 'bad')), [odd " ]]žuto] xml);
                                create table orders (id int identity primary key, person_id int references people, total decimal(12, 2), raw varbinary(max), extra nvarchar(max), at datetimeoffset default sysdatetimeoffset(), twice as total * 2, version rowversion);
                                create table shop.stock (a int, b int, primary key (a, b));
                                with n as (select top 4000 row_number() over (order by (select 1)) i from sys.all_columns a cross join sys.all_columns b)
                                insert into people (name, about, born, mood) select concat('Person ', i), case when i % 7 > 0 then replicate(N'ž☕' + nchar(10), i % 5) end, '2020-01-01', 'good' from n where i <= 1500;
                                with n as (select top 4000 row_number() over (order by (select 1)) i from sys.all_columns a cross join sys.all_columns b)
                                insert into orders (person_id, total, raw, extra) select 1 + i % 1500, i * 1.5, convert(varbinary(max), replicate('x', i % 9)), concat('{"a":', i, '}') from n""", name),
                            ("create view rich as select * from orders where total > 100", name)):
            lab.sqlserver(server, "-Q", text, database=place)
    else:
        lab.psql(server, "-qc", f"create role {name} login password '{lab.PASSWORD}'", database="postgres")
        lab.psql(server, "-qc", f"create database {name} owner {name}", database="postgres")
        lab.psql(server, "-qc", f"""set role {name};
            create schema shop; create type mood as enum ('good', 'bad');
            create table people (id serial primary key, name text, about text, born date, mood mood, "odd "" žuto" text[]);
            create table orders (id serial primary key, person_id int references people, total numeric, raw bytea, extra jsonb, at timestamptz default now());
            create table shop.stock (a int, b int, primary key (a, b));
            insert into people (name, about, born, mood) select 'Person ' || i, case when i % 7 > 0 then repeat(E'ž☕\n', i % 5) end, '2020-01-01', 'good' from generate_series(1, 1500) i;
            insert into orders (person_id, total, raw, extra) select 1 + i % 1500, i * 1.5, decode(repeat('ff', i % 9), 'hex'), jsonb_build_object('a', i) from generate_series(1, 4000) i;
            create view rich as select * from orders where total > 100""", database=name)


def away(server, name):
    if lab.is_mysql(server):
        lab.mysql(server, "-e", f"drop database if exists {name}; drop user if exists {name}@'%'", database=None)
    elif lab.is_clickhouse(server):
        for text in (f"drop database if exists {name}", f"drop user if exists {name}"):
            lab.clickhouse(server, "--query", text, database="default")
    elif lab.is_sqlserver(server):
        lab.sqlserver(server, "-Q", f"if db_id('{name}') is not null begin alter database {name} set single_user with rollback immediate; drop database {name} end; if suser_id('{name}') is not null drop login {name}", database="master")
    else:
        lab.psql(server, "-qc", f"drop database if exists {name} with (force)", database="postgres")
        lab.psql(server, "-qc", f"drop role if exists {name}", database="postgres")


def joined(door, reach):
    """Passes everything on between who comes in at the door and what `reach` opens."""

    def pour(a, b):
        try:
            while data := a.recv(65536):
                b.sendall(data)
        except OSError:
            pass
        for end in (a, b):
            try:
                end.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass

    def serve():
        while True:
            try:
                here, _ = door.accept()
            except OSError:
                return
            try:
                there = reach()
            except OSError:
                here.close()
                continue
            for pair in ((here, there), (there, here)):
                threading.Thread(target=pour, args=pair, daemon=True).start()

    threading.Thread(target=serve, daemon=True).start()


def by_path(path):
    line = socket.socket(socket.AF_UNIX)
    line.connect(path)
    return line


def inside(path, *command):
    """Runs where there is no network, with one port that leads through the file at `path`."""
    joined(socket.create_server(("127.0.0.1", 5000)), lambda: by_path(path))
    code = subprocess.run(command).returncode
    sys.exit(code if code >= 0 else 128 - code)


BOARD = 'board "Desk" refresh 5s\n\nnumber "People" { sql select count(*) from people }\n\ntable "Orders" { width 12 sql select * from orders limit 40 }\n'
# What an agent could say for a parameter of this name. Anything else gets something silly.
SAYS = {"connection": ["one"] * 8 + ["two"] * 4 + ["nowhere"], "table": ["people", "orders", "rich", 'odd " žuto', "gone"], "tables": ["people, orders", "gone"], "from": ["people", "orders"],
        "name": ["Desk", "Late", "Reports/ž", "people", ""], "names": ["people, orders"], "to": ["orders", "Moved", "two"], "rows": ["5", "0", "-1", "99999999999"], "reason": ["You asked for it."] * 9 + [""],
        "sql": TEXTS + ["select * from orders", "select count(*) as n from people", "delete from orders where id = 5"], "begins_with": ["select 1", "none"], "kind": ["query", "board", "theme"],
        "code": [BOARD, "board", BOARD[:40]], "search": ["person", "ž"], "value": ["Person 5", "light", "dark", "13", "true"], "setting": ["theme", "text_size", "motion", "vim"], "columns": ["id, name", "total"],
        "column": ["name", "person_id"], "read_columns": ["name", "about"], "read_with": ["upper({value})", "f({value}, {key})", "none"], "filter": ["id > 5", "("], "every": ["hour", "1 minute"], "format": ["csv", "json", "svg", "sql", "png", "pdf", "html", "mermaid"], "about": ["health", "slow", "sales"], "keep": ["true", "false"], "group": ["Shop"], "note": ["ž"], "tile": ["People"], "changes": [[{"sql": "update people set name = 'y' where id = 3", "rows": 1}], [{"sql": "drop table orders", "rows": 0}], []]}


def agent(dice, start, over, heard):
    """An agent beside the person, which calls every tool there is with something. One that hears nothing for a while goes away, and another comes."""
    while not over.is_set():
        talk = start()

        def ask(number, method, params):
            talk.stdin.write((json.dumps({"jsonrpc": "2.0", "id": number, "method": method, "params": params}) + "\n").encode())
            talk.stdin.flush()
            line, end = b"", time.time() + dice.choice([2, 8])
            while not line.endswith(b"\n"):
                if over.is_set() or time.time() > end:
                    return None
                if select.select([talk.stdout], [], [], 0.2)[0]:
                    more = os.read(talk.stdout.fileno(), 65536)
                    if not more:
                        return None
                    line += more
            return json.loads(line).get("result")

        try:
            ask(1, "initialize", {"protocolVersion": "2025-06-18", "clientInfo": {"name": "claude-code"}, "capabilities": {}})
            tools = (ask(2, "tools/list", {}) or {}).get("tools", [])
            number = 2
            while tools and not over.is_set():
                number += 1
                tool = dice.choice(tools)
                shape = tool["inputSchema"]
                given = {}
                for name in shape.get("properties", {}):
                    if name in shape.get("required", []) or dice.random() < 0.3:
                        given[name] = dice.choice(SAYS.get(name) or TEXTS) if dice.random() < 0.96 else dice.choice(["", "ž☕" * 300, "%s{value}'\"", "\u0000"])
                heard.append((tool["name"], given))
                if ask(number, "tools/call", {"name": tool["name"], "arguments": given}) is None:
                    break
                time.sleep(dice.choice([0, 0.1, 0.5]))
        except (OSError, ValueError):
            pass
        talk.kill()
        talk.wait()
        time.sleep(0.2)


def one(seed, seconds, server=None):
    dice = random.Random(seed)
    did, heard, over = [], [], threading.Event()
    with tempfile.TemporaryDirectory(prefix="bloodql-monkey") as folder:
        display = measure.Display(folder)
        mouse = measure.Mouse(display)
        home = display.env["BLOODQL_HOME"]
        os.makedirs(home, exist_ok=True)
        os.makedirs(f"{folder}/person")
        where = {name: f'engine = "sqlite"\nfile = "{folder}/{name}.db"' for name in ("one", "two")}
        program = [os.path.join(ROOT, "build", "bloodql")]
        ours = f"monkey_{server}_{seed}_test"
        if server:
            engine = "mysql" if lab.is_mysql(server) else "clickhouse" if lab.is_clickhouse(server) else "sqlserver" if lab.is_sqlserver(server) else "postgres"
            ground(server, ours)
            door = socket.socket(socket.AF_UNIX)
            door.bind(f"{folder}/door")
            door.listen(64)
            port = lab.SERVERS[server][0]
            joined(door, lambda: socket.create_connection(("127.0.0.1", port), 5))
            os.makedirs(f"{folder}/tools")
            with open(f"{folder}/tools/secret-tool", "w") as f:
                f.write(f'#!/bin/sh\n[ "$1" = lookup ] && printf %s "{lab.STRONG if lab.is_sqlserver(server) else lab.PASSWORD}"\nexit 0\n')
            os.chmod(f"{folder}/tools/secret-tool", 0o755)
            display.env["PATH"] = f"{folder}/tools:{display.env['PATH']}"
            where = dict.fromkeys(where, f'engine = "{engine}"\nhost = "127.0.0.1"\nport = "5000"\ndatabase = "{ours}"\nuser = "{ours}"\nencryption = "{"required" if lab.is_sqlserver(server) else "off"}"')
            program = [sys.executable, os.path.abspath(__file__), "--inside", f"{folder}/door", *program]
        else:
            for name in where:
                database(f"{folder}/{name}.db")
        with open(f"{home}/connections.toml", "w") as f:
            for name, label in (("one", "local"), ("two", "staging")):
                f.write(f'[[connection]]\nid = "{name}"\nname = "{name}"\nlabel = "{label}"\nchanges = "{"allow" if name == "one" else "ask"}"\nagents = "{"ask" if name == "one" else "read"}"\n{where[name]}\n\n')
        with open(f"{home}/settings.toml", "w") as f:
            f.write('updates = "off"\n' + ('agents = "yes"\n' if seed % 4 else 'agents = "ask"\n') + ("vim = true\n" if seed % 3 == 0 else "") + ('theme = "light"\n' if seed % 2 else ""))
        closed = ["bwrap", "--ro-bind", "/", "/", "--dev-bind", "/dev", "/dev", "--proc", "/proc", "--tmpfs", "/home", "--tmpfs", "/root", "--tmpfs", "/run", "--tmpfs", "/tmp", "--bind", folder, folder, "--ro-bind", ROOT, ROOT,
                  "--unshare-net", "--unshare-pid", "--die-with-parent", "--setenv", "HOME", f"{folder}/person", "--unsetenv", "SSH_AUTH_SOCK"]
        words = open(f"{folder}/words", "w")

        def start():
            app = subprocess.Popen([*closed, *program], env=display.env, stderr=words, stdout=words)
            time.sleep(1.2)
            return app

        def tap(*keys):
            subprocess.run(["wtype", "-s", "20", *keys], env=display.env, capture_output=True)

        size = list(display.size)
        app = start()
        talks = lambda: subprocess.Popen([*closed, os.path.join(ROOT, "build", "bloodql"), "mcp"], env=display.env, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=words)
        # Every other seed has two agents at work beside the person.
        agents = [threading.Thread(target=agent, args=(random.Random(f"{seed} {n}"), talks, over, heard)) for n in range(2 if seed % 2 == 0 else 0)]
        for each in agents:
            each.start()
        mouse.click(size[0] // 2, 490)
        time.sleep(0.5)
        until = time.time() + seconds
        starts = 0
        try:
            while time.time() < until:
                what = dice.choices(["click", "right", "drag", "wheel", "key", "ctrl", "shift", "text", "size", "window", "pause"], [30, 6, 7, 6, 14, 22, 6, 10, 1, 1, 3])[0]
                x, y = dice.randrange(2, size[0]), dice.choice([dice.randrange(size[1]), dice.randrange(60), dice.randrange(size[1])])
                key = ""
                if what == "click":
                    mouse.click(x, y)
                    if dice.random() < 0.15:
                        mouse.click(x, y)
                elif what == "right":
                    mouse.click(x, y, 0x111)
                elif what == "drag":
                    mouse.move(x, y)
                    mouse.button(1)
                    to = (dice.randrange(size[0]), dice.randrange(size[1]))
                    for i in range(1, 9):
                        mouse.move(x + (to[0] - x) * i // 8, y + (to[1] - y) * i // 8)
                        time.sleep(0.01)
                    mouse.button(0)
                    key = to
                elif what == "wheel":
                    mouse.move(x, y)
                    key = dice.choice([-900, -120, 120, 900])
                    mouse.wheel(key)
                elif what == "key":
                    key = dice.choice(KEYS)
                    tap("-k", key)
                elif what in ("ctrl", "shift"):
                    key = dice.choice(HELD)
                    more = ["-M", "shift"] if what == "shift" else []
                    tap("-M", "ctrl", *more, "-k", key, *(["-m", "shift"] if more else []), "-m", "ctrl")
                elif what == "text":
                    key = dice.choice(TEXTS)
                    tap("--", key)
                elif what == "size":
                    size = list(dice.choice([(1440, 900), (900, 520), (2000, 700), (1100, 1300)]))
                    display.resize(*size)
                elif what == "window":
                    tap("-M", "ctrl", "-M", "shift", "-k", "n", "-m", "shift", "-m", "ctrl")
                did.append((what, x, y, key))
                time.sleep(dice.choice([0.01, 0.03, 0.03, 0.12]))
                if app.poll() is not None:
                    if app.returncode != 0:
                        break
                    # It may have been told to close. Then it comes back with what it wrote down.
                    starts += 1
                    app = start()
            code = app.poll()
            if os.environ.get("BLOODQL_PICTURES"):
                subprocess.run(["grim", os.path.join(os.environ["BLOODQL_PICTURES"], f"monkey-{server or 'files'}-{seed}.png")], env=display.env)
        finally:
            over.set()
            for each in agents:
                each.join()
            if app.poll() is None:
                app.terminate()
            app.wait()
            display.close()
            if server:
                door.close()
                away(server, ours)
        words.close()
        with open(f"{folder}/words") as f:
            said = f.read()
        return seed, code, starts, did, heard, said


def main():
    given = sys.argv[1:]
    if given[:1] == ["--inside"]:
        inside(*given[1:])
    servers = [None]
    if given[:1] == ["--on"]:
        servers, given = given[1].split(","), given[2:]
    seconds = int(given[0]) if given else 45
    seeds = [int(x) for x in given[1:]] or list(range(1, 9))
    turns = [(v, s) for s in seeds for v in servers]
    if len(sys.argv) == 1:
        # Seed 12 once left a table with a cell open, which only a server shows.
        turns += [(v, s) for s in (12, 13) for v in ("pg19", "my84", "ch26", "ms22")]
    bad = 0
    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        for (server, _), (seed, code, starts, did, heard, said) in zip(turns, pool.map(lambda turn: one(turn[1], seconds, turn[0]), turns)):
            fine = code in (None, 0) and "trap" not in said
            bad += not fine
            print(f"MONKEY-0{3 if heard else 2 if server else 1} {'pass' if fine else 'FAIL'} The app goes on after everything seed {seed} does{f' on {server}' if server else ''}: {len(did)} things done, {len(heard)} by agents, started again {starts} times")
            if not fine:
                print(f"  it ended with {code}\n  " + "\n  ".join(said.strip().split("\n")[:3]))
                for one_thing in did[-14:]:
                    print("   ", *one_thing)
                for name, given in heard[-6:]:
                    print("    agent", name, json.dumps(given, ensure_ascii=False)[:300])
    sys.exit(bad > 0)


if __name__ == "__main__":
    main()
