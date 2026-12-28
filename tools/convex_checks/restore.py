"""Puts a backup back, one that Convex keeps in the cloud and a file into a server of our own. All tables are replaced by it."""

import io, json, os, sys, time, zipfile
from driver import *

d = Db()
bad = 0


def ok(what, good, said=""):
    global bad
    print("ok " if good else "BAD", what, said if not good else "")
    bad += not good


def go(sql, params=(), flags=0):
    return d.run(sql, params, flags)


def many(table):
    a = go(f"select count(*) from {table}", (), READ)
    return int(a.rows[0][0]) if a.rows else a.error


def plan(a):
    return {(t["componentPath"], t["tableName"]): (t["existingDocuments"], t["documentsToAdd"], t["documentsToDelete"]) for t in json.loads(a.rows[0][1])}


folder = os.environ.get("BLOODQL_FOLDER", "/tmp")
none = os.path.join(folder, "none.zip")
with open(none, "w") as f:
    f.write("this is no zip")
for args, why in (
    ("{ from: ?1 }", "no backup of Convex"),
    ("{ from: '/nowhere/x.zip' }", "cannot be read"),
    ("{ id: '../x' }", "which backup"),
    ("{}", "which backup"),
):
    a = go(f"call _convex:read_backup({args})", (none,) if "?1" in args else ())
    ok(f"read_backup({args})", why in (a.error or ""), a.error)
a = go("call _convex:restore_backup({})")
ok("nothing is restored without reading it first", "Read the backup first" in (a.error or ""), a.error)
for args, why in (
    ("{ every: 'month', at: '03:30' }", "every day or on one day"),
    ("{ every: 'day', at: '25:00' }", "what time"),
    ("{ every: 'day', at: '03:30', days: 3 }", "7 to 30"),
):
    a = go(f"call _convex:schedule_backups({args})")
    ok(f"schedule_backups({args})", why in (a.error or ""), a.error)
ok("no schedule is there", go("select * from _convex_backup_schedule", (), READ).rows == [])
a = go("call _convex:schedule_backups({ every: 'monday', at: '03:30', days: 7 })")
if a.error:
    lacks = a.code == "42501" and "lacks deployment:backups:configurePeriodic" in a.error
    ok("a plan or a key without schedules says so", lacks or a.code == "plan" and "Pro plan" in a.error, a.error)
else:
    ok("the schedule is there", go("select every, at, days, files from _convex_backup_schedule", (), READ).rows == [["monday", "03:30", "7", "1"]])
    ok("and gone again", not go("call _convex:unschedule_backups()").error and not go("select * from _convex_backup_schedule", (), READ).rows)

before = many("customers")
if WHERE == "cloud":
    # The free plan keeps two, so one of ours that was left behind has to go first.
    a = go("call _convex:make_backup({ files: true })")
    ok("a backup is made", not a.error, a.error)
    kept = go("select id from _convex_backups order by made desc limit 1", (), READ).rows[0][0]
    for _ in range(90):
        if go("select state from _convex_backups where id = ?1", (kept,), READ).rows == [["ready"]]:
            break
        time.sleep(1)
    ask, value = "{ id: ?1 }", kept
    wants = before
else:
    # A backup is a zip with a file of documents for every table.
    # An import wants every number with a point.
    rows = []
    for r in go("select _id, _creationTime, name, email, vip from customers order by _creationTime limit 5", (), READ).rows:
        rows.append({"_id": r[0], "_creationTime": float(r[1]), "name": r[2], "email": r[3], "vip": r[4] in ("1", "true")})
    value = os.path.join(folder, "backup.zip")
    with zipfile.ZipFile(value, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("customers/generated_schema.jsonl", '"uniform"\n')
        z.writestr("customers/documents.jsonl", "".join(json.dumps(r) + "\n" for r in rows))
    ask, wants = "{ from: ?1 }", 5
    odd = os.path.join(folder, "odd.zip")
    with zipfile.ZipFile(odd, "w") as z:
        z.writestr("customers/documents.jsonl", json.dumps({k: v for k, v in rows[0].items() if k != "vip"}) + "\n")
    a = go("call _convex:read_backup({ from: ?1 })", (odd,))
    a = a if a.error else go("call _convex:restore_backup({ import: ?1 })", (a.rows[0][0],))
    ok(
        "a backup from before the schema changed says which table",
        'does not fit the schema of "customers"' in (a.error or "") and 'needs "vip"' in a.error,
        a.error,
    )
    ok("and changes nothing", many("customers") == before, many("customers"))
go("delete from customers where _id in (select _id from customers order by _creationTime desc limit 3)")
now = many("customers")
ok("three documents are gone", now == before - 3, now)
a = go(f"call _convex:read_backup({ask})", (value,))
ok("the backup is read", not a.error, a.error)
p = plan(a)
ok("the plan says what changes", p.get((None, "customers")) == (now, wants, now), p)
ok("reading it changed nothing", many("customers") == now)
first = a.rows[0][0]
ok("it can be forgotten", not go("call _convex:forget_restore({ import: ?1 })", (first,)).error)
a = go("call _convex:restore_backup({ import: ?1 })", (first,))
ok("and then it does nothing any more", a.error and many("customers") == now, a.error)
a = go(f"call _convex:read_backup({ask})", (value,))
b = go("call _convex:restore_backup({ import: ?1 })", (a.rows[0][0],))
ok("it is back", not b.error and int(b.rows[0][0]) >= wants, (b.error, b.rows))
ok("with all of its documents", many("customers") == wants, many("customers"))
if WHERE == "local":
    ok("what is not in it is gone", many("orders") == 0, many("orders"))
    ok("ids stayed", go("select count(*) from customers where _id = ?1", (rows[0]["_id"],), READ).rows == [["1"]])
else:
    ok("the backup goes", not go("call _convex:delete_backup({ id: ?1 })", (kept,)).error)
a = go("call _convex:restore_backup({ import: ?1 })", (a.rows[0][0],))
ok("nothing happens twice", "back already" in (a.error or ""), a.error)
d.close()

# Agents cannot do any of this.
g = Db()
L.bql_hide(g.id, 4, b"", 0)
a = g.run("call _convex:read_backup({ id: 'abc' })", (), 0)
ok("an agent cannot restore", "only the person" in (a.error or ""), a.error)
g.close()
print("bad", bad)
sys.exit(1 if bad else 0)
