"""A server that hangs up in the middle of the encrypted greeting must not take BloodQL with it."""
import json
import os
import select
import socket
import subprocess
import sys
import tempfile
import threading
import time

import lab

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def proxy(port, most, hard):
    """Passes everything on to a real server, but only `most` bytes of what it answers."""
    listener = socket.create_server(("127.0.0.1", 0))

    def carry():
        while True:
            try:
                near, _ = listener.accept()
            except OSError:
                return
            far = socket.create_connection(("127.0.0.1", port))
            left = most
            try:
                while left > 0:
                    for one in select.select([near, far], [], [])[0]:
                        data = one.recv(65536 if one is near else min(left, 4096))
                        if not data:
                            left = 0
                        elif one is near:
                            far.sendall(data)
                        else:
                            near.sendall(data)
                            left -= len(data)
                if hard:
                    near.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, b"\1\0\0\0\0\0\0\0")
            except OSError:
                pass
            near.close()
            far.close()

    threading.Thread(target=carry, daemon=True).start()
    return listener


def silent(program):
    """Seconds until a server that takes the connection and then says nothing is given up."""
    began = time.time()
    try_one(socket.create_server(("127.0.0.1", 0)), program)
    return time.time() - began


def try_one(listener, program):
    with tempfile.TemporaryDirectory(prefix="bloodql-hangup-") as home:
        with open(f"{home}/connections.toml", "w") as f:
            f.write(f'[[connection]]\nid = "a"\nname = "cut"\nengine = "postgres"\nlabel = "local"\nchanges = "never"\nagents = "read"\nhost = "127.0.0.1"\nport = "{listener.getsockname()[1]}"\ndatabase = "shop"\nuser = "postgres"\nencryption = "required"\n')
        env = {k: v for k, v in os.environ.items() if k != "PGSSLROOTCERT"}
        env.update(BLOODQL_HOME=home, PGPASSWORD=lab.PASSWORD, HOME=home)
        ask = json.dumps({"jsonrpc": "2.0", "id": 1, "method": "tools/call", "params": {"name": "test_connection", "arguments": {"connection": "cut"}}})
        try:
            done = subprocess.run([program, "mcp"], input=ask + "\n", env=env, capture_output=True, text=True, timeout=20)
            code, said = done.returncode, done.stdout
        except subprocess.TimeoutExpired:
            code, said = "no end", ""
    listener.close()
    return code, said

def check(program, step=40):
    """How many places were tried, and those where the program fell over or said nothing."""
    bad = []
    from concurrent.futures import ThreadPoolExecutor

    places = [(most, hard) for hard in (False, True) for most in range(1, 3000, step)]
    with ThreadPoolExecutor(6) as many:
        answers = list(many.map(lambda one: try_one(proxy(56419, *one), program), places))
    for (most, hard), (code, said) in zip(places, answers):
        if code != 0 or '"id":1' not in said or "transaction is open" in said:
            bad.append(f"{most} bytes{', hard' if hard else ''} ended with {code}")
    return len(places), bad


if __name__ == "__main__":
    count, bad = check(sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "build", "bloodql"))
    print(f"{count} places, {len(bad)} bad", *bad, sep="\n")
    print(f"a silent server is given up after {silent(sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'build', 'bloodql')):.1f} seconds")
    sys.exit(1 if bad else 0)
