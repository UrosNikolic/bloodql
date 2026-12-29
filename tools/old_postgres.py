#!/usr/bin/env python3
"""PostgreSQL before 14. Every agent tool that reads one is tried on all of them, copies, files and backups go through the
oldest, and a server that is older still is told apart."""
import os
import select
import socket
import subprocess
import sys
import tempfile
import threading

import files
import lab

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OLD = {"pg94": 56504, "pg95": 56505, "pg96": 56506, "pg10": 56510, "pg11": 56511, "pg12": 56512, "pg13": 56513}


def older_still(port):
    """A server that says it is PostgreSQL 9.3, which is all that makes it one here."""
    listener = socket.create_server(("127.0.0.1", 0))

    def carry(near):
        far = socket.create_connection(("127.0.0.1", port))
        try:
            while True:
                for one in select.select([near, far], [], [])[0]:
                    data = one.recv(65536)
                    if not data:
                        return
                    (far if one is near else near).sendall(data if one is near else data.replace(b"server_version\x009.4.", b"server_version\x009.3."))
        except OSError:
            pass
        finally:
            near.close()
            far.close()

    def wait():
        while True:
            threading.Thread(target=carry, args=(listener.accept()[0],), daemon=True).start()

    threading.Thread(target=wait, daemon=True).start()
    return listener.getsockname()[1]


def settle(home, ports):
    env = dict(os.environ, BLOODQL_HOME=f"{home}/config", XDG_CONFIG_HOME=f"{home}/xdg", HOME=home, PATH=f"{home}/bin:{os.environ['PATH']}")
    os.makedirs(f"{home}/config")
    # A stand-in for the system's keyring, so the real one is never asked.
    os.mkdir(f"{home}/bin")
    with open(f"{home}/bin/secret-tool", "w") as f:
        f.write(f"#!/bin/sh\nprintf %s {lab.PASSWORD}\n")
    os.chmod(f"{home}/bin/secret-tool", 0o755)
    with open(f"{home}/config/connections.toml", "w") as f:
        for name, port in ports.items():
            f.write(f'[[connection]]\nid = "{name}"\nname = "{name}"\nengine = "postgres"\nlabel = "local"\nchanges = "allow"\nagents = "read"\nhost = "127.0.0.1"\nport = "{port}"\ndatabase = "shop"\nuser = "postgres"\nencryption = "off"\n')
    return env


def asks(agent, name):
    """Every tool that reads a server, with what its answer has to hold."""
    wrong = {}
    for tool, args, holds in (
            ("test_connection", {}, ""), ("list_tables", {}, "orders"), ("search_schema", {"text": "customer"}, "customer_id"),
            ("describe_table", {"table": "orders"}, "customer_id"), ("get_diagram", {}, "orders"),
            ("find_path", {"from": "orders", "to": "customers"}, "customer_id"), ("find_value", {"text": "paid", "tables": "orders"}, "orders"),
            ("run_query", {"sql": "select count(*) as n from orders"}, "10000"),
            ("explain_query", {"sql": "select * from orders where customer_id = 7", "measure": True}, "orders"),
            ("compare_schemas", {"with": "pg13" if name != "pg13" else "pg94"}, ""),
            ("costly_queries", {}, ""), ("get_activity", {}, ""), ("get_sizes", {}, "orders"), ("get_users", {}, "reader"),
            ("get_server_settings", {"find": "work_mem"}, "work_mem")):
        good, said = agent.tool(tool, connection=name, **args)
        if not good or holds not in said:
            wrong[tool] = said[:200]
    # A tile that fails says so in its place, so the drawing itself still arrives.
    for about in ("health", "slow"):
        good, code = agent.tool("starter_board", connection=name, about=about)
        drawn, said = agent.tool("render_board", connection=name, code=code) if good else (False, code)
        if not drawn or "No mistakes." not in said:
            wrong[f"{about} board"] = said[:300]
    return wrong


def main():
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        env = settle(home, dict(OLD, before=older_still(OLD["pg94"])))
        agent = files.Agent(env)
        wrong = {f"{name} {tool}": why for name in OLD for tool, why in asks(agent, name).items()}
        files.check("PG-11", "Agents read everything on PostgreSQL 9.4 to 13", not wrong, wrong)
        listed, why = agent.tool("list_tables", connection="before")
        asked, got = agent.tool("run_query", connection="before", sql="select count(*) as n from orders")
        files.check("PG-12", "A server before 9.4 says so, and still answers queries", not listed and "This server is PostgreSQL 9.3. BloodQL shows what is inside from 9.4 on." in why and asked and "10000" in got, (why, got))
        agent.run.stdin.close()
        agent.run.wait(20)
    if "--quick" in sys.argv:
        return 1 if files.failed else 0
    wrong = {}
    for tool in ("backing", "several", "files", "linking", "arriving"):
        ran = subprocess.run([sys.executable, f"{ROOT}/tools/{tool}.py", *(["postgres"] if tool == "arriving" else [])], env=dict(os.environ, BLOODQL_LAB_PG="pg94"), capture_output=True, text=True)
        lines = [one for one in ran.stdout.split("\n") if " pass " in one or " FAIL " in one]
        if ran.returncode or not lines or any(" FAIL " in one for one in lines):
            wrong[tool] = (ran.stdout + ran.stderr)[-500:]
    files.check("PG-13", "Backups, copies, imports, exports and links work on PostgreSQL 9.4", not wrong, wrong)
    return 1 if files.failed else 0


if __name__ == "__main__":
    sys.exit(main())
