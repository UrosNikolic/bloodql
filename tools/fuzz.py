"""Hands broken files and broken answers of servers to the engines, to see that nothing gives way.

python3 tools/fuzz.py [SECONDS] [NAME...]

Every way in runs for so many seconds, a minute when nothing is said. It needs clang with its fuzzer, the lab, and the app
in build/bloodql, which writes the files to begin with. What made something give way is kept in build/fuzz/found.
"""
import concurrent.futures
import glob
import gzip
import os
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arriving
import files

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WORK = os.path.join(ROOT, "build", "fuzz")
FILES = ("parquet", "xlsx", "csv", "tsv", "json", "jsonl", "sql", "csv.gz")
ROWS = ("select 1 as a, 'x' as b, null::text as c, 1.50::numeric(6,2) as d, true as e, date '2026-01-02' as f, now() as g, array[1,2] as h, '{\"a\":1}'::jsonb as i, 1.5::float8 as j, '\\x0102'::bytea as k, gen_random_uuid() as l from generate_series(1,3)",
        "select i as id, 'name '||i as name from generate_series(1,40) i")
# Where each lives in the lab, and questions whose answers have many kinds of values.
SERVERS = {
    "mysql": ("host='127.0.0.1' port='56484' user='root' dbname='shop' sslmode='disable'", "lab-only", (
        "select 1 as a, 'x' as b, null as c, 1.50 as d, date '2026-01-02' as e, now() as f, cast('{\"a\":1}' as json) as g, 1.5e0 as h, x'0102' as i, st_geomfromtext('POINT(1 2)') as j",
        "select * from information_schema.columns limit 30", "select nope")),
    # The question about vectors goes over a second line, which gets the same broken answer.
    "mariadb": ("host='127.0.0.1' port='56331' user='edward' dbname='shop' sslmode='disable'", "lab-édward", (
        "select 1 as a, 'x' as b, null as c, 1.50 as d, now(6) as e, uuid() as f, cast('::1' as inet6) as g, cast('1.2.3.4' as inet4) as h, x'0102' as i, st_geomfromtext('POINT(1 2)') as j, json_object('a', 1) as k",
        "select * from objects.pictures", "analyze format=json select * from orders where id < 5", "select nope")),
    "clickhouse": ("host='127.0.0.1' port='56426' user='default' sslmode='disable'", "lab-only", (
        "select 1 as a, 'x' as b, null as c, toDecimal64(1.5,2) as d, today() as e, now64(3) as f, [1,2] as g, map('a',1) as h, (1,'x') as i",
        "select number, toString(number) from numbers(50)", "select nope")),
    "sqlserver": ("host='127.0.0.1' port='56625' user='sa' dbname='master' sslmode='require'", "Lab-only-1", (
        "select 1 as a, N'x' as b, null as c, cast(1.5 as decimal(9,2)) as d, cast('2026-01-02' as date) as e, sysdatetimeoffset() as f, cast(1 as sql_variant) as g, 1.5e0 as h, 0x0102 as i, geography::Point(1,2,4326) as j, cast('<a/>' as xml) as k, newid() as l, cast(1 as money) as m, cast(N'long' as nvarchar(max)) as n, cast('10:00' as time) as o",
        "select top 20 * from sys.columns", "select nope")),
}
HOOKS = ("wire_open", "wire_encrypt", "wire_encrypt_tds", "wire_encrypt_strict", "wire_send", "wire_some", "wire_exactly", "wire_gone", "SSL_read_ex", "SSL_write_ex", "SSL_pending", "SSL_get_error")
FLAGS = ["-std=gnu17", "-O1", "-g", "-D_GNU_SOURCE", "-w", f"-I{ROOT}/app/vendor/include", f"-I{ROOT}/app/engines", "-fsanitize=fuzzer-no-link,address,bounds,shift,integer-divide-by-zero", "-fno-sanitize-recover=all"]
QUIET = {"ASAN_OPTIONS": "allocator_may_return_null=1:detect_leaks=0"}


def clang():
    for name in ("clang", *(f"clang-{n}" for n in range(30, 15, -1))):
        if shutil.which(name):
            return name
    sys.exit("This needs clang.")


def build(cc):
    """The engines with every check that the compiler knows, made again only where something changed."""
    os.makedirs(f"{WORK}/obj", exist_ok=True)
    newest = max(os.path.getmtime(h) for h in glob.glob(f"{ROOT}/app/engines/*.h"))

    def one(path):
        out = f"{WORK}/obj/{os.path.basename(path)}.o"
        if not os.path.exists(out) or os.path.getmtime(out) < max(newest, os.path.getmtime(path)):
            subprocess.run(["nice", cc, *FLAGS, "-c", path, "-o", out], check=True)
        return out

    with concurrent.futures.ThreadPoolExecutor(6) as pool:
        made = list(pool.map(one, sorted(glob.glob(f"{ROOT}/app/engines/*.c"))))
    libs = [f"{ROOT}/app/vendor/lib/lib{name}.a" for name in ("pq", "pgcommon", "pgport", "ssl", "crypto", "sqlite3")] + ["-lm", "-lpthread", "-ldl"]
    for name, more in (("look", []), ("server", [f"-Wl,--wrap={hook}" for hook in HOOKS])):
        subprocess.run([cc, *FLAGS, "-fsanitize=fuzzer", *more, f"{ROOT}/tools/fuzz/{name}.c", *made, *libs, "-o", f"{WORK}/{name}"], check=True)


def file_seeds():
    """Small files in every form, the way the app writes them."""
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        env = arriving.settle(home)
        arriving.Person(f"{home}/config")
        agent = files.Agent(env)
        for form in FILES[:-1]:
            os.makedirs(f"{WORK}/seeds/{form}", exist_ok=True)
            for n, sql in enumerate(ROWS):
                good, said = agent.tool("export_rows", connection="postgres", sql=sql, format=form, name=f"s{n}")
                assert good, said
                path, to = re.search(r" as (/.+?\.\w+)", said)[1], f"{WORK}/seeds/{form}/{n}"
                if form != "xlsx":
                    shutil.copy(path, to)
                    continue
                # Without packing, so that one changed letter stays one.
                with zipfile.ZipFile(path) as old, zipfile.ZipFile(to, "w", zipfile.ZIP_STORED) as new:
                    for name in old.namelist():
                        new.writestr(name, old.read(name))
        agent.run.stdin.close()
        agent.run.wait(20)
    os.makedirs(f"{WORK}/seeds/csv.gz", exist_ok=True)
    with open(f"{WORK}/seeds/csv/0", "rb") as f, open(f"{WORK}/seeds/csv.gz/0", "wb") as g:
        g.write(gzip.compress(f.read()))


def server_seeds(kind):
    """What a real server of the lab said."""
    target, password, asks = SERVERS[kind]
    os.makedirs(f"{WORK}/seeds/{kind}", exist_ok=True)
    for n, sql in enumerate(asks):
        path = f"{WORK}/seeds/{kind}/{n}"
        env = {**os.environ, **QUIET, "FUZZ": kind, "TARGET": target, "PASSWORD": password, "SQL": sql, "RECORD": path}
        said = subprocess.run([f"{WORK}/server", __file__], env=env, capture_output=True, text=True, timeout=60).stderr.splitlines()
        assert os.path.getsize(path) > 50, said[-3:]


def main():
    words = sys.argv[1:]
    seconds = int(words.pop(0)) if words and words[0].isdigit() else 60
    names = words or [*FILES, *SERVERS]
    build(clang())
    if any(n in FILES for n in names):
        file_seeds()
    for kind in SERVERS:
        if kind in names:
            server_seeds(kind)

    def one(name):
        for folder in ("grown", "found"):
            os.makedirs(f"{WORK}/{folder}/{name}", exist_ok=True)
        known = [f"{ROOT}/tests/broken/{name}"] if os.path.isdir(f"{ROOT}/tests/broken/{name}") else []
        done = subprocess.run(["nice", f"{WORK}/{'look' if name in FILES else 'server'}", f"-max_total_time={seconds}", "-timeout=20", "-rss_limit_mb=3000", "-malloc_limit_mb=2500", "-max_len=30000",
                               f"-artifact_prefix={WORK}/found/{name}/", f"{WORK}/grown/{name}", f"{WORK}/seeds/{name}", *known], env={**os.environ, **QUIET, "FUZZ": name}, capture_output=True, text=True, errors="replace")
        ran = re.findall(r"^#(\d+)", done.stderr, re.M)
        why = [line for line in done.stderr.splitlines() if "ERROR" in line or "SUMMARY" in line]
        good = done.returncode == 0
        print(f"FUZZ-01 {'pass' if good else 'FAIL'} {name} took {int(ran[-1]) if ran else 0:,} broken ones{'' if good else ': ' + ' '.join(why)[:300]}", flush=True)
        return good

    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        return 0 if all(list(pool.map(one, names))) else 1


if __name__ == "__main__":
    sys.exit(main())
