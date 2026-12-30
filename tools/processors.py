"""The program on older processors, played by an emulator. With `quick` it only says its version, which is what GitHub checks."""
import json
import os
import resource
import shutil
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
APP = os.environ.get("BLOODQL_PROGRAM") or os.path.join(ROOT, "build", "bloodql")
EMULATOR = shutil.which("qemu-x86_64-static") or shutil.which("qemu-x86_64")
# The first 64-bit one there was, one of 2008 and one of 2012, the last without BMI2 and AVX2.
PROCESSORS = {"qemu64": "any 64-bit processor", "Nehalem": "a processor of 2008", "IvyBridge": "a processor of 2012"}
# A driver that draws without a graphics card. The emulator cannot reach a real one.
DRIVERS = ["/usr/lib/chromium/libvk_swiftshader.so", "/usr/lib/libvulkan_lvp.so", "/usr/lib/x86_64-linux-gnu/libvulkan_lvp.so"]
LIBRARIES = {"LD_LIBRARY_PATH": os.path.join(ROOT, "vendor", "wgpu", "lib")}
failed = 0


def check(name, title, good, about=""):
    global failed
    failed += 0 if good else 1
    print(f"{name} {'pass' if good else 'FAIL'} {title}{'' if good else f': {about}'}", flush=True)


def on(processor, *arguments, **more):
    return subprocess.run([EMULATOR, "-cpu", processor, APP, *arguments], capture_output=True, text=True, timeout=100, **more)


def starts():
    for processor, name in PROCESSORS.items():
        ran = on(processor, "--version", env={**os.environ, **LIBRARIES})
        check("INSTALL-08", f"It starts on {name}", ran.returncode == 0 and ran.stdout.startswith("BloodQL "), ran.stdout[-200:] + ran.stderr[-300:])


def asks():
    """One query to every kind of database, over encrypted lines where the test server has one, and one file of each kind."""
    import lab

    def server(name, engine, port, user, more="", password=lab.PASSWORD):
        return (f'\n[[connection]]\nid = "{name}"\nname = "{name}"\nengine = "{engine}"\nlabel = "local"\nterminal = true\nhost = "127.0.0.1"\nport = "{port}"\nuser = "{user}"\n'
                f'password_from = "printf {password}"\n{more}')

    with tempfile.TemporaryDirectory(prefix="bloodql-old-") as home:
        os.makedirs(f"{home}/queries")
        with open(f"{home}/connections.toml", "w") as f:
            f.write(f'[[connection]]\nid = "file"\nname = "file"\nengine = "sqlite"\nlabel = "local"\nterminal = true\nfile = "{home}/a.db"\n')
            f.write(server("postgres", "postgres", lab.SERVERS["pg19"][0], "postgres", 'database = "postgres"\nencryption = "off"\n'))
            f.write(server("mysql", "mysql", lab.SERVERS["my9"][0], "root", 'encryption = "required"\n'))
            f.write(server("clickhouse", "clickhouse", lab.SERVERS["ch26"][0], "default", 'encryption = "off"\n'))
            f.write(server("sqlserver", "sqlserver", lab.SERVERS["ms25"][0], "sa", 'database = "master"\nencryption = "required"\n', "Lab-only-1"))
        with open(f"{home}/a.db", "wb"):
            pass
        # SQL Server only keeps every letter in a text that starts with an N.
        texts = {"one": "select 40 + 2 as n, 'šećer' as word", "sqlserver": "select 40 + 2 as n, N'šećer' as word", "many": "with recursive r(n) as (select 1 union all select n + 1 from r where n < 5000) select n, 'name ' || n as name, n * 1.5 as part from r"}
        for name, sql in texts.items():
            with open(f"{home}/queries/{name}.sql", "w") as f:
                f.write(sql + "\n")
        env = {**os.environ, **LIBRARIES, "BLOODQL_HOME": home}
        for name in ("postgres", "mysql", "clickhouse", "sqlserver"):
            ran = on("IvyBridge", "query", name if name in texts else "one", "--on", name, "--as", "csv", env=env)
            check("INSTALL-08", f"A processor of 2012 asks {name}", ran.stdout.splitlines() == ["n,word", "42,šećer"], ran.stdout[-200:] + ran.stderr[-300:])
        for kind in ("csv", "json", "xlsx", "parquet"):
            old = on("IvyBridge", "query", "many", "--on", "file", "--as", kind, "--to", f"{home}/old.{kind}", env=env)
            new = subprocess.run([APP, "query", "many", "--on", "file", "--as", kind, "--to", f"{home}/new.{kind}"], env=env, capture_output=True, text=True)
            same = old.returncode == new.returncode == 0 and open(f"{home}/old.{kind}", "rb").read() == open(f"{home}/new.{kind}", "rb").read()
            check("INSTALL-08", f"A {kind} file from there is the same to the letter", same, old.stderr[-300:] + new.stderr[-300:])


def opens():
    import measure
    driver = next((one for one in DRIVERS if os.path.exists(one)), None)
    if not driver:
        return check("INSTALL-08", "Something can draw without a graphics card", False, "none of " + ", ".join(DRIVERS))
    with tempfile.TemporaryDirectory(prefix="bloodql-", ignore_cleanup_errors=True) as folder:
        with open(f"{folder}/driver.json", "w") as f:
            json.dump({"file_format_version": "1.0.0", "ICD": {"library_path": driver, "api_version": "1.3.0"}}, f)
        display = measure.Display(folder)
        env = {**display.env, **LIBRARIES, "WAYLAND_DEBUG": "client", "VK_DRIVER_FILES": f"{folder}/driver.json", "VK_ICD_FILENAMES": f"{folder}/driver.json"}
        shown = {}
        try:
            for way in ("here", "IvyBridge"):
                start = f"{folder}/{way}"
                with open(start, "w") as f:
                    f.write(f'#!/bin/sh\nexec {"" if way == "here" else f"{EMULATOR} -cpu {way} "}"{APP}" "$@"\n')
                os.chmod(start, 0o755)
                before, measure.APP = measure.APP, start
                try:
                    with measure.Run(display, "--rows", "1000", env=env) as run:
                        end = time.time() + 60
                        while time.time() < end and run.process.poll() is None and len(run.frames()) < 4:
                            time.sleep(0.3)
                        time.sleep(2)
                        shown[way] = display.picture() if run.alive() else None
                finally:
                    measure.APP = before
        finally:
            display.close()
        check("INSTALL-08", "The window opens on a processor of 2012 and looks the same", shown["here"] and shown["IvyBridge"] and shown["here"].pixels == shown["IvyBridge"].pixels, "it ended or looks different")


if __name__ == "__main__":
    if not EMULATOR:
        sys.exit("This needs qemu-x86_64-static, the emulator for programs of one processor.")
    # A program that ends on the emulator would leave its whole memory behind as a file.
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    starts()
    if "quick" not in sys.argv:
        asks()
        opens()
    sys.exit(1 if failed else 0)
