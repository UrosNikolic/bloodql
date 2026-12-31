"""Runs every written scenario and reports on each one, so nothing is skipped quietly."""

import concurrent.futures
import glob
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REPORT = os.path.join(ROOT, "build", "regression")
# These need a clean machine or a Mac. The Mac workflow on GitHub runs them for every pull request.
ON_GITHUB = {"SETUP-01", "MAC-01", "PACK-02", "RING-04", "RENEW-19", "RENEW-24", "INSTALL-01", "INSTALL-02", "INSTALL-03", "INSTALL-05", "INSTALL-06", "CONN-41"}
# These run once for every version of SQL Server in the lab.
SQLSERVER = ("app/sqlserver_tests.blood", "app/sqlserver_catalog_tests.blood", "app/sqlserver_safety_tests.blood", "app/tsql_tests.blood")
ALONE = ("app/board_speed_tests.blood", "app/sort_speed_tests.blood", "app/pages_speed_tests.blood", "app/server_speed_tests.blood")
UNIT_TESTS = {"SCROLL-03", "SCROLL-04", "DATA-01", "DATA-02"}


def run(*command, cwd=ROOT, env=None):
    return subprocess.run(command, cwd=cwd, env=env, capture_output=True, text=True)


def ours_passed(ran):
    """Whether our own tests passed. The compiler also picks tests of the ui library, which cannot run in this package."""
    if ran.returncode == 0:
        return True
    said = ran.stdout + ran.stderr
    counts = re.findall(r"picked=(\d+) executed=\d+ passed=(\d+) failed=(\d+)", said)
    refused = re.findall(r"^refused (\S+)", said, re.M)
    return bool(counts) and all(int(a) > 0 and a == b and c == "0" for a, b, c in counts) and bool(refused) and all(one.startswith("ui.") for one in refused)


# These fail in the library as it comes, on Linux. They need a Mac, or the fonts of one.
FOR_A_MAC = {
    "ui.engine_layout_tests.a host change invalidates cached measurements and mutable font slots always see their current binding",
    "ui.mac_shell_tests.macOS shell syncs NSWindow appearance and keeps standard windows opaque with lazy glass/frost views",
    "ui.round21_field_tests.Round 21: end-to-end View.field IME activates UTF-16 ImeCursor, paints spliced preedit + underline, and commits multi-scalar runs",
    "ui.rounded_clip_tests.rounded_clip_abi_nested_hit_and_metal",
    "ui.s_tier_layout_tests.P0-2 theme-bold ink layout measures and emits FACE_BOLD with zero horizontal overflow",
}


def clashing_names():
    """A function of one file may not have the name of a shared one. Where only a Mac compiles it, nothing else here would tell."""
    folder = os.path.join(ROOT, "app", "engines")
    named, clashes, total = {}, [], 0

    def names(header):
        """What a header declares, with the headers it takes in."""
        if header not in named:
            named[header] = {}
            path = os.path.join(folder, header)
            if os.path.exists(path):
                with open(path) as f:
                    text = f.read()
                for one in re.findall(r'^#include "(\w+\.h)"', text, re.M):
                    named[header].update(names(one))
                named[header].update({n: header for n in re.findall(r"^(?!static|typedef|#|//)[A-Za-z_][\w *]*?\b(\w+)\([^;{]*\);", text, re.M)})
        return named[header]

    for path in sorted(glob.glob(os.path.join(folder, "*.c"))):
        with open(path) as f:
            text = f.read()
        shared = {}
        for one in re.findall(r'^#include "(\w+\.h)"', text, re.M):
            shared.update(names(one))
        total += len(shared)
        for found in re.finditer(r"^static [\w *]*?\b(\w+)\(", text, re.M):
            if found[1] in shared:
                clashes.append(f"{os.path.basename(path)}:{text.count(chr(10), 0, found.start()) + 1} {found[1]} is also in {shared[found[1]]}")
    return [("MAC-03", "No function has the name of a shared one", total > 50 and not clashes, "\n".join(clashes))]


def library_checks():
    """The interface library has our patches in it, so its own tests have to pass as well."""
    ran = run("blood", "test", "pkg/ui")
    said = ran.stdout + ran.stderr
    counts = re.findall(r"^(?:ok )?listed=\d+ picked=(\d+)", said, re.M)
    failed = set(re.findall(r"^(ui\..+) \(depth \d+, \w+\) native\n  fail cases", said, re.M))
    refused = re.findall(r"^refused (.+)", said, re.M)
    many = sum(int(n) for n in re.findall(r"^(?:ok )?listed=.* failed=(\d+)", said, re.M))
    ours = sorted(failed - FOR_A_MAC)
    passed = bool(counts) and int(counts[0]) > 1200 and many == len(failed) and not ours and not refused
    return [("KIT-01", "The interface library passes its own tests with our patches", passed, "\n".join(ours + refused) or said[-2000:])]


def scenarios():
    found = {}
    for path in sorted(glob.glob(os.path.join(ROOT, "tests", "scenarios", "*.md"))):
        with open(path) as f:
            name, title = re.match(r"# (\S+) (.+)", f.readline()).groups()
        found[name] = title
    return found


def setup_checks():
    """Runs in a copy, so a patch broken on purpose never touches the real project."""
    results = []
    began = time.time()
    again = run("bin/setup")
    quiet = again.returncode == 0 and "Fetching" not in again.stdout and "Building" not in again.stdout
    results.append(("SETUP-02", "Setup changes nothing the second time", quiet and time.time() - began < 1, again.stdout + again.stderr))
    with tempfile.TemporaryDirectory(prefix="bloodql-") as copy:
        for name in ("bin", "patches", "pkg", "vendor", "app/vendor"):
            shutil.copytree(os.path.join(ROOT, name), os.path.join(copy, name), symlinks=True)
        patch = glob.glob(os.path.join(copy, "patches", "0002-*.patch"))[0]
        with open(patch) as f:
            text = f.read()
        with open(patch, "w") as f:
            f.write(text.replace("push_point", "push_dot"))
        broken = run("bin/setup", cwd=copy)
        named = os.path.basename(patch) in broken.stdout and broken.returncode != 0
        kept = os.path.exists(os.path.join(copy, "pkg", "ui", "package.blood"))
        results.append(("SETUP-03", "A patch that no longer fits is named", named and kept, broken.stdout + broken.stderr))
    return results


def schedule_checks():
    """Schedules run by the program itself. It is built again first, since the tests may have used an older one."""
    built = run("bin/build")
    if run("bin/pack").returncode == 0:
        os.environ["BLOODQL_PACKED"] = "yes"
    out = []
    with concurrent.futures.ThreadPoolExecutor(2) as pool:
        for path, first, ran in pool.map(lambda one: (*one, run(sys.executable, one[0])), [("tools/schedules.py", "SCHED-07"), ("tools/proxied.py", "MARIA-20"), ("tools/picking.py", "CONN-39"), ("tools/cloudwork.py", "CF-15"), ("tools/sending.py", "SEND-01"), ("tools/stranger.py", "BOARD-37"), ("tools/files.py", "EXPORT-01"), ("tools/arriving.py", "IMPORT-04"), ("tools/sends_on.py", "MSSQL-43"), ("tools/signs_in.py", "MSSQL-47"), ("tools/crossing.py", "CROSS-03"), ("tools/backing.py", "BACKUP-07"), ("tools/gate.py", "GATE-01"), ("tools/updates.py", "RENEW-05"), ("tools/beside.py", "RENEW-22"), ("tools/older.py", "APP-08"), ("tools/packages.py", "PACK-03"), ("tools/matching.py", "IMPORT-13"), ("tools/several.py", "MOVE-03"), ("tools/trino_copies.py", "TRINO-19"), ("tools/planning.py", "PLAN-02"), ("tools/linking.py", "MAP-33"), ("tools/old_postgres.py", "PG-11"), ("tools/openai_window.py", "TALK-33"), ("tools/processors.py", "INSTALL-08"), ("tools/broken_replies.py", "MSSQL-37"), ("tools/guessing.py", "GUARD-15"), ("tools/holes.py", "AGENT-28"), ("tools/engine.py", "DUCK-19"), ("tools/duck_beside.py", "DUCK-30"), ("tools/fuzz.py", "FUZZ-01"), ("tools/monkey.py", "MONKEY-01")]):
            told = re.findall(r"^([A-Z]+-\d+) (pass|FAIL) ([^:\n]+)", ran.stdout, re.M)
            log = built.stdout[-2000:] + ran.stdout + ran.stderr
            out += [(name, title, state == "pass", log) for name, state, title in told]
            # A script that broke off halfway has not passed.
            if not told or (ran.returncode != 0 and all(state == "pass" for _, state, _ in told)):
                out.append((first, f"{path} ran to its end", False, log))
    return out


def mariadb_checks():
    """Files, copies and backups once more, with the oldest and the newest MariaDB in the place of MySQL."""
    tools = ["files", "backing", "linking", "arriving", "crossing", "several"]
    out = []

    def one(asked):
        server, tool = asked
        return server, tool, run(sys.executable, f"tools/{tool}.py", env={**os.environ, "BLOODQL_LAB_MY": server})  # The one about types asks MySQL as well.

    with concurrent.futures.ThreadPoolExecutor(2) as pool:
        for server, tool, ran in pool.map(one, [(server, tool) for server in ("ma131", "ma106") for tool in tools] + [("my84", "maria_kinds")]):
            told = re.findall(r"^([A-Z]+-\d+) (pass|FAIL) ([^:\n]+)", ran.stdout, re.M)
            log = ran.stdout + ran.stderr
            out += [(name, title if server == "my84" else f"{title}, with {server}", state == "pass", log) for name, state, title in told]
            if not told or (ran.returncode != 0 and all(state == "pass" for _, state, _ in told)):
                out.append(("MARIA-08", f"tools/{tool}.py ran to its end with {server}", False, log))
    return out


def speed_checks():
    """What is timed inside a test. Other tests on the same processor would be measured with it."""
    results = []
    for path in ALONE:
        ran = run("sh", "-c", f". bin/env && blood test {path} --timeout=120")
        with open(os.path.join(ROOT, path)) as f:
            named = re.findall(r'^test "([A-Z]+-\d+) (.+)" \{', f.read(), re.M)
        results += [(name, title, ours_passed(ran), ran.stdout + ran.stderr) for name, title in named]
    return results


def misplaced_handlers():
    """The ui library gives `on_input` to the element just closed. Written before any element it is silently lost."""
    lost = []
    for path in sorted(glob.glob(os.path.join(ROOT, "app", "*.blood"))):
        with open(path) as f:
            lines = f.read().split("\n")
        for i, line in enumerate(lines):
            found = re.search(r"v\.on_input\b|\blist_input\(mut v, ", line)
            if not found or "fn " in line:
                continue
            before = line[:found.start()].strip()
            k = i - 1
            while not before and k >= 0:
                before = "" if lines[k].strip().startswith("//") else lines[k].strip()
                k -= 1
            # The functions that only add a handler to what their caller has drawn begin this way.
            if before.endswith(("{", "=>")) and not re.match(r"(priv )?fn \w+\(mut v", before):
                lost.append(f"{os.path.relpath(path, ROOT)}:{i + 1}")
    return [("SCROLL-06", "Every handler of the wheel belongs to an element", not lost, "\n".join(lost)), misplaced_stops()]


def misplaced_stops():
    """What Tab and a screen reader find goes to the element that began last. Behind a closed one that is something inside it."""
    lost = []
    for path in sorted(glob.glob(os.path.join(ROOT, "app", "*.blood"))):
        with open(path) as f:
            lines = f.read().split("\n")
        for i, line in enumerate(lines):
            if not re.search(r"\bv\.(tab_stop|describe_text|window_part)\(", line):
                continue
            deep = len(line) - len(line.lstrip())
            for before in reversed(lines[:i]):
                room = len(before) - len(before.lstrip())
                if not before.strip() or room > deep or before.strip().startswith("//"):
                    continue
                if room < deep or before.strip() == "}":
                    room < deep or lost.append(f"{os.path.relpath(path, ROOT)}:{i + 1}")
                    break
    return ("KEYS-06", "Every stop for Tab is said inside its element", not lost, "\n".join(lost))


def agents_can_too():
    """Every command, tool and setting against docs/COMMANDS.md."""
    ran = run(sys.executable, "tools/commands.py")
    return [("AGENT-19", "Whatever the window can do, an agent can do or the page says why not", ran.returncode == 0, ran.stdout + ran.stderr)]


def short_names():
    """The other names that suggested tables get, on every kind of database."""
    ran = run(sys.executable, "tools/aliases.py")
    told = re.findall(r"^(pass|FAIL)  (COMPLETE-14)  ([^,.\n]+)", ran.stdout, re.M)
    return [(name, title, state == "pass", ran.stdout + ran.stderr) for state, name, title in told] or [("COMPLETE-14", "tools/aliases.py ran to its end", False, ran.stdout + ran.stderr)]


def ending_with_threads():
    """Ends a small program, with the same library and the app's own `ending.c`, while its threads end too."""
    import concurrent.futures, random
    vendor, program = os.path.join(ROOT, "app", "vendor"), os.path.join(ROOT, "build", "quit")
    system = [] if sys.platform == "darwin" else ["-ldl", "-lm"]
    made = subprocess.run(["cc", "-O2", "-I", vendor + "/include", os.path.join(ROOT, "tools", "quit.c"), os.path.join(ROOT, "app", "engines", "ending.c"),
                           "-o", program, vendor + "/lib/libssl.a", vendor + "/lib/libcrypto.a", "-lpthread", *system], capture_output=True, text=True)
    if made.returncode:
        return [("QUIT-01", "Ending with connections at work never crashes", False, made.stderr[-600:])]
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        codes = list(pool.map(lambda _: subprocess.run([program, str(random.randrange(4000))], preexec_fn=lambda: __import__("resource").setrlimit(__import__("resource").RLIMIT_CORE, (0, 0))).returncode, range(600)))
    bad = sum(code != 0 for code in codes)
    return [("QUIT-01", "Ending with connections at work never crashes", bad == 0, f"{bad} of {len(codes)} crashed")]


def letters_at_every_size():
    """Shapes a line in every size with the drawing of the ui library. A Mac draws its letters in another way."""
    if sys.platform != "linux":
        return []
    name, program = "No line is drawn wider than its true width at any text size", os.path.join(ROOT, "build", "letters")
    needs = ["harfbuzz", "freetype2", "fontconfig"]
    flags = run("pkg-config", "--cflags", *needs).stdout.split(), run("pkg-config", "--libs", *needs).stdout.split()
    made = run("cc", "-O1", "-w", *flags[0], "tools/letters.c", "-o", program, *flags[1], "-lm", "-lpthread")
    if made.returncode:
        return [("SIZE-02", name, False, made.stderr[-600:])]
    ran = run(program, "assets/fonts")
    return [("SIZE-02", name, ran.returncode in (0, 4), ran.stdout + ran.stderr),
            ("TEXT-07", "A backtick stands beside its letter, and a real accent on it", ran.returncode in (0, 1), ran.stdout + ran.stderr)]


def lines_both_ways():
    """Reads off where the letters of Hebrew and mixed lines stand, with the drawing of the ui library."""
    if sys.platform != "linux":
        return []
    name, program = "Hebrew, Arabic and what stands between them is drawn the way it is read", os.path.join(ROOT, "build", "ways")
    needs = ["harfbuzz", "freetype2", "fontconfig"]
    flags = run("pkg-config", "--cflags", *needs).stdout.split(), run("pkg-config", "--libs", *needs).stdout.split()
    made = run("cc", "-O1", "-w", *flags[0], "tools/ways.c", "-o", program, *flags[1], "-lm", "-lpthread")
    if made.returncode:
        return [("TEXT-06", name, False, made.stderr[-600:])]
    ran = run(program, "assets/fonts")
    return [("TEXT-06", name, ran.returncode == 0, ran.stdout + ran.stderr)]


def changed_files():
    """What an agent asks and what somebody saves is noticed, also when other programs have every watcher that Linux gives."""
    if sys.platform != "linux":
        return []
    name, program = "Changed files are noticed when the system has no watcher left", os.path.join(ROOT, "build", "watchers")
    made = run("cc", "-std=gnu17", "-D_GNU_SOURCE", "-w", "tools/watchers.c", "-o", program, "-lpthread")
    if made.returncode:
        return [("AGENT-27", name, False, made.stderr[-600:])]
    ran = []
    for left in ("first", "later"):
        with tempfile.TemporaryDirectory(prefix="bloodql-") as folder:
            ran.append(run(program, folder, left))
    return [("AGENT-27", name, all(one.returncode == 0 for one in ran), "".join(one.stdout + one.stderr for one in ran))]


def sqlserver_checks():
    """The tests of SQL Server against every version of it in the lab, one version beside the other. What fails on one has failed."""
    import lab
    versions = [name for name in lab.SERVERS if lab.is_sqlserver(name)]
    up = run("bin/lab", "up", *versions)

    def against(name):
        port = str(lab.SERVERS[name][0])
        env = {**os.environ, "BLOODQL_SQLSERVER_TEST_PASSWORD_FROM": f"printf {lab.STRONG}", "BLOODQL_SQLSERVER_TEST_PORT": port}
        out = []
        for path in SQLSERVER:
            ran = run("sh", "-c", f". bin/env && blood test {path} --timeout=120", env=env)
            out += judged(path, ran, f"{name}\n{up.stderr}{ran.stdout}{ran.stderr}", " skipped=0 " in ran.stdout + ran.stderr)
        ran = run(sys.executable, "tools/sqlserver_in.py", f"127.0.0.1:{port}", "bloodql_test", env=env)
        told = re.findall(r"^([A-Z]+-\d+) (pass|FAIL) ([^:\n]+)", ran.stdout, re.M)
        out += [(scenario, title, state == "pass", f"{name}\n{ran.stdout}{ran.stderr}") for scenario, state, title in told]
        if not told or (ran.returncode != 0 and all(state == "pass" for _, state, _ in told)):
            out.append(("MSSQL-19", "tools/sqlserver_in.py ran to its end", False, f"{name}\n{ran.stdout}{ran.stderr}"))
        ran = run(sys.executable, "tools/bak.py", name, env=env)
        told = re.findall(r"^([A-Z]+-\d+) (pass|FAIL) ([^:\n]+)", ran.stdout, re.M)
        out += [(scenario, title, state == "pass", f"{name}\n{ran.stdout}{ran.stderr}") for scenario, state, title in told]
        if not told or (ran.returncode != 0 and all(state == "pass" for _, state, _ in told)):
            out.append(("BACKUP-22", "tools/bak.py ran to its end", False, f"{name}\n{ran.stdout}{ran.stderr}"))
        ran = run(sys.executable, "tools/in_order.py", name, env=env)
        told = re.findall(r"^([A-Z]+-\d+) (pass|FAIL) ([^:\n]+)", ran.stdout, re.M)
        out += [(scenario, title, state == "pass", f"{name}\n{ran.stdout}{ran.stderr}") for scenario, state, title in told]
        if not told or (ran.returncode != 0 and all(state == "pass" for _, state, _ in told)):
            out.append(("MSSQL-53", "tools/in_order.py ran to its end", False, f"{name}\n{ran.stdout}{ran.stderr}"))
        return out

    together = {}
    with concurrent.futures.ThreadPoolExecutor(3) as pool:
        for scenario, title, passed, log in [one for some in pool.map(against, versions) for one in some]:
            before = together.get(scenario)
            if not before or (before[2] and not passed):
                together[scenario] = (scenario, title, passed, log)
    return list(together.values())


def convex_checks():
    """Everything about Convex, on the deployment that BLOODQL_CONVEX names. Without one nothing here is told as passed."""
    if not os.environ.get("BLOODQL_CONVEX"):
        return []
    ran = run(sys.executable, "tools/convex.py")
    log = ran.stdout + ran.stderr
    told = re.findall(r"^(pass|FAIL)  (\w+) +((?:[A-Z]+-\d+ ?)+), \d+ s$", ran.stdout, re.M)
    out = [(scenario, f"tools/convex.py, {name}", state == "pass", log) for state, name, all in told for scenario in all.split()]
    if not told or (ran.returncode != 0 and all_passed(told)):
        out.append(("CONVEX-08", "tools/convex.py ran to its end", False, log))
    return out


def all_passed(told):
    return all(state == "pass" for state, *_ in told)


def judged(path, ran, log, whole=True):
    """What one file with tests says about each scenario it names."""
    with open(os.path.join(ROOT, path)) as f:
        named = re.findall(r'^test "([A-Z]+-\d+) (.+)" \{', f.read(), re.M)
    # A failure names its test. If none is named, nothing ran, so nothing passed.
    # It may live in another file that this one also runs, which then reports it.
    blamed = re.findall(r"^(?:refused )?\S+\.([A-Z]+-\d+) .*(?:native|: )", log, re.M)
    return [(name, title, whole and bool(ours_passed(ran) or (blamed and name not in blamed)), log) for name, title in named]


def files_with_tests():
    """Every file with a numbered test, so a new one can never be forgotten. What is timed runs on its own."""
    found = []
    for path in sorted(glob.glob(os.path.join(ROOT, "app", "*.blood"))):
        with open(path) as f:
            if re.search(r'^test "[A-Z]+-\d+ ', f.read(), re.M):
                found.append(os.path.relpath(path, ROOT))
    return [path for path in found if path not in ALONE and path not in SQLSERVER]


def database_checks():
    """Every test that names a scenario, against the oldest and newest Postgres in the lab."""
    lab = run("bin/lab", "up", "pg94", "pg95", "pg96", "pg10", "pg11", "pg12", "pg13", "pg14", "pg16", "pg19", "my80", "my84", "my9", "ma106", "ma1011", "ma114", "ma118", "ma131", "ch24", "ch26", "tr484")
    results = []
    files = files_with_tests()

    def test(path):
        if path == "app/secret_tests.blood":
            return path, run(sys.executable, "tools/private.py")
        if path == "app/far_tests.blood":
            return path, run(sys.executable, "tools/private.py", "far")
        if path == "app/browser_tests.blood":
            return path, run(sys.executable, "tools/private.py", "browser")
        if path == "app/ways_tests.blood":
            return path, run(sys.executable, "tools/private.py", "ways")
        if path == "app/trust_tests.blood":
            return path, run(sys.executable, "tools/private.py", "trust")
        return path, run("sh", "-c", f". bin/env && blood test {path} --timeout=120")

    # The first starts servers again with other certificates. The second counts everything in a database where others make
    # their own tables for a moment. The third drops and makes again what others look at. They run by themselves, after the rest.
    alone = ["app/trust_tests.blood", "app/catalog_tests.blood", "app/objects_tests.blood"]
    # The compiler also runs NAME_tests.blood with NAME.blood. Both at once would make the same databases twice.
    pairs = {}
    for path in files:
        if path not in alone:
            pairs.setdefault(path.replace("_tests.blood", ".blood"), []).append(path)
    with concurrent.futures.ThreadPoolExecutor(6) as pool:
        done = [one for both in pool.map(lambda both: [test(path) for path in both], pairs.values()) for one in both]
        done += [test(path) for path in alone]
        for path, ran in done:
            log = lab.stderr + ran.stdout + ran.stderr
            if path == "app/secret_tests.blood":
                results.append(("SSH-03", "A tunnel never outlives the app", "SSH-03 pass" in ran.stdout, log))
            if path == "app/far_tests.blood":
                results.append(("FAR-07", "Nothing stays behind over there", "FAR-07 pass" in ran.stdout, log))
            if path == "app/ways_tests.blood":
                results.append(("NET-07", "A tunnel ends with everything it started", "NET-07 pass" in ran.stdout, log))
            results += judged(path, ran, log)
    return results


def main():
    began = time.time()
    os.makedirs(REPORT, exist_ok=True)
    # The pictures of every chart go here. A fresh copy of the project does not have it yet.
    os.makedirs(os.path.join(ROOT, "build", "boards"), exist_ok=True)
    known = scenarios()
    results = []

    # The first run fills the compiler's cache. Everything at once would compile the same code many times over.
    tests = run("bin/test")
    with concurrent.futures.ThreadPoolExecutor(2) as pool:
        checking = pool.submit(setup_checks)
        asking = pool.submit(database_checks)
        setup = checking.result() + asking.result()
    setup += library_checks()
    setup += misplaced_handlers()
    setup += clashing_names()
    setup += agents_can_too()
    setup += short_names()
    setup += ending_with_threads()
    setup += letters_at_every_size()
    setup += lines_both_ways()
    setup += changed_files()
    setup += speed_checks()
    setup += schedule_checks()
    setup += mariadb_checks()
    # After the program is built again, because some of it asks the program.
    with concurrent.futures.ThreadPoolExecutor(2) as pool:
        for some in [pool.submit(sqlserver_checks), pool.submit(convex_checks)]:
            setup += some.result()
    for name in sorted(UNIT_TESTS):
        results.append({"scenario": name, "name": known.get(name, name), "state": "pass" if ours_passed(tests) else "FAIL", "log": tests.stdout + tests.stderr})
    for name, title, passed, log in setup:
        results.append({"scenario": name, "name": title, "state": "pass" if passed else "FAIL", "log": log})

    measured = os.path.join(REPORT, "measure.json")
    if os.path.exists(measured):
        os.remove(measured)
    measure = run(sys.executable, "tools/measure.py", measured)
    with open(os.path.join(REPORT, "measure.log"), "w") as f:
        f.write(measure.stdout + measure.stderr)
    if os.path.exists(measured):
        with open(measured) as f:
            results += json.load(f)
    else:
        results.append({"scenario": "RUN-01", "name": "Measuring stopped early", "state": "FAIL", "log": measure.stdout + measure.stderr})

    ran = {r["scenario"] for r in results}
    for name in sorted(set(known) - ran - ON_GITHUB):
        results.append({"scenario": name, "name": known[name], "state": "FAIL", "log": "Written down, but nothing ran it."})
    for name in sorted(ran - set(known)):
        results.append({"scenario": name, "name": name, "state": "FAIL", "log": "Ran, but is not written down in tests/scenarios."})

    commit = run("git", "rev-parse", "--short", "HEAD").stdout.strip()
    changed = " with uncommitted changes" if run("git", "status", "--porcelain").stdout.strip() else ""
    count = {state: sum(1 for r in results if r["state"] == state) for state in ("pass", "gap", "FAIL")}
    summary = f"{count['pass']} passed, {count['FAIL']} failed, {count['gap']} known gaps"
    second = [r for r in results if r["state"] == "pass" and "second" in r]
    if second:
        summary += f", {len(second)} on a second try"

    lines = [f"# Regression run on {commit}{changed}", "", f"{summary}, in {time.time() - began:.0f} seconds.", "", "| Scenario | Check | Result |", "| --- | --- | --- |"]
    for r in sorted(results, key=lambda r: (r["state"] != "FAIL", r["scenario"])):
        value = f", {r['value']} {r['unit']} against {r['limit']}".replace("  ", " ") if "value" in r else ""
        lines.append(f"| {r['scenario']} | {r['name']} | {r['state']}{' on a second try' if 'second' in r else ''}{value} |")
    lines += ["", f"Not run here: {', '.join(sorted(ON_GITHUB))}. The workflows on GitHub run them."]
    if second:
        lines += ["", "## On a second try", "", "These failed while everything ran at once, and passed by themselves. One that is here again and again is worth a look.", ""]
        lines += [f"- {scenario}. {seen}" for scenario, seen in sorted({(r["scenario"], r["second"]) for r in second})]
    for r in results:
        if r["state"] == "FAIL" and r.get("log"):
            lines += ["", f"## {r['scenario']}", "", "```", r["log"].strip()[-4000:], "```"]
    with open(os.path.join(REPORT, "report.md"), "w") as f:
        f.write("\n".join(lines) + "\n")
    with open(os.path.join(REPORT, "report.json"), "w") as f:
        json.dump({"commit": commit + changed, "results": results}, f, indent=2)

    for r in results:
        if r["state"] != "pass":
            print(f"{r['state']:<5} {r['scenario']:<10} {r['name']}")
    print(summary)
    print("The full report is in build/regression/report.md")
    sys.exit(1 if count["FAIL"] else 0)


if __name__ == "__main__":
    main()
