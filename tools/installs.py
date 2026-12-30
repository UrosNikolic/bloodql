"""Installs the Linux packages on the systems they are for, uses them and takes them away again. Needs Docker.

    python3 tools/installs.py                 every system at once
    python3 tools/installs.py fedora          only those whose name has this in it
"""
import concurrent.futures
import os
import subprocess
import sys

import systems

DEB = "apt-get update -q >/dev/null && apt-get install -yq --no-install-recommends /files/BloodQL-linux-x86_64.deb >/tmp/said 2>&1 || { tail -5 /tmp/said; exit 1; }"
DEB_OUT = "apt-get purge -yq bloodql >/dev/null 2>&1"
# The package carries no signature of its own. The checksum of the download is the check.
RPM = "dnf install -yq --nogpgcheck --setopt=install_weak_deps=False /files/BloodQL-linux-x86_64.rpm >/tmp/said 2>&1 || { tail -5 /tmp/said; exit 1; }"
RPM_OUT = "dnf remove -yq bloodql >/dev/null 2>&1"
# openSUSE's servers now and then hand out a list without a library every desktop has. Then it asks again, and only then.
ZYPP = """into() { zypper -nq install --no-recommends --allow-unsigned-rpm /files/BloodQL-linux-x86_64.rpm >/tmp/said 2>&1; }
for try in 1 2 3; do into && break; grep -q 'nothing provides' /tmp/said || break; sleep 20; zypper -nq refresh --force >/dev/null 2>&1; done
rpm -q bloodql >/dev/null || into || { grep -iE 'problem|provide|require' /tmp/said; tail -5 /tmp/said; grep VERSION_ID /etc/os-release; zypper -nq repos -u; zypper -n refresh --force 2>&1 | tail -8; zypper -n search --details fontconfig 2>&1 | tail -12; zypper -n search --provides --match-exact 'libfontconfig.so.1()(64bit)' 2>&1 | tail -5; exit 1; }"""
ZYPP_OUT = "zypper -nq remove bloodql >/dev/null 2>&1"
PACMAN = """pacman -Syu --noconfirm --needed base-devel namcap >/tmp/said 2>&1 || { tail -5 /tmp/said; exit 1; }
useradd -m maker && install -d -o maker /tmp/make && cp /files/arch/PKGBUILD /tmp/make/ && cp /files/BloodQL-linux-x86_64.tar.gz /tmp/make/bloodql-bin-$(sed -n 's/^pkgver=//p' /files/arch/PKGBUILD).tar.gz
chown -R maker /tmp/make && cd /tmp/make && bash -c '. ./PKGBUILD && pacman -S --noconfirm --needed "${depends[@]}"' >/tmp/said 2>&1 || { tail -5 /tmp/said; exit 1; }
su maker -c 'makepkg -f' >/tmp/said 2>&1 || { tail -15 /tmp/said; exit 1; }
su maker -c 'namcap PKGBUILD *.pkg.tar*' | grep ' E: ' && echo "namcap has something to say"
pacman -U --noconfirm *.pkg.tar* >/dev/null 2>&1; cd /"""
PACMAN_OUT = "pacman -Rns --noconfirm bloodql-bin >/dev/null 2>&1"

SYSTEMS = {
    "ubuntu:22.04": (DEB, DEB_OUT, "file"),
    "ubuntu:24.04": (DEB, DEB_OUT, "file"),
    "debian:12": (DEB, DEB_OUT, "file"),
    "debian:13": (DEB, DEB_OUT, "file"),
    "fedora:42": (RPM, RPM_OUT, "file"),
    "fedora:latest": (RPM, RPM_OUT, "file"),
    "opensuse/leap:16.0": (ZYPP, ZYPP_OUT, "file"),
    "opensuse/tumbleweed": (ZYPP, ZYPP_OUT, "file"),
    "archlinux:latest": (PACMAN, PACMAN_OUT, "manager"),
}

USE = """
said="$(bloodql --version)"; [ "$said" = "BloodQL VERSION" ] || { echo "It says $said"; exit 1; }
lost="$(ldd /usr/lib/bloodql/bloodql /usr/lib/bloodql/lib/*.so | grep 'not found' || true)"; [ -z "$lost" ] || { echo "$lost"; exit 1; }
[ "$(cat /usr/lib/bloodql/package.txt)" = "KIND" ] || { echo "package.txt is wrong"; exit 1; }
for f in applications/bloodql.desktop icons/hicolor/512x512/apps/bloodql.png icons/hicolor/scalable/apps/bloodql.svg; do [ -s "/usr/share/$f" ] || { echo "$f is missing"; exit 1; }; done
grep -q '^Exec=bloodql %u$' /usr/share/applications/bloodql.desktop || { echo "The menu starts something else"; exit 1; }
[ "$(stat -c '%U %a' /usr/lib/bloodql/bloodql)" = "root 755" ] || { echo "The program belongs to somebody else"; exit 1; }
# An agent starts it like this.
asked='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"t","version":"1"}}}'
answer="$(echo "$asked" | HOME=/tmp/home timeout 10 bloodql mcp 2>&1 | head -1)"
case "$answer" in *'"serverInfo"'*) ;; *) echo "An agent hears $answer"; exit 1 ;; esac
# One encrypted line, beside the OpenSSL settings of the system and beside ones that leave it nothing to work with.
mkdir -p /tmp/far/queries; echo 'select 1' >/tmp/far/queries/one.sql
printf '[[connection]]\nid = "far"\nname = "far"\nengine = "clickhouse"\nlabel = "local"\nterminal = true\nhost = "bloodql.com"\nport = "443"\nuser = "nobody"\nencryption = "required"\n' >/tmp/far/connections.toml
printf 'openssl_conf = a\n[a]\nproviders = b\n[b]\nelsewhere = c\n[c]\nactivate = 1\n' >/tmp/other.cnf
line() { said_there="$(BLOODQL_HOME=/tmp/far timeout 30 bloodql query one --on far 2>&1 </dev/null)"; case "$said_there" in *"did not answer the way ClickHouse does"*) ;; *) echo "An encrypted line says $said_there"; exit 1 ;; esac; }
line; export OPENSSL_CONF=/tmp/other.cnf; line; unset OPENSSL_CONF
"""
GONE = """
for f in /usr/lib/bloodql /usr/bin/bloodql /usr/share/applications/bloodql.desktop /usr/share/icons/hicolor/512x512/apps/bloodql.png /usr/share/metainfo/io.github.urosnikolic.bloodql.metainfo.xml; do [ ! -e "$f" ] || { echo "$f is still there"; exit 1; }; done
"""


def tried(name):
    into, out, kind = SYSTEMS[name]
    script = f"set -u\nmkdir -p /tmp/home\n{into}\n{USE.replace('VERSION', systems.version()).replace('KIND', kind)}\ngrep PRETTY_NAME /etc/os-release; echo \"$said $answer\" | cut -c1-200\n{out}\n{GONE}\necho fine"
    try:
        done = subprocess.run(["docker", "run", "--rm", "-i", "-v", f"{systems.OUT}:/files:ro", name, "bash", "-s"], input=script, capture_output=True, text=True, timeout=600)
    except subprocess.TimeoutExpired:
        return name, "it took more than ten minutes"
    lines = done.stdout.strip().splitlines()
    # Everything it said is kept, so that somebody can look at it later.
    systems.write(f"{systems.ROOT}/build/installs/{name.replace('/', '-').replace(':', '-')}.txt", done.stdout + done.stderr)
    return name, "" if done.returncode == 0 and lines and lines[-1] == "fine" else (done.stdout + done.stderr)[-4000:]


def main():
    wanted = [n for n in SYSTEMS if not sys.argv[1:] or any(a in n for a in sys.argv[1:])]
    failed = 0
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        for name, why in pool.map(tried, wanted):
            failed += bool(why)
            print(f"INSTALL-01 {'FAIL' if why else 'pass'} Installs, runs and goes away again on {name}{': ' + why if why else ''}", flush=True)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
