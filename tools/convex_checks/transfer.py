"""Files between Convex and this computer."""

import sys, os, tempfile, hashlib, base64, threading
from driver import *

w = WHERE
d = Db()
bad = 0
T = tempfile.mkdtemp(prefix="bql-disk-", dir=os.environ.get("BLOODQL_FOLDER"))


def go(sql, want=None, no=None, flags=0):
    global bad
    a = d.run(sql, (), flags)
    ok = (no in (a.error or "")) if no else (not a.error and (want is None or want(a)))
    bad += not ok
    print("ok " if ok else "BAD", sql.replace(T, "T")[:110], "->", (a.error or str(a.rows)).replace(T, "T")[:150])
    return a


big = os.urandom(3_000_001 if w == "cloud" else 40_000_003)
for name, data in (("a b'ü.png", b"\x89PNG\r\n\x1a\n" + bytes(200)), ("none.txt", b""), ("big.bin", big)):
    open(f"{T}/{name}", "wb").write(data)
ids = []
for name, kind in (("a b'ü.png", "image/png"), ("none.txt", "text/plain"), ("big.bin", "application/octet-stream")):
    p = f"{T}/{name}"
    q = p.replace("'", "\\'")
    a = go(f"call _convex:add_file({{ from: '{q}' }})", lambda a: a.rows and int(float(a.rows[0][a.names.index("bytes")])) == os.path.getsize(p))
    i = a.rows[0][a.names.index("id")]
    ids.append(i)
    go(
        f"select contentType, size, sha256 from _storage where _id='{i}'",
        lambda a: a.rows == [[kind, str(os.path.getsize(p)), base64.b64encode(hashlib.sha256(open(p, "rb").read()).digest()).decode()]],
        flags=READ,
    )
    go(f"call _convex:save_file({{ id: '{i}', to: '{T}/back-{len(ids)}' }})", lambda a: open(f"{T}/back-{len(ids)}", "rb").read() == open(p, "rb").read())
os.mkdir(T + "/in")
go(f"call _convex:save_file({{ id: '{ids[0]}', to: '{T}/in' }})", lambda a: os.listdir(T + "/in") == [ids[0] + ".png"])
go(f"call _convex:save_file({{ id: '{ids[0]}', to: '{T}/in/' }})", lambda a: sorted(os.listdir(T + "/in")) == sorted([ids[0] + ".png", ids[0] + " (2).png"]))
go(f"call _convex:save_file({{ id: '{ids[0]}', to: '{T}/back-1' }})", no="there already")
go(f"call _convex:save_file({{ id: '{ids[0]}', to: 'x.png' }})", no="whole path")
go(f"call _convex:save_file({{ id: '{ids[0]}', to: '/root/x.png' }})", no="Permission denied")
go(f"call _convex:save_file({{ id: '{ids[0]}', to: '{T}/no/x.png' }})", no="No such file")
go(f"call _convex:save_file({{ id: 'nonsense', to: '{T}/x' }})", no=" ")
go(f"call _convex:save_file({{ to: '{T}/x' }})", no="Say which file")
go(f"call _convex:add_file({{ from: '{T}' }})", no="cannot be read")
go(f"call _convex:add_file({{ from: '{T}/nope' }})", no="cannot be read")
go(f"call _convex:add_file({{ from: '{T}/back-1', type: 'a\\r\\nX: y' }})", no="no type of a file")
go(f"call _convex:add_file({{ from: '{T}/back-1' }})", no="only reads", flags=READ)
a = go(f"call _convex:add_file({{ from: '{T}/back-1', type: 'image/x-mine' }})")
ids.append(a.rows[0][a.names.index("id")])
go(f"select contentType from _storage where _id='{ids[-1]}'", lambda a: a.rows == [["image/x-mine"]], flags=READ)
# stopped in the middle
n = d.send(f"call _convex:save_file({{ id: '{ids[2]}', to: '{T}/stopped' }})", (), 0)
time.sleep(0.012 if w == "local" else 0.35)
L.bql_cancel(d.id, n)
a = d.take()
print("   stopped:", a.error, [x for x in os.listdir(T) if "stopped" in x])
if a.error and [x for x in os.listdir(T) if "stopped" in x]:
    bad += 1
    print("BAD left something behind")
go("select 1", flags=READ)
if w == "cloud":
    a = go("call _convex:make_backup({ files: false })")
    i = a.rows[0][a.names.index("id")] if a.rows and "id" in a.names else None
    for _ in range(20):
        b = d.run("select id, state, bytes from _convex_backups order by made desc limit 1", (), READ).rows
        if b and b[0][1] == "ready":
            break
        time.sleep(2)
    go(
        f"call _convex:save_backup({{ id: '{b[0][0]}', to: '{T}/in' }})",
        lambda a: open(f"{T}/in/convex-{b[0][0]}.zip", "rb").read()[:2] == b"PK" and os.path.getsize(f"{T}/in/convex-{b[0][0]}.zip") == int(b[0][2]),
    )
    go(f"call _convex:save_backup({{ id: '{b[0][0]}', to: '{T}/in', name: 'Shop 2026-12-28 01.36' }})", lambda a: os.path.exists(f"{T}/in/Shop 2026-12-28 01.36.zip"))
    go(f"call _convex:save_backup({{ id: '{b[0][0]}', to: '{T}/in', name: '../out' }})", lambda a: not os.path.exists(f"{T}/out.zip"))
    go(f"call _convex:delete_backup({{ id: '{b[0][0]}' }})")
go("call _convex:save_backup({ id: '../x', to: '%s' })" % T, no="Say which backup")
go("call _convex:save_backup({ id: 'abc', to: '%s' })" % T, no=" ")
L.bql_hide(d.id, 4, b"", 0)
go(f"call _convex:save_file({{ id: '{ids[0]}', to: '{T}/agent' }})", no="Agents cannot")
go(f"call _convex:add_file({{ from: '{T}/back-1' }})", no="Agents cannot")
L.bql_hide(d.id, 0, b"", 0)
go("delete from _storage where _id in (%s)" % ",".join(f"'{i}'" for i in ids))
print("left", [x for x in os.listdir(T) if x.endswith(".part")])
print("bad", bad)
import shutil

shutil.rmtree(T)

d.close()
sys.exit(1 if bad else 0)
