"""What a deployment says about itself, read in SQL: its logs, its health and that of one function, usage, rights and history."""

import sys, time
from driver import *

d = Db()
bad = 0


def ok(what, good, said=""):
    global bad
    print("ok " if good else "BAD", what, said if not good else "")
    bad += not good


def rows(sql, params=()):
    a = d.run(sql, params, READ)
    if a.error:
        ok(sql[:90], False, a.error)
    return a.rows


def numbers(name, measure):
    """How much one function did in the hour, in calls and not in calls for each minute."""
    return round(sum(float(x[0] or 0) for x in rows(f"select value from _convex_health where name = '{name}' and measure = '{measure}'")))


word = f"log {time.time():.3f}"
rows("select count(*) from _convex_logs")
was = {k: numbers("shop:hello", k) for k in ("calls", "errors")}, {k: numbers("shop:wrong", k) for k in ("calls", "errors")}
for i in range(6):
    d.run(f"call shop:hello({{ name: '{word} {i % 2}' }})")
for i in range(2):
    d.run("call shop:wrong({})")
time.sleep(1.5)
new = rows("select run, function, type, result, took, caller, cached from _convex_logs where function = 'shop:hello' order by ended desc limit 6")
ok("every run is there", len(new) == 6 and all(r[1:4] == ["shop:hello", "query", "done"] and float(r[4]) >= 0 for r in new), new)
ok("no line of the log comes twice", rows("select count(*) - count(distinct run) from _convex_logs where result <> 'running'") == [["0"]])
ok(
    "an error is told whole",
    rows("select error like '%shop%' or length(error) > 5, lines is not null from _convex_logs where function = 'shop:wrong' order by ended desc limit 1")[0][0]
    == "1",
)

all_of = {r[0] for r in rows("select distinct measure from _convex_health")}
ok("the health of everything", {"calls", "delay", "listeners"} <= all_of, all_of)
ok("only what is asked for", {r[0] for r in rows("select distinct measure from _convex_health where measure = 'calls'")} == {"calls"})
ok("nothing about tables that Convex keeps", rows("select count(*) from _convex_health where measure = 'reruns' and name like '%, _cron%'") == [["0"]])

one = rows("select measure, count(*) from _convex_health where name = 'shop:hello' group by 1 order by 1")
ok(
    "one query has all its measures by the minute",
    one == [["cached", "60"], ["calls", "60"], ["errors", "60"], ["took50", "60"], ["took95", "60"], ["took99", "60"]],
    one,
)
now = {k: numbers("shop:hello", k) for k in ("calls", "errors")}, {k: numbers("shop:wrong", k) for k in ("calls", "errors")}
ok("every call is counted", now[0]["calls"] - was[0]["calls"] in (5, 6, 7) and now[0]["errors"] == was[0]["errors"], (was, now))
ok("and every error", now[1]["errors"] - was[1]["errors"] in (1, 2, 3), (was, now))
ok("a mutation has no cache", rows("select count(*) from _convex_health where name = 'shop:rename' and measure = 'cached'") == [["0"]])
ok("a function of a component", len(rows("select distinct measure from _convex_health where name = 'counter/index:labels'")) == 6)
ok("an HTTP action", len(rows("select distinct measure from _convex_health where name = 'GET /files/*'")) == 5)
ok("no function has this name", rows("select count(*) from _convex_health where name = 'shop:it''s not'") == [["0"]])

ok("usage", len(rows("select * from _convex_usage")) > 0)
ok("the deployment", len(rows("select * from _convex_deployment")) > 0)
rows("select * from _convex_rights")
a = d.run("select * from _convex_history", (), READ)
ok("the history, or why there is none", not a.error or a.code in (("plan", "42501") if WHERE == "cloud" else ("alone",)), (a.code, a.error))
print("bad", bad)
d.close()
sys.exit(1 if bad else 0)
