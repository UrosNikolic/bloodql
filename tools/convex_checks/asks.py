"""The tools of an agent on a real deployment, through the program itself. A person who allows everything answers the
questions, so what an agent still cannot do is refused by BloodQL and not by the person."""

import json, os, sys, tempfile
from driver import *

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import arriving, files

HOME = tempfile.mkdtemp(prefix="bloodql-", dir=os.environ.get("BLOODQL_FOLDER"))
KEY = os.environ["BLOODQL_CONVEX_KEY"]
HOST = os.environ["BLOODQL_CONVEX"]
T = "bql_check"
bad = 0
db = Db()


def now(sql):
    """What is there now, read by a session that knows nothing yet."""
    a = Db().run(sql, (), READ)
    return a.error or a.rows


def ok(what, cond, more=""):
    global bad
    bad += not cond
    print("ok " if cond else "BAD", what, "" if cond else str(more)[:900], flush=True)


env = arriving.settle(HOME)
# A schedule would reach the systemd of this computer.
with open(f"{HOME}/bin/systemctl", "w") as f:
    f.write("#!/bin/sh\nexit 1\n")
os.chmod(f"{HOME}/bin/systemctl", 0o755)
with open(f"{HOME}/key", "w") as f:
    f.write(KEY)
os.chmod(f"{HOME}/key", 0o600)
RIGHTS = {
    "open": 'agents = "ask"\nchanges = "ask"',
    "shut": 'agents = "ask"\nchanges = "never"',
    "looks": 'agents = "read"\nchanges = "ask"',
    "off": 'agents = "off"\nchanges = "ask"',
    "careful": 'agents = "ask"\nchanges = "ask"',
}
with open(f"{HOME}/config/connections.toml", "w") as f:
    for name, rights in RIGHTS.items():
        f.write(
            f'[[connection]]\nid = "{name}"\nname = "{name}"\nengine = "convex"\nlabel = "local"\nhost = "{HOST}"\n{rights}\npassword_from = "cat {HOME}/key"\n'
        )
person = arriving.Person(f"{HOME}/config")
agent = files.Agent(env)
secret = KEY.split("|")[-1]


def tool(name, **args):
    """The answer, and what the person was asked. The deploy key is in neither."""
    before = len(person.seen)
    good, text = agent.tool(name, **args)
    asked = person.seen[before:]
    if secret in text or secret in json.dumps(asked):
        ok(f"{name} keeps the deploy key to itself", False)
    return good, text, asked


def change(*sql, on="open", rows=None):
    return tool("propose_change", connection=on, reason="a check", changes=[dict(sql=one, **({} if rows is None else {"rows": rows})) for one in sql])


db.run(f"drop table {T}", (), 0)

# ---- what it reads
for name, args, words in [
    ("list_connections", {}, "Ask to write"),
    ("get_connection", {}, "a command of the person"),
    ("test_connection", {}, "works"),
    ("list_tables", {}, "orders, table, about 800 rows"),
    ("describe_table", {"table": "orders"}, "links to customers"),
    ("search_schema", {"text": "customer"}, "orders.customer"),
    ("find_value", {"text": "Oslo", "tables": "customers"}, "customers.city, 16 rows"),
    ("get_diagram", {}, "erDiagram"),
    ("find_path", {"from": "orders", "to": "customers"}, "join customers on orders.customer = customers._id"),
    ("explain_query", {"sql": "select * from orders where status = 'paid'"}, "USING INDEX by_status"),
    ("run_query", {"sql": "ctx.db.query('customers').take(1)"}, "_creationTime"),
    ("run_query", {"sql": "call shop:hello({ name: 'x' })"}, "Hello x"),
    ("export_connection", {}, "without its password"),
]:
    good, text, asked = tool(name, **({} if name == "list_connections" else {"connection": "open"}), **args)
    ok(f"{name} answers", good and words in text and not asked, text)

# ---- what Convex does not have, with where to look instead
for name, args, words in [
    ("costly_queries", {}, "_convex_logs"),
    ("get_activity", {}, "_convex_logs"),
    ("stop_query", {"id": "1", "reason": "r"}, "_convex_logs"),
    ("get_sizes", {}, "documents"),
    ("maintain", {"action": "vacuum", "reason": "r"}, "itself"),
    ("get_users", {}, "dashboard"),
    ("get_server_settings", {}, "_convex_variable_names"),
    ("back_up", {}, "_convex_backups"),
    ("list_backups", {}, "_convex_backups"),
    ("restore_backup", {"backup": "x", "reason": "r"}, "only the person"),
    ("create_schedule", {"cron": "0 9 * * *", "backup": "everything", "reason": "r"}, "_convex_backups"),
]:
    good, text, asked = tool(name, connection="open", **args)
    ok(f"{name} says where to look instead", not good and words in text and "Server page" not in text and not asked, text)

# ---- what it changes
good, text, asked = change(f"create table {T} (a number)")
ok("a new table is asked for once", good and len(asked) == 1, (text, asked))
good, text, asked = change(f"insert into {T} (name, n) values ('a', 1), ('b', 2), ('c', 3)", rows=3)
ok("rows go in", good and "3 rows" in text and len(asked) == 1, text)
good, text, asked = change(f"update {T} set n = n + 10", rows=2)
ok("another number of rows than it said changes nothing", not good and float(now(f"select sum(n) from {T}")[0][0]) == 6, text)
good, text, asked = change(f"update {T} set n = 0 where name = 'a'", f"delete from {T} where name = 'b'", rows=1)
ok("two statements run", good and len(asked) == 1 and len(asked[0]["change"]) == 2, text)
ok(
    "and did what they say",
    now(f"select group_concat(name || cast(n as integer), ' ') from (select * from {T} order by name)") == [["a0 c3"]],
)

# ---- what can never work is not asked
for what, sql, words in [
    ("a column", "alter table customers add column x text", "convex/schema.ts"),
    ("a table that is not there", "delete from bql_nowhere", "bql_nowhere"),
    ("a function that is not there", "call shop:nowhere({})", "shop:nowhere"),
    ("a mistake", "delete from customers where citty = 'x'", "citty"),
    ("a backup to put back", "call _convex:restore_backup({ import: 'x' })", "only the person"),
    ("a file on this computer", "call _convex:save_file({ id: 'x', to: '/tmp/x' })", "files on this computer"),
    ("a file from this computer", "call _convex:add_file({ from: '/etc/hostname' })", "files on this computer"),
]:
    good, text, asked = change(sql, rows=1)
    ok(f"nobody is asked about {what}", not good and words in text and not asked, (text, asked))

# ---- who may not
for on, words in (("looks", "only read"), ("shut", "never change"), ("off", "")):
    good, text, asked = change(f"delete from {T}", on=on, rows=2)
    ok(f"{on} changes nothing", not good and words in text and not asked, text)
good, text, _ = tool("run_query", connection="off", sql="select 1")
ok("one that is off is not read", not good, text)
good, text, asked = tool("run_query", connection="open", sql=f"delete from {T}")
ok("a query changes nothing", not good and not asked and now(f"select count(*) from {T}") == [["2"]], text)

# ---- boards and schedules only read
for what, sql in (("a delete", f"delete from {T}"), ("a function", "call shop:rename({})"), ("a pause", "call _convex:pause()")):
    code = f'table "x" {{ sql = "{sql}" }}'
    got = agent.ask("tools/call", {"name": "render_board", "arguments": {"connection": "open", "code": code}})
    said = json.dumps(got)
    ok(f"a board does not run {what}", "No mistakes" not in said, said)
    good, text, asked = tool("create_schedule", connection="open", cron="0 9 * * *", query=sql, reason="r")
    ok(f"a schedule does not take {what}", not good, (text, asked))
ok(
    "nothing of it happened",
    now(f"select count(*) from {T}") == [["2"]] and now("select state from _convex_deployment") != [["paused"]],
    now("select * from _convex_deployment"),
)

# ---- another address
good, text, asked = tool("update_connection", connection="open", reason="r", host="https://happy-otter-123.eu-west-1.convex.cloud")
said = asked[0]["prepared"] if asked else ""
ok(
    "a new address comes without the port of the old one",
    good and 'host = "happy-otter-123.eu-west-1.convex.cloud"' in said and "port =" not in said,
    said or text,
)
# Paranoid is reached without a question, and from then on nothing gets through.
good, text, asked = tool("protect_connection", connection="careful", level="paranoid", reason="a check")
ok("an agent may protect more at once", good and not asked, (text, asked))
good, text, asked = change(f"update {T} set n = 99 where n = 1", on="careful", rows=1)
ok("a paranoid connection changes nothing for an agent", not good and not asked and now(f"select count(*) from {T} where n = 99") == [["0"]], text)
good, text, asked = tool("run_query", connection="careful", sql="call shop:rename({ id: 'x', name: 'y' })")
ok("nor through a function", not good and not asked, (text, asked))
good, text, asked = tool("run_query", connection="careful", sql="select email from customers limit 5")
ok("and shows no personal data", good and "@example.com" not in text, text)
person.says = False
good, text, asked = tool("protect_connection", connection="careful", level="open", reason="a check")
person.says = True
ok("protecting less waits for the person", not good and len(asked) == 1, (text, asked))
good, text, asked = change(f"update {T} set n = 99 where n = 1", on="careful", rows=1)
ok("and a no leaves it as it was", not good and not asked, text)
good, text, asked = tool("update_connection", connection="open", reason="r", password="x")
ok("a key is never taken from an agent", not good and not asked, text)
good, text, asked = tool("add_connection", link=f"convex://{'dev:happy-otter-123'}%7Cabc@happy-otter-123.convex.cloud", reason="r")
ok("nor in a link", not good and not asked and "deploy key" in text, text)

# ---- hidden personal data
good, text, asked = tool("protect_connection", connection="open", level="careful", personal="hidden", reason="r")
ok("personal data can be hidden", good, text)
good, text, _ = tool("run_query", connection="open", sql="select _id, name, email from customers", rows=400)
ok("and then no address is in an answer", good and "@example.com" not in text and "•" in text, text)
rows = json.loads(text)["rows"] if good else []
ok(
    "but every id is",
    len({r[0] for r in rows}) == len(rows) and all("•" not in r[0] for r in rows) and len(rows) > 100,
    [r[0] for r in rows if "•" in r[0]][:3],
)
for sql in ("ctx.db.query('customers').take(1)", "call shop:list({})", "select lines from _convex_logs"):
    good, text, _ = tool("run_query", connection="open", sql=sql)
    ok(f"no way around it with {sql[:30]}", not good, text)

agent.run.kill()
db.run(f"drop table {T}", (), 0)
print("bad", bad)
sys.exit(1 if bad else 0)
