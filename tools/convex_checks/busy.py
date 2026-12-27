"""A Convex that is busy, through a door of our own that turns some requests away the way Convex does."""

import http.client, http.server, json, os, sys, tempfile, threading, time
import driver
from seed import *
from driver import *

S = server()
bad = 0
turned = {"code": None, "every": 0, "paths": (), "seen": 0, "sent": 0}
lock = threading.Lock()


class Door(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *a):
        pass

    def do_POST(self):
        body = self.rfile.read(int(self.headers.get("Content-Length", 0)))
        with lock:
            hit = turned["code"] and any(p.encode() in body or p == self.path for p in turned["paths"])
            turned["seen"] += bool(hit)
            hit = hit and (not turned["every"] or turned["seen"] % turned["every"])
            turned["sent"] += not hit and any(p.encode() in body for p in turned["paths"])
        if hit:
            code, said = 503, json.dumps({"code": turned["code"], "message": turned["says"]}).encode()
        else:
            to = (http.client.HTTPSConnection if WHERE == "cloud" else http.client.HTTPConnection)(PLACE.hostname, PLACE.port, timeout=60)
            to.request("POST", self.path, body, {k: v for k, v in self.headers.items() if k.lower() in ("authorization", "content-type", "convex-client")})
            got = to.getresponse()
            code, said = got.status, got.read()
            to.close()
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(said)))
        self.end_headers()
        self.wfile.write(said)


def ok(what, cond, more=""):
    global bad
    if not cond:
        bad += 1
    print("ok " if cond else "BAD", what, "" if cond else str(more)[:600])


def busy(code, every, *paths, says="There are no available workers to process the request"):
    turned.update(code=code, every=every, paths=paths, seen=0, sent=0, says=says)


door = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Door)
threading.Thread(target=door.serve_forever, daemon=True).start()
direct = Db()
real = driver.PLACE, driver.WHERE
driver.PLACE, driver.WHERE = driver.urllib.parse.urlsplit(f"http://127.0.0.1:{door.server_port}"), "local"
d = Db()
driver.PLACE, driver.WHERE = real
direct.run("drop table if exists bql_made", flags=0)

path = os.path.join(tempfile.mkdtemp(), "many.csv")
with open(path, "w") as f:
    f.write("n\n" + "".join(f"{i}\n" for i in range(20000)))
busy("TooManyWrites", 3, "addDocument", says="Too many writes per second.")
a = d.bring(path, "bql_made", [(0, "n", "number")], new=True)
had = direct.run("select count(*), count(distinct n) from bql_made").rows
ok(
    "an import waits for its turn, and every row goes in once",
    not a.error and a.affected == 20000 and had == [["20000", "20000"]] and turned["seen"] > turned["sent"],
    (a.error, had, turned),
)

busy("ExpiredInQueue", 3, "paginatedTableDocuments")
a = d.run("select count(*) from bql_made where n > 5")
ok("so does reading", not a.error, a.error)
busy("OptimisticConcurrencyControlFailure", 2, "patchDocumentsFields")
a = d.run("update bql_made set n = -1 where n = 7", flags=0)
ok("and a change that Convex says it did not keep", not a.error and a.affected == 1 and turned["seen"] == 2, (a.error, turned))

busy("SomethingNew", 0, "patchDocumentsFields")
a = d.run("update bql_made set n = -2 where n = 8", flags=0)
ok("a change is never sent twice where Convex does not say that", bool(a.error) and turned["seen"] == 1, (a.error, turned))

busy("TooManyWrites", 0, "patchDocumentsFields", says="Too many writes per second. Your deployment is limited to 4 bytes.")
t = time.time()
a = d.run("update bql_made set n = -3 where n = 9", flags=0)
t = time.time() - t
ok("after some seconds it gives up and says why", bool(a.error) and "limited to 4 bytes" in a.error and 4 < t < 16 and turned["seen"] > 3, (a.error, t, turned))
busy(None, 0)
a = d.run("select n from bql_made where n = 9")
ok("the connection is still good, and nothing changed", a.rows == [["9"]], a.error or a.rows)

busy("TooManyWrites", 0, "patchDocumentsFields")
t = time.time()
d.send("update bql_made set n = -3 where n = 10", flags=0)
threading.Timer(1.5, L.bql_cancel, (d.id, d.n)).start()
a = d.take()
t = time.time() - t
ok("a stop does not wait for the next try", a.status == 2 and t < 2.2, (a.status, a.error, t))
busy(None, 0)
direct.run("drop table if exists bql_made", flags=0)
d.close()
direct.close()
sys.exit(1 if bad else 0)
