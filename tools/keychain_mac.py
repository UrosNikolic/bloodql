"""Tries on a Mac that a password stays readable when the app is another build, as it is after every update.

It uses a Keychain of its own and puts the old one back. Run by GitHub, since it needs a Mac."""
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
KEYS = "/usr/bin/security"
bad = []


def check(what, good, saw=""):
    print(f"{'pass' if good else 'FAIL'}  RING-04    {what}{'' if good else f', saw {saw!r}'}", flush=True)
    if not good:
        bad.append(what)


def tell(*words):
    return subprocess.run([KEYS, *words], capture_output=True, text=True, check=True).stdout


def build(folder, name):
    out = os.path.join(folder, name)
    with open(out + ".c", "w") as f:
        f.write('#include "engine.h"\n#include <stdlib.h>\n'
                "void result_fail(Result *r, uint32_t status, const char *message) { (void)r; (void)status; (void)message; }\n"
                "void result_columns(Result *r, uint32_t n) { (void)r; (void)n; }\n"
                "void result_value(Result *r, const char *data, size_t len, bool null) { (void)r; (void)data; (void)len; (void)null; }\n"
                "char *copy_text(const char *s) { return strdup(s); }\n"
                "void secret_wipe(char *text) { free(text); }\n")
    engines = os.path.join(ROOT, "app", "engines")
    subprocess.run(["clang", "-std=gnu17", "-Wno-deprecated-declarations", f'-DBUILD="{name}"', "-I", engines, "-I", os.path.join(ROOT, "app", "vendor", "include"), "-include", "string.h",
                    os.path.join(engines, "keyring.c"), os.path.join(engines, "process.c"), os.path.join(ROOT, "tools", "keychain_mac.c"), out + ".c",
                    "-framework", "CoreFoundation", "-framework", "Security", "-o", out], check=True)
    subprocess.run(["codesign", "--force", "--sign", "-", out], check=True, capture_output=True)
    return lambda *words: subprocess.run([out, *words], capture_output=True, text=True, timeout=20)


def main():
    with tempfile.TemporaryDirectory(prefix="bloodql-") as folder:
        first, second = build(folder, "first"), build(folder, "second")
        ring = os.path.join(folder, "try.keychain-db")
        before = tell("default-keychain").strip().strip('"')
        lists = re.findall(r'"([^"]+)"', tell("list-keychains", "-d", "user"))
        tell("create-keychain", "-p", "try", ring)
        try:
            tell("unlock-keychain", "-p", "try", ring)
            tell("list-keychains", "-d", "user", "-s", ring, *lists)
            tell("default-keychain", "-s", ring)

            first("old-save", "old", "from before")
            check("The build that saved a password the old way reads it", first("old-read", "old").returncode == 0)
            said = second("old-read", "old")
            check("Another build would have to ask the person for it", said.returncode != 0, said.stdout)

            for name, secret in [("plain", "correct horse"), ("signs", "a\"b\\c'd $HOME `x` %s;"), ("letters", "šećer 密碼 🩸"), ("digits", "68656c6c6f"), ("marked", "hex:6869"), ("long", "k" * 900), ("empty", "")]:
                saved = first("save", name, secret).returncode
                got = second("read", name)
                check(f"Another build reads the {name} one without asking", saved == 0 and got.returncode == 0 and got.stdout == secret, (saved, got.returncode, got.stdout[:60]))
            check("A changed one replaces the first", second("save", "plain", "new one").returncode == 0 and first("read", "plain").stdout == "new one")
            check("One that is too long is refused and the first stays", first("save", "plain", "k" * 3000).returncode == 1 and first("read", "plain").stdout == "new one")

            check("One from before is read", first("read", "old").stdout == "from before")
            got = second("read", "old")
            check("And has moved, so that another build reads it too", got.stdout == "from before", (got.returncode, got.stdout))
            check("Nothing is left in the old place", first("old-read", "old").returncode != 0)

            check("One that is not there is not found", first("read", "nobody").returncode == 1)
            check("Forgetting one that is not there is fine", first("delete", "nobody").returncode == 0)
            check("A forgotten one is gone", second("delete", "plain").returncode == 0 and first("read", "plain").returncode == 1)
        finally:
            tell("default-keychain", "-s", before)
            tell("list-keychains", "-d", "user", "-s", *lists)
            tell("delete-keychain", ring)
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
