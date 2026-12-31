# Runs on the computer that a SQLite file is on, sent there over ssh and never saved there. It hands each call to the
# SQLite of that computer, so the locks are real and other programs that have the file open are respected.
# When the line breaks, what was not committed is taken back and the file is let go.
import ctypes as C
import ctypes.util
import os
import queue
import struct
import sys
import tempfile
import threading
import time

OK, BUSY, LOCKED, CANTOPEN, ROW, DONE, MOVED = 0, 5, 6, 14, 100, 101, 1032
KEEP = C.c_void_p(-1)
# Nothing was heard for this long, although a word comes every ten seconds.
SILENCE = 60


def library():
    tries = []
    try:
        import _sqlite3
        tries.append(getattr(_sqlite3, "__file__", None))
    except ImportError:
        pass
    tries += [ctypes.util.find_library("sqlite3"), "libsqlite3.so.0", "libsqlite3.dylib", "/usr/lib/libsqlite3.dylib"]
    for name in tries:
        try:
            lib = C.CDLL(name) if name else None
            if lib is not None and lib.sqlite3_open_v2:
                return lib
        except (OSError, AttributeError):
            pass
    return None


P, I, L, S = C.c_void_p, C.c_int, C.c_int64, C.c_char_p
CALLS = {
    "open_v2": (I, S, C.POINTER(P), I, S), "close_v2": (I, P), "exec": (I, P, S, P, P, P), "errmsg": (S, P), "errcode": (I, P), "libversion_number": (I,),
    "extended_errcode": (I, P), "error_offset": (I, P), "busy_timeout": (I, P, I), "get_autocommit": (I, P), "total_changes": (I, P),
    "total_changes64": (L, P), "interrupt": (None, P), "limit": (I, P, I, I), "prepare_v2": (I, P, P, I, C.POINTER(P), C.POINTER(P)),
    "finalize": (I, P), "reset": (I, P), "step": (I, P), "stmt_readonly": (I, P), "column_count": (I, P), "column_name": (S, P, I),
    "column_decltype": (S, P, I), "column_table_name": (S, P, I), "column_origin_name": (S, P, I), "column_type": (I, P, I),
    "column_int64": (L, P, I), "column_double": (C.c_double, P, I), "column_text": (P, P, I), "column_blob": (P, P, I),
    "column_bytes": (I, P, I), "bind_parameter_count": (I, P), "bind_parameter_name": (S, P, I), "bind_null": (I, P, I),
    "bind_int64": (I, P, I, L), "bind_double": (I, P, I, C.c_double), "bind_text": (I, P, I, S, I, P), "bind_blob": (I, P, I, S, I, P),
    "backup_init": (P, P, S, P, S), "backup_step": (I, P, I), "backup_finish": (I, P), "backup_remaining": (I, P), "backup_pagecount": (I, P),
}


class Lite:
    """What this computer's SQLite can do. Older ones lack a few calls, which are None then."""

    def __init__(self, lib):
        for name, (gives, *takes) in CALLS.items():
            call = getattr(lib, "sqlite3_" + name, None)
            if call is not None:
                call.restype, call.argtypes = gives, takes
            setattr(self, name, call)


# SQLite tells what a file holds in this way only since 3.37. For an older one this stands in, on this connection alone
# and never in the file. A table without row ids is one whose main key has no row id behind it.
TABLES = b"""create temp view pragma_table_list as select 'main' as schema, m.name as name, case when m.type = 'view' then 'view'
when m.sql like 'create virtual%' then 'virtual' when exists (select 1 from main.sqlite_master v where v.type = 'table'
and v.sql like 'create virtual%' and substr(m.name, 1, length(v.name) + 1) = v.name || '_' and substr(m.name, length(v.name) + 2) in ('content', 'segments',
'segdir', 'docsize', 'stat', 'data', 'idx', 'config', 'node', 'rowid', 'parent')) then 'shadow' else 'table' end as type, null as ncol,
exists (select 1 from pragma_index_list(m.name) l where l.origin = 'pk' and not exists (select 1 from pragma_index_xinfo(l.name) where cid = -1)) as wr,
0 as strict from main.sqlite_master m where m.type in ('table', 'view')"""

out = sys.stdout.buffer
mouth = threading.Lock()
files = set()
# The databases that this made, which are the only ones it ever takes away.
made = set()


def say(seat, data):
    with mouth:
        out.write(struct.pack("<II", len(data), seat) + data)
        out.flush()


def text(s):
    s = s or b""
    return struct.pack("<I", len(s)) + s


class Reader:
    def __init__(self, data):
        self.data, self.at = data, 0

    def take(self, form):
        got = struct.unpack_from("<" + form, self.data, self.at)
        self.at += struct.calcsize("<" + form)
        return got[0] if len(got) == 1 else got

    def bytes(self):
        n = self.take("I")
        self.at += n
        return self.data[self.at - n:self.at]

    def value(self):
        kind = self.take("B")
        return (kind, self.take("q") if kind == 1 else self.take("d") if kind == 2 else self.bytes() if kind > 2 else None)


class Seat(threading.Thread):
    """One open database, with a thread of its own as SQLite wants it."""

    def __init__(self, number):
        super().__init__(daemon=True)
        self.number, self.todo, self.db, self.stmts, self.lock = number, queue.Queue(), P(), {}, threading.Lock()
        self.sent = None

    def run(self):
        while True:
            data = self.todo.get()
            if data is None:
                break
            r = Reader(data)
            op = chr(r.take("B"))
            try:
                answer = getattr(self, "do_" + op)(r)
            except (OSError, MemoryError) as e:
                answer = self.state(1, str(e.strerror or e) if isinstance(e, OSError) else "There is not enough memory on that computer.")
            if answer is not None:
                say(self.number, answer)
        self.close()

    def stop(self):
        with self.lock:
            if self.db:
                lite.interrupt(self.db)

    def close(self):
        self.drop()
        for stmt in self.stmts.values():
            lite.finalize(stmt)
        self.stmts = {}
        with self.lock:
            if self.db:
                if not lite.get_autocommit(self.db):
                    lite.exec(self.db, b"ROLLBACK", None, None, None)
                lite.close_v2(self.db)
                self.db = P()

    def drop(self):
        if self.sent:
            handle, path = self.sent
            handle.close()
            for one in (path, path + "-journal", path + "-wal", path + "-shm"):
                try:
                    os.unlink(one)
                except OSError:
                    pass
            files.discard(path)
            self.sent = None

    def state(self, rc, why=None):
        db, extended, offset, free, changes = self.db, rc, -1, 1, 0
        if db:
            if rc not in (OK, ROW, DONE) and why is None:
                why = lite.errmsg(db)
                extended = lite.extended_errcode(db)
                if lite.error_offset:
                    offset = lite.error_offset(db)
            free = lite.get_autocommit(db)
            changes = lite.total_changes64(db) if lite.total_changes64 else lite.total_changes(db)
        if isinstance(why, str):
            why = why.encode()
        return struct.pack("<iiiBq", rc, extended, offset, 1 if free else 0, changes) + text(why)

    def do_O(self, r):
        path, make = r.bytes(), r.take("B")
        if not path.startswith(b"file:"):
            path = os.path.expanduser(path)
            if not make and not os.path.exists(path):
                return self.state(CANTOPEN, b"There is no file at " + path + b" on that computer.")
            if os.path.isdir(path):
                return self.state(CANTOPEN, b"This is a folder and not a file.")
            if os.path.exists(path) and not os.access(path, os.R_OK):
                return self.state(CANTOPEN, b"You may not read this file on that computer.")
        db = P()
        rc = lite.open_v2(path, C.byref(db), 2 | 0x8000 | 0x40 | (4 if make else 0), None)
        with self.lock:
            self.db = db
        self.place = None if path.startswith(b"file:") else (path, self.which(path))
        if rc == OK:
            lite.busy_timeout(db, 5000)
            rc = lite.exec(db, b"SELECT count(*) FROM sqlite_master", None, None, None)
            if rc == OK and lite.libversion_number() < 3037000:
                lite.exec(db, TABLES, None, None, None)
        said = self.state(rc)
        if rc != OK:
            self.close()
        return said

    def which(self, path):
        try:
            there = os.stat(path)
            return there.st_dev, there.st_ino
        except OSError:
            return None

    # Another file is at the path now, or none. SQLite would go on with the old one.
    def moved(self):
        if self.place and self.which(self.place[0]) != self.place[1]:
            return self.state(MOVED, b"The file was moved, deleted or replaced since it was opened, so nothing was saved.")

    def do_E(self, r):
        sql = r.bytes()
        return sql != b"ROLLBACK" and self.moved() or self.state(lite.exec(self.db, sql, None, None, None))

    # The same without an answer.
    def do_e(self, r):
        lite.exec(self.db, r.bytes(), None, None, None)

    def do_l(self, r):
        lite.limit(self.db, 7, r.take("i"))

    def do_P(self, r):
        number, sql = r.take("I"), r.bytes()
        gone = self.moved()
        if gone:
            return gone + struct.pack("<IBBII", 0, 0, 1, 0, 0)
        whole = C.create_string_buffer(sql)
        start = C.addressof(whole)
        stmt, rest = P(), P()
        rc = lite.prepare_v2(self.db, start, -1, C.byref(stmt), C.byref(rest))
        said = self.state(rc)
        told = (rest.value or start) - start
        if rc != OK or not stmt:
            return said + struct.pack("<IBBII", told, 0, 1, 0, 0)
        self.stmts[number] = stmt
        params, columns = lite.bind_parameter_count(stmt), lite.column_count(stmt)
        parts = [said, struct.pack("<IBBII", told, 1, 1 if lite.stmt_readonly(stmt) else 0, params, columns)]
        for i in range(params):
            parts.append(text(lite.bind_parameter_name(stmt, i + 1)))
        for i in range(columns):
            for call in (lite.column_name, lite.column_decltype, lite.column_table_name, lite.column_origin_name):
                parts.append(text(call(stmt, i) if call else None))
        return b"".join(parts)

    def bind(self, stmt, i, one):
        kind, v = one
        if kind == 0:
            lite.bind_null(stmt, i)
        elif kind == 1:
            lite.bind_int64(stmt, i, v)
        elif kind == 2:
            lite.bind_double(stmt, i, v)
        elif kind == 3:
            lite.bind_text(stmt, i, v, len(v), KEEP)
        else:
            lite.bind_blob(stmt, i, v, len(v), KEEP)

    # Up to so many rows, or about a megabyte of them. What was bound stays bound.
    def do_S(self, r):
        number, most, fresh = r.take("IIB")
        stmt = self.stmts[number]
        if fresh:
            for i in range(r.take("I")):
                self.bind(stmt, i + 1, r.value())
        parts, size, rows = [], 0, 0
        columns = range(lite.column_count(stmt))
        kind_of, whole, real, words, blob, many, pack, at = lite.column_type, lite.column_int64, lite.column_double, lite.column_text, lite.column_blob, lite.column_bytes, struct.pack, C.string_at
        while True:
            rc = lite.step(stmt)
            if rc != ROW:
                break
            for i in columns:
                kind = kind_of(stmt, i)
                if kind == 1:
                    one = pack("<Bq", 1, whole(stmt, i))
                elif kind == 2:
                    one = pack("<Bd", 2, real(stmt, i))
                elif kind == 5:
                    one = b"\0"
                else:
                    p = words(stmt, i) if kind == 3 else blob(stmt, i)
                    n = many(stmt, i)
                    one = pack("<BI", kind, n) + (at(p, n) if n else b"") + b"\0"
                parts.append(one)
                size += len(one)
            rows += 1
            if rows >= most or size > 1000000:
                break
        said = self.state(rc)
        return said + struct.pack("<I", rows) + b"".join(parts)

    def do_R(self, r):
        lite.reset(self.stmts[r.take("I")])

    def do_F(self, r):
        stmt = self.stmts.pop(r.take("I"), None)
        if stmt:
            lite.finalize(stmt)

    # Many rows of a file. Each is put in, or changes the one that is there, until one of them is refused.
    def do_M(self, r):
        put, known, change, wide, rows = r.take("IIIII")
        keys = [r.take("B") for _ in range(wide)]
        put, known, change = self.stmts.get(put), self.stmts.get(known), self.stmts.get(change)
        fresh = 0
        for y in range(rows):
            row = [r.value() for _ in range(wide)]
            stmt, there = put, False
            if known:
                for i in range(wide):
                    if keys[i]:
                        self.bind(known, i + 1, row[i])
                there = lite.step(known) == ROW
                lite.reset(known)
                if there:
                    stmt = change
                if not stmt:
                    continue
            for i in range(wide):
                self.bind(stmt, i + 1, row[i])
            rc = lite.step(stmt)
            if rc != DONE:
                said = self.state(rc)
                lite.reset(stmt)
                return said + struct.pack("<IQ", y, fresh)
            lite.reset(stmt)
            if known and not there:
                fresh += 1
        return self.state(OK) + struct.pack("<IQ", rows, fresh)

    # Many statements of a script, one after another, until one of them fails.
    def do_Q(self, r):
        self.halt = False
        count = r.take("I")
        for i in range(count):
            rc = lite.exec(self.db, r.bytes(), None, None, None)
            if rc == OK and self.halt:
                return self.state(9, "Stopped.") + struct.pack("<I", i + 1)
            if rc != OK:
                return self.state(rc) + struct.pack("<I", i)
        return self.state(OK) + struct.pack("<I", count)

    # A copy of the whole database for a backup, in a file only this person can read. A few pages at a time, so others can
    # go on writing and the window can say how far it is.
    def do_B(self, r):
        self.drop()
        handle, path = tempfile.mkstemp(prefix="bloodql-copy-")
        files.add(path)
        self.sent = (os.fdopen(handle, "r+b"), path)
        return self.state(OK)

    # What was there before a backup came back stays beside it, under a name that is free.
    def do_K(self, r):
        self.halt = False
        base = os.path.expanduser(r.bytes()) + b".before"
        path, n = base, 2
        while True:
            try:
                os.close(os.open(path, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600))
                break
            except FileExistsError:
                path, n = base + str(n).encode(), n + 1
        said = self.copy(False, path)
        if said[:4] != struct.pack("<i", DONE):
            os.unlink(path)
            return said
        made.add(path)
        return self.state(OK) + text(path)

    # A new and empty file, which is taken away again if nothing comes into it.
    def do_N(self, r):
        path = os.path.expanduser(r.bytes())
        os.close(os.open(path, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600))
        made.add(path)
        return self.state(OK)

    def do_Z(self, r):
        path = os.path.expanduser(r.bytes())
        if path in made:
            made.discard(path)
            os.unlink(path)
        return self.state(OK)

    def copy(self, back, path=None):
        """Copies between the database and the file beside it, one way or the other, and says how far it is."""
        path = path or os.fsencode(self.sent[1])
        other = P()
        rc = lite.open_v2(path, C.byref(other), 2 | 0x8000, None)
        if rc == OK and back:
            stmt = P()
            sql = C.create_string_buffer(b"pragma quick_check(1)")
            good = lite.prepare_v2(other, C.addressof(sql), -1, C.byref(stmt), None) == OK and lite.step(stmt) == ROW and C.string_at(lite.column_text(stmt, 0)) == b"ok"
            lite.finalize(stmt)
            if not good:
                lite.close_v2(other)
                return self.state(1, "This file is damaged or is no SQLite database, so nothing was changed.") + struct.pack("<Q", 0)
        a, b = (other, self.db) if back else (self.db, other)
        job = lite.backup_init(b, b"main", a, b"main") if rc == OK else None
        why, busy = None, 0
        if not job:
            why = lite.errmsg(b)
            rc = 1
        while job:
            rc = lite.backup_step(job, 2048)
            whole, left = lite.backup_pagecount(job), lite.backup_remaining(job)
            say(self.number, self.state(ROW) + struct.pack("<II", whole - left, whole))
            busy = busy + 1 if rc in (BUSY, LOCKED) else 0
            if rc in (BUSY, LOCKED):
                time.sleep(0.05)
            if rc not in (OK, BUSY, LOCKED) or busy > 200 or self.halt:
                break
        if job:
            end = lite.backup_finish(job)
            if self.halt and rc != DONE:
                rc, why = 9, "Stopped."
            elif rc in (BUSY, LOCKED):
                why = "Another program keeps this database locked."
            elif rc != DONE or end != OK:
                rc, why = rc if rc != DONE else end, lite.errmsg(b)
        if rc == DONE and not back:
            lite.exec(other, b"pragma journal_mode = delete", None, None, None)
        lite.close_v2(other)
        if rc != DONE:
            return self.state(rc, why) + struct.pack("<Q", 0)
        return self.state(DONE) + struct.pack("<Q", os.path.getsize(path))

    halt = False

    def do_C(self, r):
        self.halt = False
        said = self.copy(r.take("B") != 0)
        if said[:4] != struct.pack("<i", DONE):
            self.drop()
        return said

    def do_G(self, r):
        at, n = r.take("QI")
        self.sent[0].seek(at)
        return self.state(OK) + text(self.sent[0].read(n))

    def do_U(self, r):
        self.sent[0].write(r.bytes())
        self.sent[0].flush()
        return self.state(OK)

    def do_D(self, r):
        self.drop()


def main():
    heard = [time.monotonic()]
    seats = {}
    ending = threading.Lock()

    # Taken back and let go in order, and then nothing of this is left on that computer.
    def leave():
        if not ending.acquire(blocking=False):
            return
        for seat in list(seats.values()):
            seat.halt = True
            seat.stop()
            seat.todo.put(None)
        until = time.monotonic() + 10
        for seat in list(seats.values()):
            seat.join(max(0.0, until - time.monotonic()))
        for path in list(files):
            try:
                os.unlink(path)
            except OSError:
                pass
        os._exit(0)

    def watch():
        while time.monotonic() - heard[0] < SILENCE:
            time.sleep(5)
        leave()

    threading.Thread(target=watch, daemon=True).start()
    into = sys.stdin.buffer
    while True:
        head = into.read(8)
        if len(head) < 8:
            break
        size, number = struct.unpack("<II", head)
        data = into.read(size)
        if len(data) < size:
            break
        heard[0] = time.monotonic()
        op = data[:1]
        if op == b".":
            continue
        seat = seats.get(number)
        if op == b"!":
            if seat:
                seat.halt = True
                seat.stop()
        elif op == b"X":
            if seat:
                seat.halt = True
                seat.todo.put(None)
                del seats[number]
        else:
            if not seat:
                seat = seats[number] = Seat(number)
                seat.start()
            seat.todo.put(data)
    leave()


found = library()
if found is None:
    sys.stderr.write("The Python on that computer has no SQLite.\n")
    sys.exit(3)
lite = Lite(found)
out.write(b"\nBLOODQL 1\n")
out.flush()
main()
