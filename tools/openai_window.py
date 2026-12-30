"""The assistant on OpenAI, in the window and over an encrypted line to api.openai.com. That name leads to a pretend server here:
the whole check runs in a network of its own that ends at this computer, so nothing can reach the real one."""
import json
import os
import re
import sqlite3
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)


def alone():
    """Starts this file again where only this computer exists, and where the certificate of the pretend server is trusted."""
    with tempfile.TemporaryDirectory(prefix="bloodql-openai-") as folder:
        def openssl(*arguments):
            subprocess.run(["openssl", *arguments], check=True, capture_output=True, cwd=folder)

        curve = ["-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256", "-nodes"]
        openssl("req", "-x509", *curve, "-days", "2", "-subj", "/CN=Pretend", "-keyout", "ca.key", "-out", "ca.crt", "-addext", "basicConstraints=critical,CA:TRUE")
        with open(os.path.join(folder, "names"), "w") as f:
            f.write("subjectAltName=DNS:api.openai.com\nbasicConstraints=CA:FALSE\n")
        openssl("req", "-new", *curve, "-subj", "/CN=api.openai.com", "-keyout", "one.key", "-out", "one.csr")
        openssl("x509", "-req", "-in", "one.csr", "-CA", "ca.crt", "-CAkey", "ca.key", "-CAcreateserial", "-extfile", "names", "-out", "one.crt", "-days", "2")
        with open(os.path.join(folder, "hosts"), "w") as f:
            f.write("127.0.0.1 localhost api.openai.com\n")
        # Otherwise a service outside of this network would be asked for the name first.
        with open(os.path.join(folder, "order"), "w") as f:
            f.write("passwd: files\ngroup: files\nhosts: files\n")
        inside = 'ip link set lo up && mount --bind "$1/hosts" /etc/hosts && mount --bind "$1/order" /etc/nsswitch.conf && exec "$2" -B "$3" inside "$1"'
        return subprocess.run(["unshare", "-rmn", "--fork", "--kill-child", "sh", "-c", inside, "sh", folder, sys.executable, os.path.abspath(__file__)],
                              env={**os.environ, "SSL_CERT_FILE": os.path.join(folder, "ca.crt")}).returncode


def inside(certificates):
    import measure
    import pretend_model

    pretend_model.start(443, (os.path.join(certificates, "one.crt"), os.path.join(certificates, "one.key")))
    model = pretend_model.Server
    with tempfile.TemporaryDirectory(prefix="bloodql-", ignore_cleanup_errors=True) as folder:
        display = measure.Display(folder)
        try:
            window(measure, model, display, measure.Mouse(display))
        finally:
            display.close()
    return 0 if all(state == "pass" for state in told) else 1


told = []


def confirm(name, title, passed, seen=""):
    told.append("pass" if passed else "FAIL")
    print(f"{name} {told[-1]} {title}" + ("" if passed else f": {str(seen)[:1500]}"), flush=True)


def window(measure, model, display, mouse):
    h = measure.Hands(display, mouse, "")
    path = os.path.join(h.home, "clinic.db")
    with sqlite3.connect(path) as db:
        db.execute("create table patients (id integer primary key, status text, started_at text)")
        db.executemany("insert into patients (status) values (?)", [("done",)] * 40)
    h.start_file(path)
    listed = os.path.join(h.home, "connections.toml")
    with open(listed) as f:
        text = f.read()
    with open(listed, "w") as f:
        f.write(re.sub(r"^assistant.*\n", "", text, flags=re.M).rstrip() + '\nassistant = "ask"\n')
    # A keyring that has the key of this one server and nothing else.
    tool = os.path.join(display.folder, "tools", "secret-tool")
    os.makedirs(os.path.dirname(tool), exist_ok=True)
    with open(tool, "w") as f:
        f.write('#!/bin/sh\nfor a; do last=$a; done\n[ "$1" = lookup ] && [ "$last" = "assistant api.openai.com" ] && printf sk-pretend\n')
    os.chmod(tool, 0o755)
    display.env["PATH"] = f"{os.path.dirname(tool)}:{display.env['PATH']}"
    cache = os.path.join(h.home, "openai-chat.json")

    def key(*what):
        subprocess.run(["wtype", "-s", "120", *what, *([] if what[0] == "--" else ["-s", "80"])], env=display.env, check=True)
        time.sleep(0.15)

    def settings(name):
        with open(os.path.join(h.home, "settings.toml"), "w") as f:
            f.write(f'version = "seen"\nupdates = false\nassistant = "openai"\nassistant_model = "{name}"\nassistant_effort = "high"\n')

    def ask(text, more, shows):
        before = len(model.got)
        key("--", text)
        key("-k", "Return")
        end = time.time() + 12
        while len(model.got) < before + more and time.time() < end:
            time.sleep(0.05)
        seen = h.sees(shows, 8)
        time.sleep(0.4)
        return seen, model.got[before:], model.paths[before:]

    def opened(run):
        h.sees("Hands", 10)
        h.press("Hands")
        h.sees("patients", 10)
        for _ in range(3):  # A key that comes while the window still starts goes nowhere.
            time.sleep(0.6)
            key("-M", "ctrl", "-k", "j", "-m", "ctrl")
            if h.sees("Send", 4):
                break
        else:
            raise RuntimeError("The assistant did not open. " + h.words()[-300:])
        time.sleep(0.4)

    try:
        settings("gpt-6.3-astra")
        with measure.Run(display, "--empty") as run:
            opened(run)
            seen, _, paths = ask("hi", 1, "A patient is one row")
            h.look("openai-hi")
            confirm("TALK-33", "The newest model answers hi, over an encrypted line", seen and paths == ["/v1/responses"], (paths, model.refused, h.words()[-600:]))
            seen, got, paths = ask("explain select * from patients", 2, "Done.")
            thinks = got and got[0][1].get("reasoning") == {"effort": "high"}
            confirm("TALK-33", "It thinks and uses a tool in one answer, and everything goes back as it was said", seen and thinks and set(paths) == {"/v1/responses"} and not model.refused, (paths, model.refused, h.words()[-600:]))
            seen, got, _ = ask("make a board", 3, "It has the number of patients")
            h.look("openai-board")
            confirm("TALK-33", "Two tools after each other work in a longer conversation", seen and len(got) == 3 and not model.refused, (model.refused, h.words()[-600:]))
            seen, _, _ = ask("break this answer", 1, "broke off")
            confirm("TALK-33", "An answer that breaks off says so", seen and run.alive(), h.words()[-600:])
            confirm("TALK-33", "Nothing is noted down for a model that takes the new way", not os.path.exists(cache))
        model.said.clear()
        settings("old-model")
        for time_ in ("first", "later"):
            model.refused.clear()
            with measure.Run(display, "--empty") as run:
                opened(run)
                wants = 2 if time_ == "first" else 1
                seen, _, paths = ask("what is a patient", wants, "A patient is one row")
                h.look(f"openai-old-{time_}")
                if time_ == "first":
                    with open(cache) as f:
                        kept = f.read()
                    confirm("TALK-33", "An older model is asked the old way after OpenAI refused the new one", seen and paths == ["/v1/responses", "/v1/chat/completions"], (paths, model.refused, h.words()[-600:]))
                    confirm("TALK-33", "Only the name of that model is noted down", json.loads(kept) == {"chat": [{"name": "old-model", "effort": "high"}]}, kept)
                else:
                    confirm("TALK-33", "After a restart it is asked the old way at once", seen and paths == ["/v1/chat/completions"] and run.alive(), (paths, model.refused, h.words()[-600:]))
    finally:
        h.close()


if __name__ == "__main__":
    sys.exit(inside(sys.argv[2]) if sys.argv[1:2] == ["inside"] else alone())
