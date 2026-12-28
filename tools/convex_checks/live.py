"""A table says when it changes, for as long as somebody listens, also after the line broke."""

import socket
import sys
import threading
import time
from seed import *
from driver import *

S = server()
bad = 0


def ok(what, cond, more=""):
    global bad
    if not cond:
        bad += 1
    print("ok " if cond else "BAD", what, "" if cond else more)


def said(d):
    return [one[1:] for one in (text(L.bql_said, d.id) or "").split("\x1e") if one[:1] == "n"]


def news(d, most):
    """What was heard, as soon as there is something, and how long that took."""
    began = time.time()
    while time.time() - began < most:
        if got := said(d):
            return got, time.time() - began
        time.sleep(0.02)
    return [], most


def listen(d, *names):
    L.bql_listen(d.id, 1)
    return d.send([("listen", (name,), -1) for name in names], flags=HEAR)


def stop(d, ticket):
    L.bql_cancel(d.id, ticket)
    return d.take(5)


writer, ear = Db(), Db()
do = lambda sql, p=(): writer.run(sql, p, flags=0)
do("delete from loose where Name = 'live'")
ear.run("select 1")
ticket = listen(ear, "loose", "counter/counts", "_storage", "_scheduled_functions")
time.sleep(2.5)
ok("nothing is said before something changed", not (got := said(ear)), got)
a = do("insert into loose(Name) values ('live')")
got, took = news(ear, 5)
ok(f"a new document is heard, {took * 1000:.0f} ms after it was saved", got == ["loose"] and took < 1.5, (a.error, got))
do("update loose set n = 7 where Name = 'live'")
ok("a changed one too", news(ear, 5)[0] == ["loose"])
do("update orders set status = status where _id in (select _id from orders limit 1)")
ok("another table is not", not (got := news(ear, 1.5)[0]), got)
do("delete from loose where Name = 'live'")
ok("a deleted one is", news(ear, 5)[0] == ["loose"])
began = time.time()
a = stop(ear, ticket)
ok("it stops at once", a.status == 2 and time.time() - began < 1, (a.status, a.error, time.time() - began))
a = ear.run("select count(*) from loose")
ok("and the session goes on", not a.error, a.error)
# Words of the server are hidden together with personal data, but not that a table changed. Nobody reads between the two.
L.bql_hide(ear.id, 1, b"", 0)
said(ear)
ticket = listen(ear, "loose")
time.sleep(1.5)
do("insert into loose(Name) values ('live')")
time.sleep(1)
do("update loose set n = 7 where Name = 'live'")
time.sleep(1)
heard = [one for one in (text(L.bql_said, ear.id) or "").split("\x1e") if one]
ok("while personal data is hidden every change is heard", heard == ["don", "nloose", "nloose"], heard)
do("delete from loose where Name = 'live'")
a = stop(ear, ticket)
a = ear.run("call shop:list({})")
ok("and a call says why it is closed", a.error and "a function may give back any of it" in a.error, a.error)
L.bql_hide(ear.id, 0, b"", 0)
said(ear)
ticket = listen(ear, "nobody has this")
a = ear.take(10)
ok("a table that is not there is refused", a.error and "no such table" in a.error, a.error)

if WHERE == "local":
    # A line that breaks, as it does when a computer sleeps.
    door, lines = socket.create_server(("127.0.0.1", 0)), []

    def carry(a, b):
        try:
            while piece := a.recv(65536):
                b.sendall(piece)
        except OSError:
            pass
        for one in (a, b):
            try:
                one.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass

    def serve():
        while True:
            try:
                a, _ = door.accept()
            except OSError:
                return
            b = socket.create_connection((PLACE.hostname, PLACE.port))
            lines.append(a)
            for pair in ((a, b), (b, a)):
                threading.Thread(target=carry, args=pair, daemon=True).start()

    threading.Thread(target=serve, daemon=True).start()
    far = Db(door.getsockname()[1])
    ticket = listen(far, "loose")
    time.sleep(1.5)
    for one in lines:
        try:
            one.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
    do("insert into loose(Name) values ('live')")
    got, took = news(far, 8)
    ok(f"what changed while the line was broken is heard {took * 1000:.0f} ms later", got == ["loose"], got)
    do("delete from loose where Name = 'live'")
    ok("and it goes on", news(far, 5)[0] == ["loose"])
    a = stop(far, ticket)
    ok("and stops", a.status == 2, (a.status, a.error))
    far.close()
ear.close()
writer.close()
print("bad", bad)
sys.exit(1 if bad else 0)
