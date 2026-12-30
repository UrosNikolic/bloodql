"""Asks a file of DuckDB directly, through the same library the program uses, so a test does not have to believe the program about itself."""
import ctypes
import fcntl
import glob
import hashlib
import os
import re
import tarfile
import time
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
NAME = "libduckdb.dylib" if os.uname().sysname == "Darwin" else "libduckdb.so"
# The program and every test look in the same folder.
FOLDER = os.environ.setdefault("BLOODQL_DUCKDB", os.path.realpath(os.path.join(HERE, "..", "build", "lab", "duckdb")))
LIBRARY = os.path.join(FOLDER, NAME)
ARCHIVE = os.path.join(FOLDER, "engine.tar.gz")

_known = None


def wanted():
    """What the program itself wants for this computer: the version, the name of the archive, its size and its checksum."""
    with open(os.path.join(HERE, "..", "app", "duckengine.blood")) as f:
        text = f.read()
    system = os.uname()
    name = ("osx-" if system.sysname == "Darwin" else "linux-") + ("arm64" if system.machine in ("arm64", "aarch64") else "amd64")
    size, checksum = re.search(rf'name: "{name}", size: ([\d_]+), sha256: "([0-9a-f]+)"', text).groups()
    return re.search(r'VERSION: str = "([^"]+)"', text).group(1), name, int(size.replace("_", "")), checksum


def fetch():
    """Puts the engine into the lab, from the same release and with the same checksum as the program."""
    version, name, size, checksum = wanted()

    def right():
        if not os.path.exists(ARCHIVE):
            return False
        with open(ARCHIVE, "rb") as f:
            return hashlib.file_digest(f, "sha256").hexdigest() == checksum

    os.makedirs(FOLDER, exist_ok=True)
    # Files that tests of earlier runs made.
    for old in glob.glob(os.path.join(os.path.dirname(FOLDER), "duck-*")):
        if os.path.isfile(old) and time.time() - os.path.getmtime(old) > 6 * 3600:
            os.remove(old)
    with open(os.path.join(FOLDER, "lock"), "w") as lock:
        # Several tools start at once, and only one of them fetches.
        fcntl.flock(lock, fcntl.LOCK_EX)
        bring(right, version, name, size)


def bring(right, version, name, size):
    if not right():
        address = f"https://github.com/duckdb/duckdb/releases/download/v{version}/duckdb-shared-libs-{name}.tar.gz"
        with urllib.request.urlopen(address, timeout=60) as r, open(ARCHIVE, "wb") as f:
            f.write(r.read(size + 1))
        if not right():
            os.remove(ARCHIVE)
            raise SystemExit("The DuckDB engine is not the one that was expected.")
        if os.path.exists(LIBRARY):
            os.remove(LIBRARY)
    if not os.path.exists(LIBRARY):
        with tarfile.open(ARCHIVE) as t:
            t.extract(NAME, FOLDER, filter="data")


class Busy(RuntimeError):
    """Another program has the file open."""


class Result(ctypes.Structure):
    _fields_ = [("columns", ctypes.c_uint64), ("rows", ctypes.c_uint64), ("changed", ctypes.c_uint64), ("list", ctypes.c_void_p), ("problem", ctypes.c_void_p), ("inside", ctypes.c_void_p)]


def _library():
    global _known
    if _known is None:
        d = ctypes.CDLL(LIBRARY)
        place, whole = ctypes.c_void_p, ctypes.POINTER(Result)
        for name, takes, gives in (
            ("create_config", [ctypes.POINTER(place)], ctypes.c_int), ("set_config", [place, ctypes.c_char_p, ctypes.c_char_p], ctypes.c_int),
            ("destroy_config", [ctypes.POINTER(place)], None),
            ("open_ext", [ctypes.c_char_p, ctypes.POINTER(place), place, place], ctypes.c_int), ("connect", [place, ctypes.POINTER(place)], ctypes.c_int),
            ("query", [place, ctypes.c_char_p, whole], ctypes.c_int), ("result_error", [whole], ctypes.c_char_p),
            ("column_count", [whole], ctypes.c_uint64), ("row_count", [whole], ctypes.c_uint64),
            ("value_varchar", [whole, ctypes.c_uint64, ctypes.c_uint64], place), ("free", [place], None),
            ("destroy_result", [whole], None), ("disconnect", [ctypes.POINTER(place)], None), ("close", [ctypes.POINTER(place)], None),
        ):
            f = getattr(d, f"duckdb_{name}")
            f.argtypes, f.restype = takes, gives
        _known = d
    return _known


def ask(path, sql):
    """The rows of the last statement, as text. The file is open only this long, since DuckDB lets in one writer and nobody else."""
    d, base, con, result = _library(), ctypes.c_void_p(), ctypes.c_void_p(), Result()
    # The program lets go of a file a moment after its last question.
    until = time.monotonic() + 8
    config = ctypes.c_void_p()
    d.duckdb_create_config(config)
    # Many may read at once, so a question does not wait for others who read.
    if path != ":memory:" and sql.lstrip().lower().startswith(("select", "from", "with")):
        d.duckdb_set_config(config, b"access_mode", b"READ_ONLY")
    while d.duckdb_open_ext(path.encode(), base, config, None) != 0:
        if time.monotonic() > until:
            raise Busy(f"duckdb: {path} cannot be opened")
        time.sleep(0.1)
    try:
        d.duckdb_connect(base, con)
        if d.duckdb_query(con, sql.encode(), result) != 0:
            raise RuntimeError(f"duckdb: {(d.duckdb_result_error(result) or b'').decode()[:600]}")
        rows = []
        for r in range(d.duckdb_row_count(result)):
            row = []
            for c in range(d.duckdb_column_count(result)):
                at = d.duckdb_value_varchar(result, c, r)
                row.append(None if not at else ctypes.string_at(at).decode())
                if at:
                    d.duckdb_free(at)
            rows.append(row)
        return rows
    finally:
        d.duckdb_destroy_result(result)
        d.duckdb_disconnect(con)
        d.duckdb_close(base)
        d.duckdb_destroy_config(config)
