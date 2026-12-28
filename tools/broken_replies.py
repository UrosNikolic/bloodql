"""Changes what a SQL Server answered at random, millions of times, and reads it. Nothing of it may end the app.

    python3 tools/broken_replies.py [SECONDS]

The answers in tests/replies came from real servers. The real code reads them, built so that one byte read too far, a
number that does not fit or memory that is never given back ends it at once. Needs clang."""

import base64
import concurrent.futures
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ENGINES = os.path.join(ROOT, "app", "engines")
CHECKS = ["-std=gnu17", "-g", "-O1", "-D_GNU_SOURCE", f"-I{ENGINES}", f"-I{ROOT}/app/vendor/include", "-w", "-fno-sanitize-recover=undefined"]

# The first byte says how the rest is read. Its fifth bit means that the frames around the answer are put there again, so
# that a change reaches what is inside of them.
ANSWERS = r"""
static TdsMemory given;
static bool given_take(void *arg, void *to, size_t len) { (void)arg; return tds_memory(&given, to, len); }

static void read_it(const uint8_t *data, size_t size, uint8_t how) {
    SqlServer c = { .packet_size = 4096, .measuring = how & 8, .interruptible = true, .wake = { -1, -1 } };
    static Session s = { .lock = PTHREAD_MUTEX_INITIALIZER, .engine = &sqlserver_engine };
    given = (TdsMemory){ data, size };
    Request q = { .flags = how & 1 ? BQL_READ_ONLY | BQL_EACH : 0, .max_rows = how & 2 ? 3 : 100000 };
    Result *r = result_new();
    response(&s, &c, how & 4 ? NULL : &q, r, "select 1\nfrom x", 0, how & 4);
    size_t n;
    for (uint64_t i = 0; i < r->rows && i < 50; i++) for (uint32_t k = 0; k < r->columns; k++) result_cell(r, i, k, &n);
    result_drop(r);
    // Closing the connection does this.
    free(c.next_host);
    free(c.asks.data);
}

int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n) {
    static uint8_t framed[1 << 20];
    size_t size = 0;
    if (n < 2) return 0;
    if (!(d[0] & 16)) { read_it(d + 1, n - 1, d[0]); return 0; }
    for (size_t at = 1, k; at < n && size < sizeof framed - 4096; at += k) {
        k = n - at > 4088 ? 4088 : n - at;
        uint8_t head[8] = { TDS_REPLY, at + k == n, (uint8_t)((k + 8) >> 8), (uint8_t)(k + 8), 0, 51, 1, 0 };
        memcpy(framed + size, head, 8);
        memcpy(framed + size + 8, d + at, k);
        size += k + 8;
    }
    read_it(framed, size, d[0]);
    return 0;
}
"""

SHAPES = r"""
#include "tds.h"
#include <stdlib.h>
#include <string.h>

int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n) {
    if (!n) return 0;
    // In a block of its own, so that one byte too far is seen.
    uint8_t *p = malloc(n);
    memcpy(p, d + 1, n - 1);
    p = realloc(p, n - 1 ? n - 1 : 1);
    Buf out = { 0 };
    tds_shape((TdsShape)(1 + d[0] % 3), p, n - 1, &out);
    if (out.len > 8000 + n * 200) abort(); // A few bytes cannot ask for that much text.
    free(out.data);
    free(p);
    return 0;
}
"""


def make(folder):
    """Both programs, from the code of the app."""
    with open(os.path.join(ENGINES, "sqlserver.c")) as f:
        code = f.read()
    for old, new in ((".take = take_bytes, .arg = c, .type", ".take = given_take, .arg = c, .type"),
                     ("static bool response(Session", "static bool given_take(void *arg, void *to, size_t len);\nstatic bool response(Session"),
                     # There is nobody to ask to stop.
                     ("static bool attention(SqlServer *c) {", "static bool attention(SqlServer *c) {\n    if (1) return c->attended = true;")):
        assert code.count(old) == 1, old
        code = code.replace(old, new)
    for name, text in (("answers", code + ANSWERS), ("shapes", SHAPES)):
        with open(os.path.join(folder, name + ".c"), "w") as f:
            f.write(text)
    with open(os.path.join(ROOT, "app", "package.blood")) as f:
        listed = re.search(r"c_sources: \[(.*?)\]", f.read()).group(1)
    work = [(os.path.join(ROOT, "app", one), os.path.basename(one)[:-2]) for one in re.findall(r'"([^"]+)"', listed)]
    work += [(os.path.join(folder, name + ".c"), name) for name in ("answers", "shapes")]

    def compile_one(one):
        subprocess.run(["clang", *CHECKS, "-fsanitize=fuzzer-no-link,address,undefined", "-c", one[0], "-o", os.path.join(folder, one[1] + ".o")], check=True)
    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        list(pool.map(compile_one, work))
    parts = [os.path.join(folder, name + ".o") for _, name in work[:-2]]
    for name, engine in (("answers", []), ("shapes", ["sqlserver.o"])):
        have = [one for one in parts if not one.endswith("/sqlserver.o")] + [os.path.join(folder, one) for one in engine]
        linked = subprocess.run(["clang", "-fsanitize=fuzzer,address,undefined", os.path.join(folder, name + ".o"), *have, "-o", os.path.join(folder, name),
                        f"-L{ROOT}/app/vendor/lib", "-lpq", "-lpgcommon", "-lpgport", "-lssl", "-lcrypto", "-lsqlite3", "-lm", "-ldl", "-lpthread"], stderr=subprocess.PIPE, text=True)
        assert linked.returncode == 0, linked.stderr


def main():
    seconds = int(sys.argv[1]) if len(sys.argv) > 1 else 25
    if not shutil.which("clang"):
        print("Needs clang, so nothing was tried.")
        return 0
    with open(os.path.join(ROOT, "tests", "replies", "sqlserver.json")) as f:
        real = json.load(f)
    with tempfile.TemporaryDirectory(prefix="bloodql-replies-") as folder:
        make(folder)
        jobs = []
        for name, many, longest in (("answers", 4, 20000), ("shapes", 2, 600)):
            first, found = os.path.join(folder, name + "-real"), os.path.join(folder, name + "-found")
            os.mkdir(first)
            os.mkdir(found)
            for i, one in enumerate(real[name]):
                with open(os.path.join(first, str(i)), "wb") as f:
                    f.write(base64.b64decode(one))
            for i in range(many):
                # A file for each, since one that nobody reads from stops when its pipe is full.
                log = os.path.join(folder, f"{name}-{i}.txt")
                with open(log, "w") as said:
                    jobs.append((name, log, subprocess.Popen(["nice", os.path.join(folder, name), f"-max_total_time={seconds}", f"-max_len={longest if i or name != 'shapes' else 40000}", "-timeout=5", "-rss_limit_mb=2500",
                                                     "-malloc_limit_mb=1200", f"-seed={i + 1}", "-print_final_stats=1", f"-artifact_prefix={folder}/broke-", found, first],
                                                    stdout=said, stderr=subprocess.STDOUT)))
        good, runs = True, {}
        for name, log, job in jobs:
            job.wait()
            with open(log, errors="replace") as f:
                said = f.read()
            count = re.search(r"stat::number_of_executed_units:\s*(\d+)", said)
            runs[name] = runs.get(name, 0) + (int(count.group(1)) if count else 0)
            if job.returncode:
                good = False
                print(said[-6000:])
        for one in sorted(os.listdir(folder)):
            if one.startswith("broke-"):
                with open(os.path.join(folder, one), "rb") as f:
                    print("These bytes did it", base64.b64encode(f.read())[:4000].decode())
    enough = runs.get("answers", 0) > 1000 * seconds and runs.get("shapes", 0) > 1000 * seconds
    print(f"{runs.get('answers', 0):,} answers and {runs.get('shapes', 0):,} shapes were read")
    print(f"MSSQL-37 {'pass' if good and enough else 'FAIL'} Broken answers of a SQL Server never end the app")
    return 0 if good and enough else 1


if __name__ == "__main__":
    sys.exit(main())
