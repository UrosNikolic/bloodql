"""What can be done with a deployment. Pausing is only tried on a server of our own."""

import sys, time
from driver import *

w = WHERE
d = Db()
bad = 0


def go(sql, params=(), flags=0, error=None, want=None):
    global bad
    a = d.run(sql, params, flags)
    ok = (error in (a.error or "")) if error else not a.error and (want is None or a.rows == want)
    print("ok " if ok else "BAD", sql[:90], (a.error or a.rows[:3]) if not ok or want is None else "")
    bad += not ok
    return a


N = "BQL_TEST_VARIABLE"
go(f"call _convex:set_variable({{ name: '{N}', value: ?1 }})", ('it\'s "5" ü',))
go(f"select name, value, secret from _convex_variables where name='{N}'", flags=READ, want=[[N, 'it\'s "5" ü', "0"]])
go(f"call _convex:set_variable({{ name: '{N}', value: 'hidden', secret: true }})")
go(f"select name, value, secret from _convex_variables where name='{N}'", flags=READ, want=[[N, None, "1"]])
go(f"call _convex:remove_variable({{ name: '{N}' }})")
go(f"select count(*) from _convex_variables where name='{N}'", flags=READ, want=[["0"]])
go("call _convex:set_variable({ value: 'x' })", error="Say which one")
go(f"call _convex:set_variable({{ name: '{N}' }})", error="Say which value")
go("call _convex:set_variable({ name: 'a b', value: 'x' })", error="nvironment variable")
go("call _convex:cancel_scheduled()", error="Say which one")
go("call _convex:cancel_scheduled({ function: 'shop:nope' })", error="no function")
go("call shop:later({ ms: 600000, name: 'x' })")
go("call shop:later({ ms: 600000, name: 'y' })")
print("   waiting", d.run("select count(*) from _scheduled_functions where state ->> 'kind' = 'pending'").rows)
go("call _convex:cancel_scheduled({ function: 'shop:rename' })")
print("   waiting", d.run("select state ->> 'kind', count(*) from _scheduled_functions group by 1").rows)
# A component schedules on its own, and what waits there is cancelled with the name of the component.
for left in d.run("select id from _convex_waiting where component = 'counter' and args like '%inside%'", (), READ).rows:
    go("call _convex:cancel_run({ id: ?1, component: 'counter' })", left)
go("call counter/index:soon({ ms: 600000, name: 'inside' })")
go(
    "select component, function, args, state from _convex_waiting where args like '%inside\"}' and args not like '%from%'",
    flags=READ,
    want=[["counter", "counter/index:add", '{"name":"inside"}', "pending"]],
)
one = d.run("select id from _convex_waiting where component = 'counter' and args like '%inside\"}' order by at desc", (), READ).rows[0][0]
go("call _convex:cancel_run({ id: ?1, component: 'nowhere' })", (one,), error="no component")
go("call _convex:cancel_run({ id: ?1, component: ?2 })", (one, "counter"))
go("select count(*) from _convex_waiting where id = ?1", (one,), flags=READ, want=[["0"]])
runs = go(
    "select r.cron, r.function, r.result, r.took >= 0, r.at <= c.last_run from _convex_cron_runs r join _convex_crons c on c.name = r.cron and c.component = r.component"
)
bad += any(row[1:] != ["admin/clean", "success", "1", "1"] for row in runs.rows)
go(
    "select count(*) from _convex_crons c where last_run is not null and not exists (select 1 from _convex_cron_runs r where r.cron = c.name and r.at = c.last_run)",
    flags=READ,
    want=[["0"]],
)
a = go("call _convex:make_backup({ files: false })", error="only in its cloud" if w == "local" else None)
for i in range(1 if w == "local" else 60):
    a = d.run("select id, state, bytes, files, made, done, until, progress from _convex_backups order by made desc")
    if i == 0 or a.rows and a.rows[0][1] != "running" and a.rows[0][1] != "waiting":
        print("  ", a.error or a.rows[:2])
    if a.rows and a.rows[0][1] in ("ready", "failed"):
        break
    time.sleep(0.5)
go("call _convex:delete_backup({ id: '../x' })", error="no id")
if a.rows:
    go("call _convex:delete_backup({ id: ?1 })", (a.rows[0][0],))
    print("  ", d.run("select id, state from _convex_backups").rows)
# A run that came from the cache stands at the time when somebody asked, and not when it was worked out.
for _ in range(3):
    go("call shop:list({ city: 'Oslo' })")
    time.sleep(1.2)
a = d.run("select at, cached from _convex_logs where function = 'shop:list' order by rowid desc limit 3")
times = [int(row[0]) for row in a.rows]
if len(times) < 3 or any(later - earlier < 900 for later, earlier in zip(times, times[1:])) or not any(int(row[1]) for row in a.rows):
    bad += 1
    print("BAD runs from the cache stand at another time", a.rows, a.error)
if w == "local":
    go("call _convex:pause()")
    a = d.run("select count(*) from customers")
    print("   paused:", a.error or a.rows, a.hint)
    a = d.run("call shop:hello({ name: 'x' })")
    print("   paused:", a.error or a.rows, a.hint)
    if a.code != "paused" or "Resume it on the Server page" not in a.error:
        bad += 1
        print("BAD a paused deployment does not say how to go on")
    go("call _convex:resume()")
    go("call shop:hello({ name: 'x' })", want=[["Hello x"]])
print("bad", bad)

d.close()
sys.exit(1 if bad else 0)
