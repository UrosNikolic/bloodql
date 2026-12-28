"""Runs statements through the real engine: driver.py "sql" … and -w to write. `tools/convex.py` says where."""

import ctypes, os, struct, sys, time, urllib.parse

# The address, the key and the library come from the one who runs this.
URL, KEY = os.environ["BLOODQL_CONVEX"], os.environ["BLOODQL_CONVEX_KEY"]
PLACE = urllib.parse.urlsplit(URL)
WHERE = "cloud" if PLACE.scheme == "https" else "local"
L = ctypes.CDLL(os.environ["BLOODQL_ENGINES"])
u64, u32, i64 = ctypes.c_uint64, ctypes.c_uint32, ctypes.c_int64
for n, r, a in (
    ("bql_open", u64, [u32] + [ctypes.c_char_p, ctypes.c_size_t] * 5),
    ("bql_run", u32, [u64, u64, u32, u64, u32, ctypes.c_char_p, ctypes.c_size_t]),
    ("bql_load", u32, [u64, u64, u32, ctypes.c_char_p, ctypes.c_size_t]),
    (
        "bql_run_to",
        u32,
        [u64, u64, ctypes.c_char_p, ctypes.c_size_t, u32, u32]
        + [ctypes.c_char_p, ctypes.c_size_t] * 2
        + [ctypes.c_void_p, ctypes.c_size_t, u32, ctypes.c_char_p, ctypes.c_size_t],
    ),
    (
        "bql_write",
        u32,
        [u64, u64, u32, u32] + [ctypes.c_char_p, ctypes.c_size_t] * 2 + [ctypes.c_void_p, ctypes.c_size_t] * 2 + [u32, ctypes.c_char_p, ctypes.c_size_t],
    ),
    ("bql_take", u64, []),
    ("bql_wait", None, [u32]),
    ("bql_free", None, [u64]),
    ("bql_number", u64, [u64, u32]),
    ("bql_text", i64, [u64, u32, ctypes.c_char_p, ctypes.c_size_t]),
    ("bql_column_text", i64, [u64, u32, u32, ctypes.c_char_p, ctypes.c_size_t]),
    ("bql_cell", i64, [u64, u64, u32, ctypes.c_char_p, ctypes.c_size_t]),
    ("bql_close", None, [u64]),
    ("bql_cancel", None, [u64, u64]),
    ("bql_listen", None, [u64, u32]),
    ("bql_said", i64, [u64, ctypes.c_char_p, ctypes.c_size_t]),
    ("bql_hide", None, [u64, u32, ctypes.c_char_p, ctypes.c_size_t]),
):
    f = getattr(L, n)
    f.restype = r
    f.argtypes = a
READ, WHOLE, EACH, TRIAL, HEAR = 1, 2, 8, 32, 256


class Answer:
    pass


def text(f, *a):
    n = f(*a, None, 0)
    if n < 0:
        return None
    b = ctypes.create_string_buffer(n + 1)
    f(*a, b, n)
    return b.raw[:n].decode("utf-8", "replace")


class Db:
    def __init__(s, port=0):
        port = port or PLACE.port or (443 if WHERE == "cloud" else 80)
        t, k = f"host='{PLACE.hostname}' port='{port}' sslmode='{'verify-full' if WHERE == 'cloud' else 'disable'}'", KEY
        t, k = t.encode(), k.encode()
        s.id = L.bql_open(13, t, len(t), k, len(k), b"", 0, b"", 0, b"", 0)
        s.n = 0

    @staticmethod
    def block(many):
        b = b""
        for q, p, e in many:
            q = q.encode()
            b += struct.pack("<I", len(q)) + q + b"\0" + struct.pack("<iI", e, len(p))
            for v in p:
                if v is None:
                    b += struct.pack("<i", -1)
                else:
                    v = str(v).encode()
                    b += struct.pack("<i", len(v)) + v + b"\0"
        return b

    def bring(s, path, table, columns, names=None, new=False, skip=False, form=None, most=60):
        """Puts a file into a table. `columns` has the place in the file, the field, its type and maybe the order of its dates."""
        s.n += 1
        form = form if form is not None else {"csv": 0, "tsv": 1, "json": 2, "jsonl": 3}[path.rsplit(".", 1)[1]]
        quoted = '"' + table.replace('"', '""') + '"'
        to = [x for at, field, kind, *order in columns for x in (at, '"' + field + '"', field, kind, order[0] if order else 0, 0)]
        b = s.block(
            [
                (f"create table {quoted}" if new else "", (), -1),
                (f"drop table if exists {quoted}" if new else "", (), -1),
                (quoted, to, -1),
                (path, [form, 44 if form == 0 else 9, 0, 0, 0, "", int(skip), *(names or [])], -1),
            ]
        )
        assert L.bql_load(s.id, s.n, 4, b, len(b))
        return s.take(most)

    def save(s, sql, path, form, table="", shown=False):
        """Writes the rows of a statement to a file. `shown` takes them from the answer that the window has already."""
        path, table, apart = path.encode(), table.encode(), 44 if form == 0 else 0
        if shown:
            s.send(sql, rows=100000)
            h = s.answer()
            s.n += 1
            assert L.bql_write(h, s.n, form, 1, path, len(path), table, len(table), None, 0, None, 0, apart, b"", 0)
            a = s.take()
            L.bql_free(h)
            return a
        b = s.block([(sql, (), -1)])
        s.n += 1
        assert L.bql_run_to(s.id, s.n, b, len(b), form, 1, path, len(path), table, len(table), None, 0, apart, b"", 0)
        return s.take()

    def send(s, sql, params=(), flags=READ, rows=1000, expected=-1):
        many = [(sql, params, expected)] if isinstance(sql, str) else sql
        b = s.block(many)
        s.n += 1
        assert L.bql_run(s.id, s.n, flags, rows, len(many), b, len(b))
        return s.n

    def take(s, most=60):
        return s.read(s.answer(most))

    @staticmethod
    def answer(most=60):
        end = time.time() + most
        while time.time() < end:
            h = L.bql_take()
            if h:
                return h
            L.bql_wait(200)
        raise Exception("no answer")

    def read(s, h):
        a = Answer()
        n = lambda w: L.bql_number(h, w)
        a.status, a.affected, a.ms, a.more_rows, a.failed_at, a.more = n(2), n(5), n(6) / 1000, bool(n(7)), n(8), n(11)
        a.looked, a.sifted = n(15), bool(n(16))
        a.error, a.code, a.hint = (text(L.bql_text, h, i) or None for i in range(3))
        c = n(3)
        a.names = [text(L.bql_column_text, h, i, 0) for i in range(c)]
        a.types = [text(L.bql_column_text, h, i, 1) for i in range(c)]
        a.rows = [[text(L.bql_cell, h, y, x) for x in range(c)] for y in range(n(4))]
        L.bql_free(h)
        return a

    def run(s, sql, params=(), flags=READ, rows=1000, expected=-1):
        s.send(sql, params, flags, rows, expected)
        return s.take()

    def close(s):
        L.bql_close(s.id)


def show(a, most=12, wide=30):
    if a.error:
        print(f"  ERROR {a.status} [{a.code}] {a.error}" + (f"\n  hint: {a.hint[:300]}" if a.hint else ""))
        return
    print("  " + " | ".join(f"{n}:{t}" for n, t in zip(a.names, a.types)))
    for r in a.rows[:most]:
        print("  " + " | ".join("∅" if v is None else v[:wide] for v in r))
    print(f"  {len(a.rows)} rows{'+' if a.more_rows else ''}, {a.affected} affected, {a.ms:.1f} ms, {a.looked} read{", without an index" if a.sifted else ""}")


if __name__ == "__main__":
    d = Db()
    w = 0 if "-w" in sys.argv else READ
    for q in sys.argv[1:]:
        if q != "-w":
            print("»", q)
            show(d.run(q, flags=w))
    d.close()
