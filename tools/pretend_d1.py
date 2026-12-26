"""A pretend Cloudflare D1, for tests without the network. It answers as the real one does, also where that is a nuisance.
`tools/d1.py` runs the same questions against both and tells where they differ.

    python3 tools/pretend_d1.py PORT FILE

With BLOODQL_D1_REAL=account/database it hands every question on to that database instead, so the tests of the app run
against the real one without a change. See `real_d1.py`.
"""
import http.server
import json
import math
import os
import re
import sqlite3
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import real_d1

port = int(sys.argv[1])
db_path = sys.argv[2]
real = real_d1.Real(os.environ["BLOODQL_D1_REAL"], db_path) if os.environ.get("BLOODQL_D1_REAL") else None
lock = threading.Lock()
in_internal_tx = False

ALLOWED_PRAGMAS = {
    "table_list", "table_info", "table_xinfo", "foreign_key_list", "foreign_key_check",
    "index_list", "index_info", "index_xinfo", "data_version", "page_size", "encoding",
    "foreign_keys", "defer_foreign_keys", "legacy_alter_table", "case_sensitive_like",
    "ignore_check_constraints", "recursive_triggers", "reverse_unordered_selects",
    "quick_check", "optimize",
}
ABOUT_ONE = {"table_info", "table_xinfo", "index_list", "index_info", "index_xinfo", "foreign_key_list"}
BLOCKED_FUNCS = {
    "sqlite_version", "sqlite_source_id", "sqlite_compileoption_used",
    "sqlite_compileoption_get", "sqlite_offset",
}

def open_db():
    conn = sqlite3.connect(db_path, isolation_level=None, check_same_thread=False)
    conn.execute("PRAGMA foreign_keys = ON")
    conn.execute("CREATE TABLE IF NOT EXISTS _cf_KV (key TEXT PRIMARY KEY, value BLOB)")
    conn.setlimit(sqlite3.SQLITE_LIMIT_COMPOUND_SELECT, 5)
    conn.setlimit(sqlite3.SQLITE_LIMIT_VARIABLE_NUMBER, 100)
    conn.setlimit(sqlite3.SQLITE_LIMIT_SQL_LENGTH, 100000)
    conn.setlimit(sqlite3.SQLITE_LIMIT_ATTACHED, 0)
    def auth(action, arg1, arg2, dbname, source):
        if action == sqlite3.SQLITE_FUNCTION and arg2 and arg2.lower() in BLOCKED_FUNCS:
            return sqlite3.SQLITE_DENY
        if action == sqlite3.SQLITE_PRAGMA:
            if not arg1 or arg1.lower() not in ALLOWED_PRAGMAS:
                return sqlite3.SQLITE_DENY
            # Asking about nothing is refused, and so is asking about what belongs to Cloudflare.
            if arg1.lower() in ABOUT_ONE and (arg2 is None or arg2.lower().startswith("_cf_")):
                return sqlite3.SQLITE_DENY
        if action == sqlite3.SQLITE_TRANSACTION and not in_internal_tx:
            return sqlite3.SQLITE_DENY
        if action in (sqlite3.SQLITE_ATTACH, sqlite3.SQLITE_DETACH):
            return sqlite3.SQLITE_DENY
        if arg1 and arg1.lower() == "dbstat":
            return sqlite3.SQLITE_DENY
        if arg1 and arg1.lower().startswith("_cf_"):
            return sqlite3.SQLITE_DENY
        return sqlite3.SQLITE_OK
    conn.set_authorizer(auth)
    return conn

db = open_db()

def js_value(v):
    if isinstance(v, (list, dict)):
        raise ValueError("D1_TYPE_ERROR: unsupported array or object parameter")
    if isinstance(v, bool):
        return int(v)
    if isinstance(v, int) and (v > 9007199254740991 or v < -9007199254740991):
        return int(float(v))
    if isinstance(v, float) and not math.isfinite(v):
        raise ValueError("D1_TYPE_ERROR: non-finite number")
    return v

def encode_cell(v):
    """Answers go through JavaScript, which rounds large whole numbers, writes 1.0 as 1 and has no infinity."""
    if isinstance(v, bytes):
        return list(v)
    if isinstance(v, int) and abs(v) > 9007199254740991:
        return int(float(v))
    if isinstance(v, float):
        return None if not math.isfinite(v) else int(v) if v.is_integer() and abs(v) < 1e21 else v
    return v


NO_TRANSACTION = "To execute a transaction, please use the state.storage.transaction() or state.storage.transactionSync() APIs instead of the SQL BEGIN TRANSACTION or SAVEPOINT statements. The JavaScript API is safer because it will automatically roll back on exceptions, and because it interacts correctly with Durable Objects' automatic atomic write coalescing."


def said(error):
    """The words of an error, with the names from inside of SQLite that the real one puts behind them."""
    text, name = str(error), getattr(error, "sqlite_errorname", None)
    if not name:
        return text
    if name.startswith("SQLITE_CONSTRAINT"):
        return f"{text}: SQLITE_CONSTRAINT (extended: {name})"
    if "syntax error" in text or "to use function" in text:
        text += " at offset 0"
    return f"{text}: {name}"

class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    def log_message(self, fmt, *args):
        pass
    def send_json(self, code, payload, chunked=False):
        # Trailing newline mirrors real proxies/gateways and exercises JSON root trimming.
        data = (json.dumps(payload) + "\n").encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        if chunked:
            self.send_header("Transfer-Encoding", "chunked")
            self.end_headers()
            mid = max(1, len(data) // 2)
            for part in (data[:mid], data[mid:]):
                if part:
                    self.wfile.write(f"{len(part):x}\r\n".encode() + part + b"\r\n")
            trailer = b"X-Long-Trailer: " + (b"t" * 320) + b"\r\n"
            self.wfile.write(b"0\r\n" + trailer + b"\r\n")
        else:
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)
    def do_GET(self):
        # What a database is called.
        self.send_json(200, {"success": True, "errors": [], "messages": [], "result": {"name": "pretend-test"}})
    def do_POST(self):
        global in_internal_tx
        n = int(self.headers.get("Content-Length", "0"))
        raw = self.rfile.read(n)
        with open(db_path + ".trips", "a") as trips:
            trips.write(".")
        if self.headers.get("Authorization") != "Bearer d1-test-token":
            self.send_json(401, {"success": False, "errors": [{"code": 10000, "message": "Authentication error"}], "messages": [], "result": []})
            return
        # /client/v4/accounts/<acc>/d1/database/<db>/raw -> 8 segments
        parts = self.path.strip("/").split("/")
        if len(parts) != 8 or parts[:3] != ["client", "v4", "accounts"] or parts[4:6] != ["d1", "database"] or parts[7] != "raw":
            self.send_json(404, {"success": False, "errors": [{"code": 7404, "message": "not found"}], "messages": [], "result": []})
            return
        db_id = parts[6]
        if db_id == "missing":
            self.send_json(404, {"success": False, "errors": [{"code": 7404, "message": "Database not found"}], "messages": [], "result": []})
            return
        if db_id == "redirect":
            self.send_response(302)
            self.send_header("Location", "https://evil.example/raw")
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        if db_id == "too-large":
            self.send_response(413)
            self.send_header("Content-Length", "9")
            self.end_headers()
            self.wfile.write(b"too large")
            return
        if db_id == "busy":
            self.send_response(429)
            self.send_header("Content-Length", "4")
            self.end_headers()
            self.wfile.write(b"busy")
            return
        if db_id == "down":
            self.send_response(500)
            self.send_header("Content-Type", "text/html")
            self.send_header("Content-Length", "11")
            self.end_headers()
            self.wfile.write(b"server down")
            return
        body = json.loads(raw)
        is_batch = "batch" in body
        items = body["batch"] if is_batch else [body]
        if db_id == "slow" and any("slow_wait" in it.get("sql", "") for it in items):
            time.sleep(3.0)
        if db_id == "slow_drop" and any("drop table" in it.get("sql", "").lower() for it in items):
            time.sleep(0.15)
        if db_id == "slow_make" and any("create table" in it.get("sql", "").lower() for it in items):
            time.sleep(0.4)
        if db_id == "slow_drop" and any("insert into" in it.get("sql", "").lower() for it in items):
            time.sleep(0.35)
        chunked = db_id == "chunked"
        err_status = 500 if db_id == "err500" else 400
        if real and b"900000000" in raw:
            # Counting this far is only there to take long, and would use up what an account may read in a day.
            time.sleep(3.0)
            self.send_json(400, {"success": False, "errors": [{"code": 7500, "message": "interrupted: SQLITE_INTERRUPT"}], "messages": [], "result": []})
            return
        if real:
            code, answer = real.ask(raw)
            self.send_json(err_status if code == 400 else code, answer, chunked=chunked)
            return
        with lock:
            results = []
            try:
                if is_batch:
                    in_internal_tx = True
                    db.execute("BEGIN")
                    in_internal_tx = False
                for item in items:
                    sql = item["sql"]
                    params = [js_value(v) for v in item.get("params", [])]
                    if len(params) > 100 or len(sql.encode()) > 100000:
                        raise ValueError("D1 limit exceeded")
                    if re.match(r"\s*(begin|commit|end|rollback|savepoint|release)\b", sql, re.I):
                        raise ValueError(NO_TRANSACTION)
                    before = db.total_changes
                    cur = db.execute(sql, params)
                    cols = [d[0] for d in cur.description] if cur.description else []
                    rows = [[encode_cell(c) for c in row] for row in cur.fetchall()]
                    changes = db.total_changes - before
                    results.append({"success": True, "meta": {"changes": changes, "duration": 0.1, "rows_written": changes, "rows_read": len(rows)}, "results": {"columns": cols, "rows": rows}})
                if is_batch:
                    in_internal_tx = True
                    db.execute("COMMIT")
                    in_internal_tx = False
                self.send_json(200, {"success": True, "errors": [], "messages": [], "result": results}, chunked=chunked)
            except Exception as e:
                if db.in_transaction:
                    in_internal_tx = True
                    db.execute("ROLLBACK")
                    in_internal_tx = False
                self.send_json(err_status, {"success": False, "errors": [{"code": 7500, "message": said(e)}], "messages": [], "result": []})

http.server.ThreadingHTTPServer(("127.0.0.1", port), Handler).serve_forever()
