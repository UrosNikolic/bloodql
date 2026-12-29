"""A pretend Snowflake SQL API v2, for tests without the network. It answers as the real one does where that matters.

    python3 tools/pretend_snowflake.py PORT FILE

It listens on 127.0.0.1:PORT over plain HTTP. FILE is a SQLite database that sits behind the simple statements.
The only way in is a bearer token, `snowflake-token`. Anything else, including Basic, gets 401. The user is reported as
`ANA`, the account as `ACCT`, and the database and schema are the ones in the request, or `SHOP` and `PUBLIC`.

What it understands:
- Any SQLite SELECT, INSERT, UPDATE, DELETE, CREATE, DROP or ALTER on FILE. `?` placeholders take the numbered
  bindings of the request (`FIXED` becomes an integer, `REAL` and `DECFLOAT` a float, the rest text). Queries using
  the current database or `PUBLIC.` in front of a name are trimmed to SQLite's shape, and `ilike` becomes `like`.
  Backslash-escaped quotes in a string become SQLite's doubled quotes.
- The functions `current_account()`, `current_user()`, `current_database()`, `current_schema()`,
  `current_warehouse()`, `current_role()` and `iff(a, b, c)`, so the form's test statement and catalog SQL work.
- `information_schema.schemata`, `.tables` and `.columns` for the current database and its `PUBLIC` schema, built
  from the SQLite file on each query. They also carry an `INFORMATION_SCHEMA` schema and one table, as the real one
  does. `DATA_TYPE` is the bare normalized name, such as `NUMBER`, `TEXT` or `FLOAT`, with `NUMERIC_PRECISION`,
  `NUMERIC_SCALE` and `CHARACTER_MAXIMUM_LENGTH` in columns of their own. Sizes and row counts are not filled in.
- A seeded set of tables when FILE is empty. `ORDERS` has 5 rows, `CUSTOMERS` 2, `BIG` 8, and the view
  `BIG_ORDERS` reads `ORDERS`.
- `select * from TYPES`, one row of every kind, values as classic JSON strings: columns `N` FIXED, `F` REAL,
  `S` TEXT, `B` BOOLEAN, `D` DATE, `T` TIME, `STAMP` TIMESTAMP_NTZ, `STAMP_LTZ` TIMESTAMP_LTZ, `STAMP_TZ`
  TIMESTAMP_TZ, `BYTES` BINARY, `NOTE` VARIANT and `NUL` a null. `select * from TYPES_V2` is a smaller row in
  jsonv2 with JSON numbers, a boolean and a null. `select * from TYPES_ODD` has a TIME past a day and a
  TIMESTAMP_TZ offset out of range, which stay as the text they came in as.
- Every successful POST answers 202 with a statement handle and status URL. The GET on that URL answers 200 with
  the result, or 202 while it is still running.
- `select 'wait'` answers 202 at once. The first GET on its handle is 202 too, and the second is 200 with one row.
- `select 'cancel'` answers 202 and stays in progress until POST on its handle's `/cancel` path. A GET after that
  answers 422 with code `000604` and sqlState `57014`.
- Results with more than three rows are split into partitions of three. The first sits in the result, and
  `GET /api/v2/statements/<handle>?partition=N` returns only `{"data": [...]}` for the rest, gzipped with
  `Content-Encoding: gzip`.
- INSERT, UPDATE and DELETE answer one row with a column named `number of rows inserted`, `updated` or `deleted`.
- A broken statement answers 422 with `SQL compilation error: error line 1 at position N` followed by a newline.
  A missing table or column points at its first letter counted from 0, so `select * from MISSING_TABLE` says position 14.
- `use ...` is accepted and does nothing, in case a statement reaches here.
"""
import gzip
import http.server
import json
import os
import re
import sqlite3
import sys
import threading
from datetime import date, datetime, timezone
from urllib.parse import parse_qs, unquote, urlsplit

USER = "ana"
TOKEN = "snowflake-token"
ACCOUNT = "ACCT"
PARTITION_ROWS = 3

if len(sys.argv) != 3:
    sys.exit("usage: pretend_snowflake.py PORT FILE")
port = int(sys.argv[1])
db_path = sys.argv[2]

lock = threading.Lock()
log_lock = threading.Lock()
context = {"database": "SHOP", "schema": "PUBLIC", "warehouse": "COMPUTE_WH", "role": "ACCOUNTADMIN"}


def seconds_text(dt):
    """Snowflake sends a timestamp as decimal seconds since the epoch, with nine places."""
    epoch = datetime(1970, 1, 1, tzinfo=timezone.utc)
    delta = dt - epoch
    whole = delta.days * 86400 + delta.seconds
    return f"{whole}.{delta.microseconds:06d}000"


DAY = str((date(2024, 2, 29) - date(1970, 1, 1)).days)
STAMP = seconds_text(datetime(2024, 2, 29, 12, 34, 56, 789000, tzinfo=timezone.utc))
assert DAY == "19782" and STAMP == "1709210096.789000000"


def field(name, kind, precision=None, scale=None, length=None):
    return {"name": name, "type": kind, "precision": precision, "scale": scale, "length": length, "nullable": True}


TYPES_COLUMNS = [
    field("N", "FIXED", 38, 0), field("F", "REAL"), field("S", "TEXT", 16777216, None, 16777216),
    field("B", "BOOLEAN"), field("D", "DATE"), field("T", "TIME"), field("STAMP", "TIMESTAMP_NTZ"),
    field("STAMP_LTZ", "TIMESTAMP_LTZ"), field("STAMP_TZ", "TIMESTAMP_TZ"), field("BYTES", "BINARY"),
    field("NOTE", "VARIANT"), field("NUL", "TEXT", 16777216, None, 16777216),
]
TYPES_ROW = [
    "42", "1.5", "hello", "true", DAY, "3661.5", STAMP, STAMP, STAMP + " 1440", "0aff", '{"a":1}', None,
]
TYPES_ODD_COLUMNS = [field("T", "TIME"), field("STAMP_TZ", "TIMESTAMP_TZ")]
TYPES_ODD_ROW = ["90000", STAMP + " 100"]
TYPES_V2_COLUMNS = [
    field("N", "FIXED", 38, 0), field("F", "REAL"), field("B", "BOOLEAN"),
    field("S", "TEXT", 16777216, None, 16777216), field("NUL", "TEXT", 16777216, None, 16777216),
]
TYPES_V2_ROW = [42, 1.25, True, "hello", None]

assert TYPES_COLUMNS[4]["type"] == "DATE" and TYPES_ROW[4] == "19782"


def make_functions(conn):
    conn.create_function("iff", 3, lambda cond, a, b: a if cond else b)
    conn.create_function("current_account", 0, lambda: ACCOUNT)
    conn.create_function("current_user", 0, lambda: USER.upper())
    conn.create_function("current_database", 0, lambda: context["database"])
    conn.create_function("current_schema", 0, lambda: context["schema"])
    conn.create_function("current_warehouse", 0, lambda: context["warehouse"])
    conn.create_function("current_role", 0, lambda: context["role"])


def open_db():
    conn = sqlite3.connect(db_path, isolation_level=None, check_same_thread=False)
    make_functions(conn)
    conn.execute("ATTACH ':memory:' AS information_schema")
    conn.execute("CREATE TABLE information_schema.schemata (catalog_name TEXT, schema_name TEXT, schema_owner TEXT)")
    conn.execute("CREATE TABLE information_schema.tables (table_catalog TEXT, table_schema TEXT, table_name TEXT, table_type TEXT, row_count INTEGER, created TEXT, last_altered TEXT, comment TEXT)")
    conn.execute("CREATE TABLE information_schema.columns (table_catalog TEXT, table_schema TEXT, table_name TEXT, column_name TEXT, ordinal_position INTEGER, column_default TEXT, is_nullable TEXT, data_type TEXT, CHARACTER_MAXIMUM_LENGTH INTEGER, NUMERIC_PRECISION INTEGER, NUMERIC_SCALE INTEGER, comment TEXT)")
    conn.execute("CREATE TABLE IF NOT EXISTS ORDERS (ID INTEGER PRIMARY KEY, CUSTOMER TEXT, TOTAL REAL)")
    if conn.execute("SELECT count(*) FROM ORDERS").fetchone()[0] == 0:
        conn.executemany("INSERT INTO ORDERS VALUES (?, ?, ?)", [
            (1, "ANA", 10.5), (2, "BO", 20.0), (3, "CY", 30.25), (4, "DI", 40.0), (5, "ED", 50.75),
        ])
    conn.execute("CREATE TABLE IF NOT EXISTS CUSTOMERS (ID INTEGER PRIMARY KEY, NAME TEXT, CITY TEXT)")
    if conn.execute("SELECT count(*) FROM CUSTOMERS").fetchone()[0] == 0:
        conn.executemany("INSERT INTO CUSTOMERS VALUES (?, ?, ?)", [(1, "Ana", "Oslo"), (2, "Bo", "Bergen")])
    conn.execute("CREATE TABLE IF NOT EXISTS BIG (ID INTEGER PRIMARY KEY, LABEL TEXT)")
    if conn.execute("SELECT count(*) FROM BIG").fetchone()[0] == 0:
        conn.executemany("INSERT INTO BIG VALUES (?, ?)", [(i, f"row {i}") for i in range(1, 9)])
    conn.execute("CREATE VIEW IF NOT EXISTS BIG_ORDERS AS SELECT ID, TOTAL FROM ORDERS WHERE TOTAL >= 20")
    return conn


db = open_db()


def snowflake_type(declared):
    """The normalized DATA_TYPE, with its size in the columns Snowflake keeps them in."""
    t = (declared or "").upper()
    if not t:
        return "TEXT", 16777216, None, None
    if "INT" in t:
        return "NUMBER", None, 38, 0
    if any(part in t for part in ("REAL", "FLOA", "DOUB")):
        return "FLOAT", None, None, None
    if "BLOB" in t:
        return "BINARY", None, None, None
    if any(part in t for part in ("TEXT", "CHAR", "CLOB")):
        return "TEXT", 16777216, None, None
    return t, None, None, None


def refresh_information_schema():
    """The catalog views of SQLite are filled from the file before each question about them."""
    for table in ("schemata", "tables", "columns"):
        db.execute(f"DELETE FROM information_schema.{table}")
    db.execute("INSERT INTO information_schema.schemata VALUES (?, ?, ?)", (context["database"], "PUBLIC", "ACCOUNTADMIN"))
    db.execute("INSERT INTO information_schema.schemata VALUES (?, ?, ?)", (context["database"], "INFORMATION_SCHEMA", "ACCOUNTADMIN"))
    db.execute("INSERT INTO information_schema.tables VALUES (?, ?, ?, ?, ?, ?, ?, ?)", (context["database"], "INFORMATION_SCHEMA", "TABLES", "VIEW", None, None, None, None))
    db.execute("INSERT INTO information_schema.columns VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)", (
        context["database"], "INFORMATION_SCHEMA", "TABLES", "TABLE_NAME", 1, None, "NO", "TEXT", 16777216, None, None, None,
    ))
    objects = db.execute("SELECT name, type FROM sqlite_master WHERE type IN ('table', 'view') AND name NOT LIKE 'sqlite_%' ORDER BY name").fetchall()
    for name, kind in objects:
        table_type = "VIEW" if kind == "view" else "BASE TABLE"
        db.execute("INSERT INTO information_schema.tables VALUES (?, ?, ?, ?, ?, ?, ?, ?)", (context["database"], "PUBLIC", name, table_type, None, None, None, None))
        quoted = name.replace('"', '""')
        for cid, column, declared, notnull, default, _pk in db.execute(f'PRAGMA table_info("{quoted}")').fetchall():
            data_type, length, precision, scale = snowflake_type(declared)
            db.execute("INSERT INTO information_schema.columns VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)", (
                context["database"], "PUBLIC", name, column, cid + 1, default, "NO" if notnull else "YES",
                data_type, length, precision, scale, None,
            ))


def unescape_snowflake(sql):
    """Snowflake lets a backslash escape a quote inside a string; SQLite wants that quote doubled."""
    out = []
    i = 0
    while i < len(sql):
        c = sql[i]
        if c != "'":
            out.append(c)
            i += 1
            continue
        out.append(c)
        i += 1
        while i < len(sql):
            if sql[i] == "\\" and i + 1 < len(sql) and sql[i + 1] == "'":
                out.append("''")
                i += 2
            elif sql[i] == "'":
                if i + 1 < len(sql) and sql[i + 1] == "'":
                    out.append("''")
                    i += 2
                else:
                    out.append("'")
                    i += 1
                    break
            else:
                out.append(sql[i])
                i += 1
    return "".join(out)


def strip_slash_comments(sql):
    """Snowflake starts a line comment with //, which SQLite does not know."""
    out = []
    i = 0
    while i < len(sql):
        c = sql[i]
        if c == "'" or c == '"':
            quote = c
            out.append(c)
            i += 1
            while i < len(sql):
                out.append(sql[i])
                if sql[i] == "\\" and quote == "'" and i + 1 < len(sql):
                    out.append(sql[i + 1])
                    i += 2
                    continue
                if sql[i] == quote:
                    if i + 1 < len(sql) and sql[i + 1] == quote:
                        out.append(sql[i + 1])
                        i += 2
                        continue
                    i += 1
                    break
                i += 1
            continue
        if c == "/" and i + 1 < len(sql) and sql[i + 1] == "/":
            while i < len(sql) and sql[i] not in "\r\n":
                i += 1
            continue
        out.append(c)
        i += 1
    return "".join(out)


def prepare_sql(sql, database):
    db_name = re.escape(database or "SHOP")
    out = strip_slash_comments(sql)
    out = re.sub(r'(?i)(?:"' + db_name + r'"|' + db_name + r')\.', '', out)
    out = re.sub(r'(?i)(?:"PUBLIC"|PUBLIC)\.', '', out)
    out = re.sub(r"(?i)\bilike\b", "like", out)
    return unescape_snowflake(out)


def bind_value(binding):
    value = binding.get("value")
    if value is None:
        return None
    kind = binding.get("type", "TEXT")
    if kind == "FIXED":
        return int(value)
    if kind in ("REAL", "DECFLOAT", "FLOAT"):
        return float(value)
    if kind == "BOOLEAN":
        return 1 if str(value).lower() in ("true", "1") else 0
    return str(value)


def json_cell(v):
    if v is None:
        return None
    if isinstance(v, bytes):
        return v.hex()
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, float):
        return repr(v)
    return str(v)


def jsonv2_cell(v):
    if v is None or isinstance(v, (bool, int, float, str)):
        return v
    if isinstance(v, bytes):
        return v.hex()
    return str(v)


def infer_type(values):
    present = [v for v in values if v is not None]
    if not present:
        return field("", "TEXT", 16777216, None, 16777216)
    if all(isinstance(v, int) and not isinstance(v, bool) for v in present):
        return field("", "FIXED", 38, 0)
    if all(isinstance(v, (int, float)) and not isinstance(v, bool) for v in present):
        return field("", "REAL")
    if all(isinstance(v, bytes) for v in present):
        return field("", "BINARY")
    return field("", "TEXT", 16777216, None, 16777216)


def chunks_of(data):
    if not data:
        return [[]]
    return [data[i:i + PARTITION_ROWS] for i in range(0, len(data), PARTITION_ROWS)]


def build_result(columns, rows, fmt="json"):
    cells = json_cell if fmt == "json" else jsonv2_cell
    data = [[cells(v) for v in row] for row in rows]
    chunks = chunks_of(data)
    return {
        "resultSetMetaData": {
            "numRows": len(data),
            "format": fmt,
            "rowType": columns,
            "partitionInfo": [{"rowCount": len(chunk)} for chunk in chunks],
        },
        "data": chunks[0],
        "code": "090001",
        "sqlState": "00000",
        "message": "Statement executed successfully.",
        "_chunks": chunks,
    }


def finish(handle, result):
    """Give the answer its handle and take the internal chunks out of the JSON."""
    chunks = result.pop("_chunks", None)
    result["statementHandle"] = handle
    result["statementStatusUrl"] = f"/api/v2/statements/{handle}"
    return result, chunks


class CompileError(Exception):
    def __init__(self, code, message, sql_state="42000"):
        super().__init__(message)
        self.code = code
        self.message = message
        self.sql_state = sql_state


def where_in(sql, name):
    at = sql.lower().find(name.lower())
    return at if at >= 0 else 0


def sqlite_error(sql, error):
    text = str(error)
    found = re.search(r"no such table: (\S+)", text)
    if found:
        name = found.group(1).split(".")[-1]
        return CompileError("002003", f"SQL compilation error: error line 1 at position {where_in(sql, name)}\nObject '{name.upper()}' does not exist or not authorized.")
    found = re.search(r"no such column: (\S+)", text)
    if found:
        name = found.group(1).split(".")[-1]
        return CompileError("002003", f"SQL compilation error: error line 1 at position {where_in(sql, name)}\nObject '{name.upper()}' does not exist or not authorized.")
    found = re.search(r'near "(.+?)": syntax error', text)
    if found:
        token = found.group(1)
        return CompileError("001003", f"SQL compilation error: syntax error line 1 at position {where_in(sql, token)} unexpected '{token}'.")
    if "incomplete input" in text.lower():
        return CompileError("001003", f"SQL compilation error: error line 1 at position {max(len(sql) - 1, 0)}\n{text}")
    return CompileError("001003", f"SQL compilation error: error line 1 at position 0\n{text}")


def empty_result():
    return build_result([], [], "json")


def execute_sql(statement, bindings, database):
    sql = statement.strip().rstrip(";")
    norm = re.sub(r"\s+", " ", sql).strip().lower()
    prepared = prepare_sql(sql, database)
    params = [bind_value(bindings[key]) for key in sorted(bindings, key=lambda k: int(k))] if bindings else []
    if "information_schema" in prepared.lower():
        refresh_information_schema()
    try:
        cur = db.execute(prepared, params)
        if cur.description is None:
            head = norm.split(" ", 1)[0] if norm else ""
            rows_affected = getattr(cur, "rowcount", -1)
            if head in ("insert", "update", "delete"):
                word = {"insert": "inserted", "update": "updated", "delete": "deleted"}[head]
                count = max(rows_affected, 0)
                return build_result([field(f"number of rows {word}", "FIXED", 38, 0)], [[count]])
            return empty_result()
        raw_rows = cur.fetchall()
        columns = []
        for i, desc in enumerate(cur.description):
            meta = infer_type([row[i] for row in raw_rows])
            meta["name"] = desc[0]
            columns.append(meta)
        return build_result(columns, raw_rows, "json")
    except sqlite3.Error as e:
        raise sqlite_error(sql, e)


def authored_result(norm):
    """The statements a test names for a path that SQLite cannot make."""
    if norm == "select 'wait'":
        return build_result([field("RESULT", "TEXT", 16777216, None, 16777216)], [["waited"]])
    if norm in ("select * from types", "select * from public.types"):
        return build_result(TYPES_COLUMNS, [TYPES_ROW], "json")
    if norm in ("select * from types_v2", "select * from public.types_v2"):
        return build_result(TYPES_V2_COLUMNS, [TYPES_V2_ROW], "jsonv2")
    if norm in ("select * from types_odd", "select * from public.types_odd"):
        return build_result(TYPES_ODD_COLUMNS, [TYPES_ODD_ROW], "json")
    return None


statements = {}
handles = 0
# The tunnel may start this server again on a new port after a stop, so what is still running is kept in a file.
state_path = db_path + ".statements"
try:
    with open(state_path) as saved:
        statements = json.load(saved)
except (OSError, ValueError):
    pass
handles = max((int(handle[-12:]) for handle in statements), default=0)


def remember():
    temp = state_path + ".new"
    with open(temp, "w") as out:
        json.dump(statements, out)
    os.replace(temp, state_path)


def new_handle():
    global handles
    handles += 1
    return f"01b00000-0000-0000-0000-{handles:012d}"


def status_body(handle):
    return {
        "code": "333334",
        "message": "Statement still executing.",
        "statementHandle": handle,
        "statementStatusUrl": f"/api/v2/statements/{handle}",
    }


def authorised(header):
    return bool(header) and header.startswith("Bearer ") and header[7:].strip() == TOKEN


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, fmt, *args):
        pass

    def record_request(self):
        with log_lock:
            with open(db_path + ".requests", "a") as log:
                log.write(f"{self.command} {self.path}\n")

    def send_body(self, code, data, encoding=None):
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        if encoding:
            self.send_header("Content-Encoding", encoding)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def send_json(self, code, payload):
        self.send_body(code, (json.dumps(payload) + "\n").encode())

    def refused(self):
        self.send_json(401, {"code": "390114", "message": "Invalid token was specified."})

    def read_body(self):
        length = int(self.headers.get("Content-Length", "0"))
        return self.rfile.read(length) if length else b""

    def doubled_header(self):
        # Snowflake's own server answers 400 when a header it reads arrives twice.
        for name in ("User-Agent", "Content-Type", "Authorization", "Accept"):
            if len(self.headers.get_all(name) or []) > 1:
                return name
        return ""

    def doubled(self):
        name = self.doubled_header()
        if not name:
            return False
        self.send_json(400, {"code": "000900", "message": "Bad Request"})
        return True

    def do_GET(self):
        self.record_request()
        if self.doubled():
            return
        if not authorised(self.headers.get("Authorization")):
            self.refused()
            return
        parts = urlsplit(self.path)
        path = parts.path
        if not path.startswith("/api/v2/statements/"):
            self.send_json(404, {"code": "390000", "message": "Not found."})
            return
        rest = path[len("/api/v2/statements/"):]
        if rest.endswith("/cancel"):
            self.send_json(404, {"code": "390000", "message": "Not found."})
            return
        handle = unquote(rest)
        query = parse_qs(parts.query)
        with lock:
            record = statements.get(handle)
            if record is None:
                self.send_json(404, {"code": "390201", "message": "Statement handle not found."})
                return
            if record["state"] == "cancelled":
                self.send_json(422, {"code": "000604", "message": "SQL execution canceled", "sqlState": "57014", "statementHandle": handle})
                return
            if record["state"] == "pending":
                if record["polls"] is not None:
                    if record["polls"] > 0:
                        record["polls"] -= 1
                        self.send_json(202, status_body(handle))
                        return
                    record["state"] = "done"
                else:
                    self.send_json(202, status_body(handle))
                    return
            if "partition" in query:
                try:
                    number = int(query["partition"][0])
                except ValueError:
                    number = -1
                chunks = record["chunks"]
                data = chunks[number] if 0 <= number < len(chunks) else []
                self.send_body(200, gzip.compress((json.dumps({"data": data}) + "\n").encode()), "gzip")
                return
            self.send_json(200, record["result"])

    def do_POST(self):
        self.record_request()
        raw = self.read_body()
        if self.doubled():
            return
        if not authorised(self.headers.get("Authorization")):
            self.refused()
            return
        parts = urlsplit(self.path)
        path = parts.path
        if path.startswith("/api/v2/statements/") and path.endswith("/cancel"):
            handle = unquote(path[len("/api/v2/statements/"):-len("/cancel")])
            with lock:
                record = statements.get(handle)
                if record is None:
                    self.send_json(404, {"code": "390201", "message": "Statement handle not found."})
                    return
                record["state"] = "cancelled"
                remember()
                with open(db_path + ".cancels", "a") as cancels:
                    cancels.write(".")
            self.send_json(200, {"code": "000604", "sqlState": "57014", "message": "SQL execution canceled"})
            return
        if path != "/api/v2/statements":
            self.send_json(404, {"code": "390000", "message": "Not found."})
            return
        if parse_qs(parts.query).get("async", [""])[0] != "true":
            self.send_json(400, {"code": "390100", "message": "async=true is required."})
            return
        try:
            body = json.loads(raw or b"{}")
            statement = body.get("statement", "")
            bindings = body.get("bindings") or {}
        except Exception:
            self.send_json(400, {"code": "390100", "message": "Malformed request."})
            return
        database = body.get("database") or "SHOP"
        schema = body.get("schema") or "PUBLIC"
        norm = re.sub(r"\s+", " ", statement.strip().rstrip(";")).strip().lower()
        with lock:
            context["database"] = database
            context["schema"] = schema
            context["warehouse"] = body.get("warehouse") or "COMPUTE_WH"
            context["role"] = body.get("role") or "ACCOUNTADMIN"
            handle = new_handle()
            if not norm:
                error = CompileError("1001", "SQL compilation error: error line 1 at position 0\nEmpty SQL statement.")
                self.send_json(422, {"code": error.code, "message": error.message, "sqlState": error.sql_state, "statementHandle": handle})
                return
            if norm == "select 'cancel'":
                statements[handle] = {"state": "pending", "polls": None, "result": None, "chunks": None}
                remember()
                self.send_json(202, status_body(handle))
                return
            authored = authored_result(norm)
            if authored is not None:
                result, chunks = finish(handle, authored)
                if norm == "select 'wait'":
                    statements[handle] = {"state": "pending", "polls": 1, "result": result, "chunks": chunks}
                    remember()
                    self.send_json(202, status_body(handle))
                    return
                statements[handle] = {"state": "done", "polls": None, "result": result, "chunks": chunks}
                self.send_json(202, status_body(handle))
                return
            if norm.startswith("use "):
                result, chunks = finish(handle, empty_result())
                statements[handle] = {"state": "done", "polls": None, "result": result, "chunks": chunks}
                self.send_json(202, status_body(handle))
                return
            try:
                answer = execute_sql(statement, bindings, database)
            except CompileError as error:
                self.send_json(422, {"code": error.code, "message": error.message, "sqlState": error.sql_state, "statementHandle": handle})
                return
            result, chunks = finish(handle, answer)
            statements[handle] = {"state": "done", "polls": None, "result": result, "chunks": chunks}
            self.send_json(202, status_body(handle))


http.server.ThreadingHTTPServer(("127.0.0.1", port), Handler).serve_forever()
