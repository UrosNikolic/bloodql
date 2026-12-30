"""BloodQL and another program with the same DuckDB file. Whoever is done lets go, and whoever waits is told for whom."""
import os
import subprocess
import sys
import tempfile
import time

import duck
import files

# Holds the file the way a notebook does, until its input ends.
HOLDER = """
import ctypes, sys
d = ctypes.CDLL(sys.argv[1]); base, con, config = ctypes.c_void_p(), ctypes.c_void_p(), ctypes.c_void_p()
d.duckdb_create_config(ctypes.byref(config))
d.duckdb_set_config(config, b"access_mode", sys.argv[3].encode())
if d.duckdb_open_ext(sys.argv[2].encode(), ctypes.byref(base), config, None): sys.exit("taken")
d.duckdb_connect(base, ctypes.byref(con)); print("open", flush=True); sys.stdin.read()
"""


def hold(path, mode):
    return subprocess.Popen([sys.executable, "-c", HOLDER, duck.LIBRARY, path, mode], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)


def let_go(one):
    one.stdin.close()
    one.wait(10)


def main():
    duck.fetch()
    check = files.check
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        path = f"{home}/shop.duckdb"
        duck.ask(path, "create table t as select range as id from range(100000)")
        os.makedirs(f"{home}/config")
        with open(f"{home}/config/connections.toml", "w") as f:
            f.write(f'[[connection]]\nid = "shop"\nname = "shop"\nengine = "duckdb"\nlabel = "local"\nchanges = "allow"\nagents = "read"\nfile = "{path}"\n')
        env = dict(os.environ, BLOODQL_HOME=f"{home}/config", XDG_CONFIG_HOME=f"{home}/xdg", HOME=home)
        agent, second = files.Agent(env), files.Agent(env)
        ask = lambda who: who.tool("run_query", connection="shop", sql="select count(*) as n from t")
        try:
            good, said = ask(agent)
            check("DUCK-30", "An agent reads the file", good and "100000" in said.replace(",", ""), said)

            writer, began = None, time.monotonic()
            while time.monotonic() - began < 10:
                writer = hold(path, "READ_WRITE")
                if writer.stdout.readline().strip() == "open":
                    break
                writer.wait()
            waited = time.monotonic() - began
            check("DUCK-30", "Another program may write a moment after the agent is done", writer.poll() is None and waited < 4, waited)

            began = time.monotonic()
            good, said = ask(agent)
            took = time.monotonic() - began
            check("DUCK-30", "While that one has it open, the agent is told which program it is", not good and f"process {writer.pid}" in said and "python" in said and took < 15, (took, said))
            let_go(writer)
            good, said = ask(agent)
            check("DUCK-30", "It works again as soon as the other one is done", good, said)

            reader = hold(path, "READ_ONLY")
            opened = reader.stdout.readline().strip() == "open" or reader.wait() is None
            both = [ask(agent), ask(second)]
            check("DUCK-30", "Several programs read at the same time", opened and all(good for good, _ in both), both)
            let_go(reader)

            with open(path, "rb") as f:
                before = f.read()
            good, said = agent.tool("run_query", connection="shop", sql="delete from t")
            time.sleep(1)
            with open(path, "rb") as f:
                same = f.read() == before
            check("DUCK-30", "Reading leaves every byte of the file and no log beside it", not good and same and sorted(n for n in os.listdir(home) if n.startswith("shop")) == ["shop.duckdb"], (said, sorted(os.listdir(home))))
        finally:
            for one in (agent, second):
                one.run.stdin.close()
                one.run.wait(10)
    return 1 if files.failed else 0


if __name__ == "__main__":
    sys.exit(main())
