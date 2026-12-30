"""Fetches the engine for DuckDB files the way a person does, from a server on this computer, and tries everything that can go wrong."""
import concurrent.futures
import http.server
import os
import stat
import subprocess
import sys
import tempfile
import threading

import duck
import measure

APP = os.path.join(measure.ROOT, "build", "bloodql")


class Server(http.server.ThreadingHTTPServer):
    """Hands out the real archive, or what a test puts in its place."""

    def __init__(self):
        with open(duck.ARCHIVE, "rb") as f:
            self.whole = f.read()
        self.asked, self.answer = [], self.whole
        super().__init__(("127.0.0.1", 0), Handler)
        threading.Thread(target=self.serve_forever, daemon=True).start()

    @property
    def place(self):
        return f"http://127.0.0.1:{self.server_address[1]}"


class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def do_GET(self):
        s = self.server
        s.asked.append((self.path, dict(self.headers)))
        what = s.answer(self) if callable(s.answer) else s.answer
        if what is None:
            return
        self.send_response(200)
        self.send_header("Content-Length", str(len(what)))
        self.end_headers()
        try:
            self.wfile.write(what)
        except (BrokenPipeError, ConnectionResetError):
            pass


def sent_on(to):
    """An answer that says the file is somewhere else. Whoever comes to that place gets the file."""
    def answer(h):
        if h.path == "/moved":
            return h.server.whole
        h.send_response(302)
        h.send_header("Location", to)
        h.send_header("Content-Length", "0")
        h.end_headers()
    return answer


def missing(h):
    h.send_error(404)


def get(place, home):
    env = {k: v for k, v in os.environ.items() if k not in ("BLOODQL_DUCKDB", "LD_LIBRARY_PATH")}
    env |= {"BLOODQL_HOME": home, "BLOODQL_ENGINES": place, "LD_LIBRARY_PATH": f"{measure.ROOT}/vendor/wgpu/lib"}
    done = subprocess.run([APP, "get", "duckdb"], env=env, capture_output=True, text=True, timeout=60)
    return done.returncode, done.stderr.strip()


def left(home):
    """Every file below, without the empty one that keeps two from working at the same time."""
    return sorted(os.path.relpath(os.path.join(d, f), home) for d, _, files in os.walk(home) for f in files if not f.endswith(".lock"))


failed = 0


def confirm(name, title, good, saw):
    global failed
    failed += 0 if good else 1
    print(f"{name} {'pass' if good else 'FAIL'} {title}{'' if good else ': ' + str(saw)[:900]}", flush=True)


def main():
    duck.fetch()
    version, name, _, _ = duck.wanted()
    wanted = [f"engines/duckdb-{version}/{duck.NAME}"]
    server = Server()
    with tempfile.TemporaryDirectory(prefix="bloodql-") as folder:
        home = lambda n: os.path.join(folder, n)
        server.answer = sent_on("/moved")
        got = get(server.place, home("good"))
        confirm("DUCK-19", "One command brings the engine, also when the server sends it on", got[0] == 0 and left(home("good")) == wanted, (got, left(home("good"))))
        path, headers = server.asked[0]
        confirm("DUCK-19", "It asks for the release by name and says nothing about anybody",
                path == f"/v{version}/duckdb-shared-libs-{name}.tar.gz" and set(headers) == {"Host", "User-Agent", "Connection"} and headers["User-Agent"] == "BloodQL", server.asked[0])
        before = len(server.asked)
        again = get(server.place, home("good"))
        confirm("DUCK-19", "The second time nothing is fetched", again[0] == 0 and len(server.asked) == before, (again, len(server.asked) - before))

        changed = bytearray(server.whole)
        changed[len(changed) // 2] ^= 1
        for title, answer, says in (
            ("A file with one changed bit is thrown away", bytes(changed), "did not arrive whole"),
            ("Half a file is thrown away", server.whole[: len(server.whole) // 2], "did not arrive whole"),
            ("A file that is too long is thrown away", server.whole + b"x", "did not arrive whole"),
            ("A server without the file says so", missing, "404"),
            ("Being sent on without an end stops", sent_on("/round"), "302"),
            ("Being sent to another computer without encryption is refused", sent_on("http://192.0.2.1/x"), "could not be read"),
        ):
            server.answer = answer
            got = get(server.place, home("bad"))
            confirm("DUCK-20", title, got[0] == 1 and says in got[1] and left(home("bad")) == [], (got, left(home("bad"))))
        server.answer = server.whole
        got = get(server.place, home("bad"))
        confirm("DUCK-20", "After all that it still arrives", got[0] == 0 and left(home("bad")) == wanted, (got, left(home("bad"))))

        os.makedirs(home("closed"))
        os.chmod(home("closed"), stat.S_IRUSR | stat.S_IXUSR)
        got = get(server.place, home("closed"))
        confirm("DUCK-20", "A folder that may not be written says so", got[0] == 1 and "no room to write" in got[1], got)
        os.chmod(home("closed"), stat.S_IRWXU)

        before = len(server.asked)
        with concurrent.futures.ThreadPoolExecutor() as pool:
            three = list(pool.map(lambda _: get(server.place, home("three")), range(3)))
        confirm("DUCK-20", "Three at once fetch it once", all(code == 0 for code, _ in three) and len(server.asked) == before + 1 and left(home("three")) == wanted, (three, len(server.asked) - before))
    server.shutdown()
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
