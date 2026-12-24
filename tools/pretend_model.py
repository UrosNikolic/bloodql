"""A server that speaks like a language model and answers by a script, so the assistant can be tried without a real one.

What it does depends on a word in the question. Everything it was sent is kept in `Server.got`.
Run it by itself to try the window by hand: python3 tools/pretend_model.py 11999
"""
import http.server
import json
import re
import sys
import threading
import time

WEEKLY = """select date_trunc('week', started_at) as week, count(*) as patients
from patients
where started_at >= date_trunc('year', now())
group by 1
order by 1"""
BOARD = """number "Patients" {
  width 4
  sql select count(*) from patients
}
bar "By status" {
  width 8
  sql select status, count(*) from patients group by 1 order by 2 desc
}
"""


def script(question, results):
    """What comes next, as text and calls. `results` are the answers to the calls so far."""
    n = len(results)
    for word, tool, name in (("try ", "show_query", "sql"), ("explain ", "explain_query", "sql"), ("read ", "read_rows", "sql"), ("measure ", "measure_schema", "about")):
        if question.startswith(word):
            return ("", [(tool, {name: question[len(word):], "title": "Tried", "why": "To try it."})], 0) if n == 0 else ("Done.", [], 0)
    if "sluggish" in question:
        return "This answer takes its time, so there is a moment to stop it. " * 40, [], 0.03
    if "long" in question:
        lines = [f"{i}. The table `patients` has a column `patients.status`, and line {i} says so again in enough words to need a second line." for i in range(1, 301)]
        return "\n".join(lines), [], 0
    if "break" in question and not results:
        return "This stops in the mid", None, 0.01
    if "rows" in question:
        if n == 0:
            return "I need a few rows for that.", [("read_rows", {"sql": "select id, status, started_at from patients order by started_at desc limit 5", "why": "To see how the newest patients look."})], 0
        return ("It answered " + ("nothing, since you said no." if "said no" in results[-1] else "with rows.")) + "\n\nEach row of `patients` has a `status`.", [], 0
    if "secret" in question:
        if n == 0:
            return "", [("search_schema", {"text": "ssn"}), ("read_rows", {"sql": "select notes from patients", "why": "To look."})], 0
        return "I found nothing about that.", [], 0
    if "board" in question:
        if n == 0:
            return "", [("board_guide", {"part": ""})], 0
        if n == 1:
            return "", [("show_board", {"title": "Patients", "code": BOARD})], 0
        return "It has the number of patients and how they are spread over their status.", [], 0
    if "plan" in question or "faster" in question:
        if n == 0:
            return "", [("explain_query", {"sql": "select * from patients where status = 'done'"})], 0
        return "It reads the whole table `patients`, since no index has `patients.status` first.\n\n```sql\ncreate index on patients (status)\n```\n\nThat makes writing a little slower.", [], 0
    if "week" in question:
        if n == 0:
            return "I will look at the table first.", [("describe_tables", {"tables": "patients"})], 0
        if n == 1:
            return "", [("show_query", {"title": "Patients each week", "sql": WEEKLY.replace("started_at)", "begun_at)")})], 0
        if n == 2:
            return "", [("show_query", {"title": "Patients each week", "sql": WEEKLY})], 0
        return "This counts the rows of `patients` by `patients.started_at`, one line for each week of this year.\n\n- A week starts on **Monday**.\n- Weeks without a new patient are missing.\n- There is no column `patients.week_no`, so the date is used.", [], 0
    return "A patient is one row in `patients`. Their visits point to it through `visits.patient_0_id`.", [], 0


class Server(http.server.BaseHTTPRequestHandler):
    got = []
    protocol_version = "HTTP/1.1"

    def log_message(self, *args):
        pass

    def do_GET(self):
        if self.headers.get("Authorization") != "Bearer sk-pretend" and "open" not in self.path:
            body = json.dumps({"error": {"message": "Incorrect API key provided."}}).encode()
            self.send_response(401)
        else:
            body = json.dumps({"object": "list", "data": [{"id": f"pretend-{n}", "object": "model"} for n in ("small", "large", "code")]}).encode()
            self.send_response(200)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def piece(self, data):
        text = f"data: {data}\n\n".encode()
        self.wfile.write(f"{len(text):x}\r\n".encode() + text + b"\r\n")
        self.wfile.flush()

    def do_POST(self):
        body = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        Server.got.append((dict(self.headers), body))
        if self.headers.get("Authorization") != "Bearer sk-pretend":
            out = json.dumps({"error": {"message": "Incorrect API key provided."}}).encode()
            self.send_response(401)
            self.send_header("Content-Length", str(len(out)))
            self.end_headers()
            self.wfile.write(out)
            return
        asked = [i for i, m in enumerate(body["messages"]) if m["role"] == "user"]
        question = body["messages"][asked[-1]]["content"].lower()
        results = [m["content"] for m in body["messages"][asked[-1]:] if m["role"] == "tool"]
        text, calls, wait = script(question, results)
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.send_header("Transfer-Encoding", "chunked")
        self.end_headers()
        try:
            for part in re.findall(r"\s*\S+", text):
                self.piece(json.dumps({"model": body["model"], "choices": [{"index": 0, "delta": {"content": part}}]}))
                if wait or len(text) < 2000:
                    time.sleep(wait or 0.004)
            if calls is None:
                self.connection.close()
                return
            for i, (name, args) in enumerate(calls):
                whole = json.dumps(args)
                self.piece(json.dumps({"choices": [{"index": 0, "delta": {"tool_calls": [{"index": i, "id": f"call_{len(results)}_{i}", "type": "function", "function": {"name": name, "arguments": ""}}]}}]}))
                for at in range(0, len(whole), 24):
                    self.piece(json.dumps({"choices": [{"index": 0, "delta": {"tool_calls": [{"index": i, "function": {"arguments": whole[at:at + 24]}}]}}]}))
            self.piece(json.dumps({"choices": [{"index": 0, "delta": {}, "finish_reason": "tool_calls" if calls else "stop"}]}))
            self.piece(json.dumps({"choices": [], "usage": {"prompt_tokens": 1234 + len(results), "completion_tokens": 87}}))
            self.piece("[DONE]")
            self.wfile.write(b"0\r\n\r\n")
        except (BrokenPipeError, ConnectionResetError, ValueError):
            pass


def start(port=0):
    """Starts it in the background and returns its address."""
    server = http.server.ThreadingHTTPServer(("127.0.0.1", port), Server)
    server.daemon_threads = True
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return f"http://127.0.0.1:{server.server_address[1]}/v1"


if __name__ == "__main__":
    print(start(int(sys.argv[1]) if len(sys.argv) > 1 else 0), "with the key sk-pretend")
    threading.Event().wait()
