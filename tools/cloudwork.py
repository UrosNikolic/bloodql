"""Schedules, boards and a comparison of two databases on Cloudflare D1, through the program itself and a server that behaves like Cloudflare's."""
import json
import os
import socket
import sqlite3
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LONG = 9007199254740993
STAGING = f"""create table orders (id integer primary key, note text not null, paid integer);
create index by_note on orders (note);
insert into orders values ({LONG}, 'big', 1), (2, 'two', 0)"""
LIVE = "create table orders (id integer primary key, note text not null)"
failed = 0


def check(name, title, good, about=""):
    global failed
    failed += 0 if good else 1
    print(f"{name} {'pass' if good else 'FAIL'} {title}{'' if good else f': {about}'}")


def free():
    with socket.socket() as one:
        one.bind(("127.0.0.1", 0))
        return one.getsockname()[1]


def cloud(home, name, script):
    """A database on a server of its own. Says the server and its port once it answers."""
    path, port = f"{home}/{name}.db", free()
    db = sqlite3.connect(path)
    db.executescript(script)
    db.close()
    server = subprocess.Popen([sys.executable, f"{ROOT}/tools/pretend_d1.py", str(port), path], stdout=subprocess.DEVNULL)
    for _ in range(100):
        try:
            socket.create_connection(("127.0.0.1", port), 0.2).close()
            break
        except OSError:
            time.sleep(0.05)
    return server, port


def settled(home, ports):
    """The folder of the app, with a connection to each, a query, a board and three schedules."""
    config = f"{home}/config"
    for folder in ("queries", "boards"):
        os.makedirs(f"{config}/{folder}")
    os.mkdir(f"{home}/bin")
    # Stand-ins, so that nothing shows on a real screen and no real password is read.
    for name, does in (("notify-send", "exit 0"), ("systemctl", "exit 0"), ("secret-tool", '[ "$1" = lookup ] && printf d1-test-token\nexit 0')):
        with open(f"{home}/bin/{name}", "w") as f:
            f.write(f"#!/bin/sh\n{does}\n")
        os.chmod(f"{home}/bin/{name}", 0o755)
    with open(f"{config}/connections.toml", "w") as f:
        for name, port in ports.items():
            f.write(f'[[connection]]\nid = "{name}"\nname = "{name}"\nengine = "sqlite"\naccount = "acct_1"\ndatabase = "main"\nhost = "127.0.0.1"\nport = "{port}"\nencryption = "off"\nlabel = "local"\nchanges = "ask"\nagents = "ask"\n')
    with open(f"{config}/settings.toml", "w") as f:
        f.write('agents = "yes"\nupdates = "off"\n')
    with open(f"{config}/queries/All.sql", "w") as f:
        f.write("select id, note from orders order by id")
    with open(f"{config}/boards/Shop.board", "w") as f:
        f.write('number "Orders" { sql select count(*) from orders\n}\n')
    with open(f"{config}/schedules.toml", "w") as f:
        for name, what, form in (("rows", 'query = "All"', "csv"), ("same", 'query = "All"', "json"), ("board", 'board = "Shop"', "pdf")):
            f.write(f'[[schedule]]\nid = "{name}"\n{what}\nconnection = "staging"\ncron = "0 9 * * *"\ntell = "always"\nthen = "file"\nform = "{form}"\nchanges = "never"\n')
    return dict(os.environ, BLOODQL_HOME=config, XDG_CONFIG_HOME=f"{home}/xdg", HOME=home, PATH=f"{home}/bin:{os.environ['PATH']}")


def schedules(env):
    def made(name):
        done = subprocess.run([f"{ROOT}/build/bloodql", "run", name], env=env, capture_output=True, text=True, timeout=30)
        path = done.stdout.strip().removeprefix("told ")
        if not os.path.isfile(path):
            return done.stdout + done.stderr
        with open(path, "rb") as f:
            return f.read()

    rows = made("rows")
    check("CF-15", "A query on a schedule saves the rows of D1, long ids exactly", rows == f"id,note\r\n2,two\r\n{LONG},big\r\n".encode(), rows)
    same = made("same")
    check("CF-15", "JSON holds the same", isinstance(same, bytes) and json.loads(same) == [{"id": 2, "note": "two"}, {"id": LONG, "note": "big"}], same)
    board = made("board")
    check("CF-15", "A board of D1 is saved as a PDF", isinstance(board, bytes) and board.startswith(b"%PDF-") and len(board) > 1000, board[:200])


def compared(env):
    agent = subprocess.Popen([f"{ROOT}/build/bloodql", "mcp"], env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)

    def ask(method, **params):
        agent.stdin.write(json.dumps({"jsonrpc": "2.0", "id": 1, "method": method, "params": params}) + "\n")
        agent.stdin.flush()
        return json.loads(agent.stdout.readline())["result"]

    def between(one, other):
        return ask("tools/call", name="compare_schemas", arguments={"connection": one, "with": other})["content"][0]["text"]

    try:
        ask("initialize", protocolVersion="2025-06-18", capabilities={}, clientInfo={"name": "checks", "version": "1"})
        ahead = between("live", "staging")
        check("CF-16", "What the other D1 database has more is named, with its SQL", "paid" in ahead and "by_note" in ahead and "add column" in ahead.lower() and "create index" in ahead.lower(), ahead)
        check("CF-16", "The table is not made again, which would write every row once more", "alter table" in ahead and "made again" not in ahead, ahead)
        back = between("staging", "live")
        check("CF-16", "What would delete something is left to the person", "Without column paid" in back and "Ask the person" in back, back)
        alike = between("staging", "twin")
        check("CF-16", "Two that are alike have no differences", alike == "Nothing differs.", alike)
    finally:
        agent.stdin.close()
        agent.terminate()
        agent.wait()


def main():
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        servers = {name: cloud(home, name, script) for name, script in (("staging", STAGING), ("live", LIVE), ("twin", STAGING))}
        try:
            env = settled(home, {name: port for name, (_, port) in servers.items()})
            schedules(env)
            compared(env)
        finally:
            for server, _ in servers.values():
                server.terminate()
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
