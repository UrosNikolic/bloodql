"""Agents that reach BloodQL over HTTP, as `bloodql mcp --http` serves them. Everything here is a plain client on a socket."""
import fcntl
import http.client
import json
import os
import signal
import socket
import sqlite3
import subprocess
import sys
import tempfile
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
failed = 0


def check(name, title, good, about=""):
    global failed
    failed += not good
    print(f"{name} {'pass' if good else 'FAIL'} {title}{'' if good else f': {about}'}", flush=True)


class Caller:
    def __init__(self, port, token, name="Test"):
        self.port, self.token, self.session, self.name, self.n = port, token, None, name, 0

    def send(self, message, method="POST", path="/mcp", timeout=30, **headers):
        at = http.client.HTTPConnection("127.0.0.1", self.port, timeout=timeout)
        all_ = {"Accept": "application/json, text/event-stream", "Content-Type": "application/json", "Authorization": f"Bearer {self.token}"}
        if self.session:
            all_["Mcp-Session-Id"] = self.session
        all_ |= {k.replace("_", "-"): v for k, v in headers.items()}
        at.request(method, path, json.dumps(message) if message is not None else None, {k: v for k, v in all_.items() if v is not None})
        answer = at.getresponse()
        text = answer.read().decode()
        at.close()
        return answer.status, dict(answer.getheaders()), text

    def ask(self, method, params=None, **more):
        self.n += 1
        code, head, text = self.send({"jsonrpc": "2.0", "id": self.n, "method": method, "params": params or {}}, **more)
        self.head, self.raw = head, text
        if "event-stream" in head.get("Content-Type", ""):
            text = "".join(line[5:].strip() for line in text.splitlines() if line.startswith("data:"))
        return code, json.loads(text) if text.strip().startswith("{") else text

    def begin(self):
        code, said = self.ask("initialize", {"protocolVersion": "2025-06-18", "clientInfo": {"name": self.name}, "capabilities": {}})
        self.session = self.head.get("Mcp-Session-Id")
        self.send({"jsonrpc": "2.0", "method": "notifications/initialized"})
        return code, said

    def tool(self, which, **arguments):
        code, said = self.ask("tools/call", {"name": which, "arguments": arguments})
        return "\n".join(c.get("text", "") for c in said["result"]["content"]) if code == 200 and "result" in said else f"{code} {said}"


def children(pid):
    return subprocess.run(["pgrep", "-P", str(pid)], capture_output=True, text=True).stdout.split()


def until(true, seconds=5):
    end = time.time() + seconds
    while time.time() < end:
        if true():
            return True
        time.sleep(0.05)
    return bool(true())


def raw(port, data, wait=5.0):
    """Sends bytes as they are and gives back what came until the other side closed or was silent."""
    with socket.create_connection(("127.0.0.1", port), timeout=wait) as at:
        try:
            at.sendall(data)
        except OSError:
            pass
        got = b""
        try:
            while part := at.recv(65536):
                got += part
        except OSError:
            pass
        return got.decode(errors="replace")


def main():
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        env = dict(os.environ, BLOODQL_HOME=f"{home}/config", HOME=home)
        os.makedirs(f"{home}/config")
        with sqlite3.connect(f"{home}/shop.db") as db:
            db.executescript("create table orders (id integer primary key, note text); insert into orders values (1, 'a'), (2, 'b')")
        with open(f"{home}/config/connections.toml", "w") as f:
            f.write(f'[[connection]]\nid = "lite"\nname = "shop"\nengine = "sqlite"\nlabel = "local"\nchanges = "ask"\nagents = "ask"\nfile = "{home}/shop.db"\n')
        with socket.socket() as free:
            free.bind(("127.0.0.1", 0))
            port = free.getsockname()[1]
        program = [f"{ROOT}/build/bloodql", "mcp", "--http", "--port", str(port)]
        gate = subprocess.Popen(program, stderr=subprocess.PIPE, stdout=subprocess.DEVNULL, env=env, text=True)
        try:
            told = "".join(gate.stderr.readline() for _ in range(5))
            token = open(f"{home}/config/agents.token").read().strip()
            mode = os.stat(f"{home}/config/agents.token").st_mode & 0o777
            check("GATE-01", "It says its address and keeps the token private, without printing it", f"127.0.0.1:{port}/mcp" in told and mode == 0o600 and len(token) >= 32 and token not in told, (told, oct(mode)))

            one = Caller(port, token, "Desk")
            code, said = one.begin()
            tools = one.ask("tools/list")[1]["result"]["tools"]
            rows = one.tool("run_query", connection="shop", sql="select id, note from orders order by id")
            check("GATE-02", "An agent starts, sees the tools and reads", code == 200 and one.session and len(tools) > 30 and '[["1","a"],["2","b"]]' in rows, (code, one.session, len(tools), rows))
            code, _, text = one.send({"jsonrpc": "2.0", "method": "notifications/cancelled", "params": {"requestId": 99}})
            check("GATE-02", "A message that wants no answer gets none", code == 202 and text == "", (code, text))
            log = open(f"{home}/config/agents.log").read()
            check("GATE-02", "The log knows the agent by its name", "Desk" in log and "run_query" in log, log)

            strange = Caller(port, "x" * len(token))
            bad = [
                ("another token", strange.ask("tools/list")[0], 401),
                ("no token", one.send({"jsonrpc": "2.0", "id": 1, "method": "ping"}, Authorization=None)[0], 401),
                ("another page's origin", one.send({"jsonrpc": "2.0", "id": 1, "method": "ping"}, Origin="https://evil.example")[0], 403),
                ("another host name", one.send({"jsonrpc": "2.0", "id": 1, "method": "ping"}, Host="evil.example")[0], 403),
                ("another path", one.send({"jsonrpc": "2.0", "id": 1, "method": "ping"}, path="/")[0], 404),
                ("a session that is not there", one.send({"jsonrpc": "2.0", "id": 1, "method": "ping"}, Mcp_Session_Id="0" * 32)[0], 404),
                ("no session", one.send({"jsonrpc": "2.0", "id": 1, "method": "ping"}, Mcp_Session_Id=None)[0], 400),
                ("GET", one.send(None, method="GET")[0], 405),
            ]
            check("GATE-03", "Nobody else gets in", all(got == want for _, got, want in bad), [b for b in bad if b[1] != b[2]])
            check("GATE-03", "A page on this computer may ask", one.ask("ping", Origin=f"http://localhost:{port}")[0] == 200)

            outside = [line.split()[3] for line in subprocess.run(["ss", "-ltnH"], capture_output=True, text=True).stdout.splitlines() if line.split()[3].endswith(f":{port}")]
            check("GATE-03", "Only this computer can reach it", outside == [f"127.0.0.1:{port}"], outside)

            sure = f"Host: 127.0.0.1:{port}\r\nAuthorization: Bearer {token}\r\nMcp-Session-Id: {one.session}\r\n"
            broken = {
                "no request": raw(port, b"\0\1\2\3\r\n\r\n"),
                "a head without end": raw(port, b"POST /mcp HTTP/1.1\r\nX: " + b"a" * 200_000),
                "a length below zero": raw(port, f"POST /mcp HTTP/1.1\r\n{sure}Content-Length: -5\r\n\r\n".encode()),
                "a length beyond all": raw(port, f"POST /mcp HTTP/1.1\r\n{sure}Content-Length: 99999999999999999999\r\n\r\n".encode()),
                "two lengths": raw(port, f"POST /mcp HTTP/1.1\r\n{sure}Content-Length: 5\r\nContent-Length: 50\r\n\r\nhello".encode()),
                "a length and pieces": raw(port, f"POST /mcp HTTP/1.1\r\n{sure}Content-Length: 5\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n".encode()),
            }
            wrong = {what: text[:60] for what, text in broken.items() if not (text == "" or text.startswith("HTTP/1.1 4"))}
            check("GATE-04", "Broken requests are refused", not wrong and one.ask("ping")[0] == 200, wrong)
            for text in ("{", "[]", "3", '{"jsonrpc":"2.0","id":7}', "{}\n{}"):
                raw(port, f"POST /mcp HTTP/1.1\r\n{sure}Content-Type: application/json\r\nConnection: close\r\nContent-Length: {len(text)}\r\n\r\n{text}".encode())
            check("GATE-04", "After broken messages every answer still belongs to its question", [one.ask("ping")[1].get("id") for _ in range(3)] == [one.n - 2, one.n - 1, one.n], one.raw)
            body = json.dumps({"jsonrpc": "2.0", "id": "p", "method": "ping"})
            cut = "".join(f"{len(p):x}\r\n{p}\r\n" for p in (body[:9], body[9:20], body[20:]))
            got = raw(port, f"POST /mcp HTTP/1.1\r\n{sure}Connection: close\r\nTransfer-Encoding: chunked\r\n\r\n{cut}0\r\n\r\n".encode())
            check("GATE-04", "A message in pieces is put together", '"id":"p"' in got, got)
            large = one.tool("run_query", connection="shop", sql="select '" + "x" * 1_000_000 + "' as t")
            check("GATE-04", "A megabyte goes in", "xxx" in large and "long_values_cut" in large, large[:200])

            # Something else holds the file that says a window is open, so the question to a person waits.
            window = open(f"{home}/config/window", "a")
            fcntl.flock(window, fcntl.LOCK_SH)
            waits = lambda: [f for f in os.listdir(f"{home}/config/requests") if f.endswith(".toml")] if os.path.isdir(f"{home}/config/requests") else []
            change = {"name": "propose_change", "arguments": {"connection": "shop", "changes": [{"sql": "update orders set note = 'c' where id = 1", "rows": "1"}], "reason": "Test"}}
            held = []
            patient = Caller(port, token, "Patient")
            patient.begin()
            asks = threading.Thread(target=lambda: held.append(patient.ask("tools/call", change)))
            asks.start()
            asked = until(lambda: len(waits()) == 1)
            time.sleep(5)
            with open(f"{home}/config/requests/{waits()[0][:-5]}.answer", "w") as f:
                f.write("no")
            asks.join(10)
            check("GATE-09", "While a person decides, the answer is on its way as events", asked and ": waiting" in patient.raw and "said no" in str(held), (asked, patient.raw[:200], held))
            before = len(children(gate.pid))
            text = json.dumps({"jsonrpc": "2.0", "id": 9, "method": "tools/call", "params": change})
            at = socket.create_connection(("127.0.0.1", port))
            at.sendall(f"POST /mcp HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\nAuthorization: Bearer {token}\r\nMcp-Session-Id: {patient.session}\r\nContent-Length: {len(text)}\r\n\r\n{text}".encode())
            asked = until(lambda: len(waits()) == 1)
            at.close()
            check("GATE-09", "The question of an agent that went away goes away with it", asked and until(lambda: waits() == [] and len(children(gate.pid)) == before - 1), (asked, waits(), before, children(gate.pid)))
            window.close()

            many = [Caller(port, token, f"Desk {i}") for i in range(8)]
            answers = {}

            def work(i):
                many[i].begin()
                answers[i] = [many[i].tool("run_query", connection="shop", sql=f"select {i * 100 + k} as n") for k in range(12)]

            threads = [threading.Thread(target=work, args=(i,)) for i in range(8)]
            began = time.time()
            [t.start() for t in threads]
            [t.join() for t in threads]
            took = time.time() - began
            right = all(f'[["{i * 100 + k}"]]' in answers[i][k] for i in range(8) for k in range(12))
            check("GATE-05", "Eight agents at once each get their own answers", right and len({c.session for c in many}) == 8, answers if not right else "")
            shared = [None] * 20

            def same(k):
                c = Caller(port, token)
                c.session, c.n = one.session, 1000 + k
                shared[k] = c.ask("ping")[1].get("id") == 1001 + k

            threads = [threading.Thread(target=same, args=(k,)) for k in range(20)]
            [t.start() for t in threads]
            [t.join() for t in threads]
            check("GATE-05", "Twenty questions at once of one agent do not mix", all(shared), shared)
            began = time.time()
            for _ in range(200):
                one.ask("ping")
            each = (time.time() - began) / 200 * 1000
            check("GATE-05", "The way there costs next to nothing", each < 5, f"{each:.2f} ms")
            print(f"        one question and its answer take {each:.2f} ms, 96 queries of eight agents {took:.2f} s")

            before = len(children(gate.pid))
            gone = [c.send(None, method="DELETE")[0] for c in many]
            check("GATE-06", "An agent that says goodbye ends its program", set(gone) <= {200, 204} and until(lambda: len(children(gate.pid)) == before - 8) and many[0].ask("ping")[0] == 404, (gone, before, children(gate.pid)))

            taken = subprocess.run(program, stderr=subprocess.PIPE, env=env, text=True, timeout=10)
            check("GATE-07", "A port that is taken is said, and another one is suggested", taken.returncode == 1 and "taken" in taken.stderr and "--port" in taken.stderr, taken.stderr)
            again = open(f"{home}/config/agents.token").read().strip()
            check("GATE-07", "The token stays the same", again == token)
            left = children(gate.pid)
            gate.send_signal(signal.SIGINT)
            gate.wait(8)
            check("GATE-08", "Ctrl C ends it and every agent's program", until(lambda: not any(os.path.exists(f"/proc/{p}") for p in left)), left)
        finally:
            if gate.poll() is None:
                gate.kill()
    print("everything passed" if not failed else f"{failed} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
