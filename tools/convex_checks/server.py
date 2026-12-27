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
if w == "local":
    go("call _convex:pause()")
    a = d.run("select count(*) from customers")
    print("   paused:", a.error or a.rows, a.hint)
    a = d.run("call shop:hello({ name: 'x' })")
    print("   paused:", a.error or a.rows, a.hint)
    go("call _convex:resume()")
    go("call shop:hello({ name: 'x' })", want=[["Hello x"]])
print("bad", bad)

d.close()
sys.exit(1 if bad else 0)
