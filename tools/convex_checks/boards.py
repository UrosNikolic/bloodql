"""The ready-made boards on a real deployment, made and drawn through the program itself, and times that date functions can read."""

import os, sys, tempfile
from driver import *

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import arriving, files

HOME = tempfile.mkdtemp(prefix="bloodql-", dir=os.environ.get("BLOODQL_FOLDER"))
bad = 0


def ok(what, cond, more=""):
    global bad
    bad += not cond
    print("ok " if cond else "BAD", what, "" if cond else str(more)[:1200], flush=True)


db = Db()


def one(sql):
    a = db.run(sql, (), READ)
    return a.error or a.rows


tables = one("select count(*), sum(documents) from _convex_tables where not system and component = ''")
ok("tables and documents are counted", isinstance(tables, list) and int(tables[0][0]) > 5 and float(tables[0][1]) > 1000, tables)
days = one("select date(moment(_creationTime)) as day, count(*) from orders group by 1")
ok("documents can be grouped by day", isinstance(days, list) and all(d and len(d) == 10 for d, _ in days) and sum(int(n) for _, n in days) == 800, days)
ok("a time keeps all its digits and its zone", one("select moment(1700375210047)") == [["2023-11-19 06:26:50.047+00:00"]], one("select moment(1700375210047)"))
ok("the first of its month", one("select date(moment(1700375210047), 'start of month')") == [["2023-11-01"]])

env = arriving.settle(HOME)
with open(f"{HOME}/key", "w") as f:
    f.write(os.environ["BLOODQL_CONVEX_KEY"])
os.chmod(f"{HOME}/key", 0o600)
with open(f"{HOME}/config/connections.toml", "a") as f:
    for name in ("convex", "again"):
        f.write(
            f'[[connection]]\nid = "{name}"\nname = "{name}"\nengine = "convex"\nlabel = "local"\nagents = "read"\nhost = "{os.environ["BLOODQL_CONVEX"]}"\npassword_from = "cat {HOME}/key"\n'
        )
agent = files.Agent(env)
for about, words in (("health", ("Largest tables", "Without a schema")), ("sales", ("orders", "total", "86400000", "Each month"))):
    good, code = agent.tool("starter_board", connection="convex", about=about)
    ok(f"a board about {about} is made", good and all(w in code for w in words), code)
    got = agent.ask("tools/call", {"name": "render_board", "arguments": {"connection": "convex", "code": code}})
    said = " ".join(c.get("text", "") for c in got.get("result", {}).get("content", []))
    ok(f"the board about {about} is drawn without a mistake", "No mistakes" in said, got.get("error") or said)
good, text = agent.tool("compare_schemas", connection="convex", **{"with": "again"})
ok("a deployment does not differ from itself", good and text.startswith("Nothing differs."), text)
for sql in ("tables", "functions", "crons"):
    ok(f"the {sql} could be compared", f"{sql}" not in text, text)
print("bad", bad)
sys.exit(1 if bad else 0)
