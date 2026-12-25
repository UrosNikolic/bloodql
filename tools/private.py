"""Runs the tests of the keyring, SSH, proxies and client keys with all of these made only for this run."""

import contextlib
import os
import socket
import subprocess
import sys
import tempfile
import time

import proxies

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# Opens the key that is made for one run and thrown away after it.
PHRASE = "lab phrase"


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def running(words):
    return subprocess.run(["pgrep", "-f", words], capture_output=True, text=True).stdout.split()


def soon(true):
    until = time.time() + 3
    while time.time() < until:
        if true():
            return True
        time.sleep(0.05)
    return False


def nothing_left(home):
    """The tests end with tunnels open, just as an app that crashes does."""
    return soon(lambda: not running(f"ssh -F {home}/config"))


def killed_with_the_app(home):
    """A program that was started the way a tunnel is, by something that is then killed without a warning."""
    with open(f"{home}/app.c", "w") as f:
        f.write('#include "process.h"\n#include <unistd.h>\n'
                f'int main(void) {{ const char *a[] = {{ "tail", "-f", "{home}/known", 0 }}; start_program(a); pause(); }}\n')
    engines = os.path.join(ROOT, "app", "engines")
    subprocess.run(["cc", "-I", engines, "-o", f"{home}/app", f"{home}/app.c", f"{engines}/process.c"], check=True)
    app = subprocess.Popen([f"{home}/app"])
    began = soon(lambda: running(f"tail -f {home}/known"))
    app.kill()
    app.wait()
    return began and soon(lambda: not running(f"tail -f {home}/known") and not running("bloodql-guard"))


@contextlib.contextmanager
def ssh_server(home):
    """An SSH server that only this run can use, and an `ssh` of its own in `home`/bin that knows it under a few names."""
    for key, phrase in (("host", ""), ("person", ""), ("locked", PHRASE)):
        subprocess.run(["ssh-keygen", "-q", "-t", "ed25519", "-N", phrase, "-f", f"{home}/{key}"], check=True)
    port = free_port()
    allowed = "".join(open(f"{home}/{key}.pub").read() for key in ("person", "locked"))
    with open(f"{home}/host.pub") as f:
        host = f.read()
    files = {
        "allowed": allowed,
        "known": f"[127.0.0.1]:{port} {host}",
        "server": f"Port {port}\nListenAddress 127.0.0.1\nHostKey {home}/host\nAuthorizedKeysFile {home}/allowed\n"
                  f"StrictModes no\nUsePAM no\nPasswordAuthentication no\nPidFile none\nLogLevel ERROR\n",
        "config": f"Host bloodql-lab bloodql-code\n HostName 127.0.0.1\n Port {port}\n"
                  f"Host bloodql-refused\n HostName 127.0.0.1\n Port 1\n"
                  f"Host bloodql-locked\n HostName 127.0.0.1\n Port {port}\n IdentityFile {home}/locked\n"
                  f"Host bloodql-new\n HostName 127.0.0.1\n Port {port}\n HostKeyAlias new.example.com\n"
                  f"Host * !bloodql-locked\n IdentityFile {home}/person\n"
                  f"Host *\n IdentitiesOnly yes\n IdentityAgent none\n StrictHostKeyChecking ask\n UserKnownHostsFile {home}/known\n GlobalKnownHostsFile none\n",
    }
    for name, text in files.items():
        with open(f"{home}/{name}", "w") as f:
            f.write(text)
    os.mkdir(f"{home}/bin")
    # A server that wants a code from a phone needs the login service of the whole computer. So this one asks for the code itself.
    with open(f"{home}/bin/ssh", "w") as f:
        f.write(f"""#!/bin/sh
case "$*" in *bloodql-code)
    for i in 1 2 3; do
        code=$("$SSH_ASKPASS" "(ana@bloodql-code) Verification code: ") || exit 255
        [ "$code" = 123456 ] && break
        [ $i = 3 ] && echo "Permission denied (keyboard-interactive)." >&2 && exit 255
    done;;
esac
exec /usr/bin/ssh -F {home}/config "$@"
""")
    os.chmod(f"{home}/bin/ssh", 0o700)
    server = subprocess.Popen(["/usr/bin/sshd", "-D", "-e", "-f", f"{home}/server"], stderr=subprocess.DEVNULL)
    try:
        time.sleep(0.5)
        yield
    finally:
        server.terminate()
        server.wait()


def client_key(home):
    """A client certificate that the servers of the lab accept, whose key is locked with a passphrase."""
    ca = os.path.join(ROOT, "build", "lab", "certificates", "ca")
    for words in (["req", "-new", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256", "-subj", "/CN=ana", "-passout", f"pass:{PHRASE}", "-keyout", "client.key", "-out", "client.csr"],
                  ["x509", "-req", "-in", "client.csr", "-CA", f"{ca}.crt", "-CAkey", f"{ca}.key", "-set_serial", "7", "-days", "30", "-out", "client.crt"]):
        subprocess.run(["openssl", *words], check=True, capture_output=True, cwd=home)
    os.chmod(f"{home}/client.key", 0o600)


def ways(home):
    """Runs the tests of proxies and tunnels, and looks whether a program that made one is still there."""
    client_key(home)
    proxies.start()
    ran = with_keyring(home, "app/ways_tests.blood")
    print("NET-07 pass" if soon(lambda: not running("proxies.py (forward|work)")) else "NET-07 FAIL", flush=True)
    sys.exit(ran.returncode)


def with_keyring(home, tests):
    env = {**os.environ, "PATH": f"{home}/bin:{os.environ['PATH']}", "XDG_RUNTIME_DIR": home,
           "XDG_DATA_HOME": f"{home}/data", "XDG_CONFIG_HOME": f"{home}/config-home",
           "BLOODQL_LAB_TOOLS": os.path.join(ROOT, "tools"), "BLOODQL_LAB_CERTIFICATES": os.path.join(ROOT, "build", "lab", "certificates")}
    for name in ("DBUS_SESSION_BUS_ADDRESS", "GNOME_KEYRING_CONTROL", "SSH_AUTH_SOCK", "WAYLAND_DISPLAY", "DISPLAY"):
        env.pop(name, None)
    script = ("printf test | gnome-keyring-daemon --unlock --components=secrets >/dev/null 2>&1; "
              f". bin/env; blood test {tests}")
    return subprocess.run(["dbus-run-session", "--", "sh", "-c", script], cwd=ROOT, env=env, timeout=170)


def main():
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        os.chmod(home, 0o700)
        if sys.argv[1:] == ["ways"]:
            ways(home)
        with ssh_server(home):
            ran = with_keyring(home, "app/secret_tests.blood")
            print("SSH-03 pass" if nothing_left(home) and killed_with_the_app(home) else "SSH-03 FAIL", flush=True)
    sys.exit(ran.returncode)


if __name__ == "__main__":
    main()
