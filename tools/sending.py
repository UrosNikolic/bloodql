"""Schedules that send, against a web server and a mail server on this computer with a certificate made for the test."""
import base64
import concurrent.futures
import email
import email.policy
import http.server
import json
import os
import socketserver
import sqlite3
import ssl
import subprocess
import sys
import tempfile
import threading

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
failed = 0


def check(name, title, good, about=""):
    global failed
    failed += 0 if good else 1
    print(f"{name} {'pass' if good else 'FAIL'} {title}{'' if good else f': {about}'}")


class Hook(http.server.BaseHTTPRequestHandler):
    got = []
    tries = {}

    def do_POST(self):
        body = self.rfile.read(int(self.headers["Content-Length"]))
        Hook.got.append((self.path, self.headers, body))
        Hook.tries[self.path] = Hook.tries.get(self.path, 0) + 1
        code = 302 if self.path.startswith("/moved") else 404 if self.path.startswith("/gone") else 503 if self.path.startswith("/busy") and Hook.tries[self.path] == 1 else 204
        self.send_response(code)
        if code == 302:
            self.send_header("Location", "/elsewhere")
        self.end_headers()

    def log_message(self, *args):
        pass


class Mail(socketserver.StreamRequestHandler):
    """Just enough of a mail server. It says nothing of STARTTLS when `plain` is set."""
    got = []
    context = None

    def handle(self):
        def say(text):
            self.wfile.write(text.encode() + b"\r\n")
            self.wfile.flush()
        said, safe, let_in = {}, False, False
        say("220 test")
        while line := self.rfile.readline():
            text = line.decode().rstrip("\r\n")
            word = text.split(" ")[0].upper()
            if word == "EHLO":
                say("250-test")
                say("250 AUTH PLAIN")
            elif word == "STARTTLS":
                say("220 go")
                self.request = Mail.context.wrap_socket(self.request, server_side=True)
                self.rfile, self.wfile, safe = self.request.makefile("rb"), self.request.makefile("wb"), True
            elif word == "AUTH":
                let_in = base64.b64decode(text.split(" ")[2]) == b"\0ana@example.com\0p'w \\x"
                say("235 ok" if let_in else "535 5.7.8 Wrong password")
            elif word in ("MAIL", "RCPT"):
                said[word] = text
                say("250 ok" if let_in else "530 sign in first")
            elif word == "DATA":
                say("354 go on")
                data = b""
                while (one := self.rfile.readline()) not in (b".\r\n", b""):
                    data += one[1:] if one.startswith(b".") else one
                Mail.got.append((safe, said, data))
                say("250 ok")
            elif word == "QUIT":
                say("221 bye")
                return


class Threads(socketserver.ThreadingTCPServer):
    daemon_threads = True


def main():
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        for name in ("good", "bad"):
            subprocess.run(["openssl", "req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256", "-nodes", "-days", "2", "-subj", "/CN=localhost", "-addext", "subjectAltName=DNS:localhost", "-keyout", f"{home}/{name}.key", "-out", f"{home}/{name}.pem"], check=True, capture_output=True)

        def served(kind, handler, cert=None):
            server = kind(("127.0.0.1", 0), handler)
            if cert:
                context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
                context.load_cert_chain(f"{home}/{cert}.pem", f"{home}/{cert}.key")
                server.socket = context.wrap_socket(server.socket, server_side=True)
            server.handle_error = lambda *args: None
            threading.Thread(target=server.serve_forever, daemon=True).start()
            return server.server_address[1]

        Mail.context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        Mail.context.load_cert_chain(f"{home}/good.pem", f"{home}/good.key")
        web, stranger, mail = served(http.server.ThreadingHTTPServer, Hook, "good"), served(http.server.ThreadingHTTPServer, Hook, "bad"), served(Threads, Mail)
        secrets = {"mail": "p'w \\x", "webhook-hook": f"https://localhost:{web}/in?key=s3cret", "webhook-moved": f"https://localhost:{web}/moved", "webhook-gone": f"https://localhost:{web}/gone/s3cret", "webhook-busy": f"https://localhost:{web}/busy", "webhook-stranger": f"https://localhost:{stranger}/in", "webhook-open": "http://example.com/in", "webhook-odd": "https://localhost\r\nX: y/in"}
        for folder in ("bin", "secrets", "config/queries", "config/boards"):
            os.makedirs(f"{home}/{folder}")
        for name, value in secrets.items():
            with open(f"{home}/secrets/{name}", "w", newline="") as f:
                f.write(value)
        # Stand-ins, so neither the real keyring nor the real screen is touched.
        with open(f"{home}/bin/secret-tool", "w") as f:
            f.write(f'#!/bin/sh\n[ "$1" = lookup ] || exit 1\nfor last; do :; done\ncat "{home}/secrets/$last"\n')
        with open(f"{home}/bin/notify-send", "w") as f:
            f.write("#!/bin/sh\n")
        for name in ("secret-tool", "notify-send"):
            os.chmod(f"{home}/bin/{name}", 0o755)
        db = sqlite3.connect(f"{home}/shop.db")
        db.executescript("create table orders(id integer, note text); insert into orders values (1, 'žuto, \"x\"'), (2, '.')")
        db.close()
        with open(f"{home}/config/connections.toml", "w") as f:
            f.write(f'[[connection]]\nid = "shop"\nname = "shop"\nengine = "sqlite"\nfile = "{home}/shop.db"\n')
        with open(f"{home}/config/queries/Žute.sql", "w") as f:
            f.write("select * from orders order by id")
        with open(f"{home}/config/boards/Shop.board", "w") as f:
            f.write('number "Orders" { sql select count(*) from orders\n}\n')
        with open(f"{home}/config/schedules.toml", "w") as f:
            for name in ("hook", "moved", "gone", "busy", "stranger", "open", "odd"):
                f.write(f'[[schedule]]\nid = "{name}"\nquery = "Žute"\nconnection = "shop"\ncron = "0 9 * * *"\nthen = "webhook"\nagain = "{1 if name == "busy" else 0}"\n')
            for name, what in (("mail", 'query = "Žute"'), ("report", 'board = "Shop"\nform = "pdf"')):
                f.write(f'[[schedule]]\nid = "{name}"\n{what}\nconnection = "shop"\ncron = "0 9 * * *"\nthen = "email"\nto = "boss@example.com"\nagain = "0"\n')
        env = dict(os.environ, BLOODQL_HOME=f"{home}/config", HOME=home, SSL_CERT_FILE=f"{home}/good.pem", PATH=f"{home}/bin:{os.environ['PATH']}")

        def settings(user="ana@example.com"):
            with open(f"{home}/config/settings.toml", "w") as f:
                f.write(f'mail_host = "localhost"\nmail_port = "{mail}"\nmail_user = "{user}"\nmail_from = "bloodql@example.com"\n')

        def run(name):
            done = subprocess.run([f"{ROOT}/build/bloodql", "run", name], env=env, capture_output=True, text=True, timeout=40)
            return done.returncode, done.stdout.strip()

        settings()
        with concurrent.futures.ThreadPoolExecutor(9) as pool:
            said = dict(zip(names := ("hook", "moved", "gone", "busy", "stranger", "open", "odd", "mail", "report"), pool.map(run, names)))
        paths = [path for path, _, _ in Hook.got]
        body = next((json.loads(b) for path, _, b in Hook.got if path.startswith("/in")), {})
        check("SEND-01", "A webhook gets the rows as JSON", said["hook"][0] == 0 and paths.count("/in?key=s3cret") == 1 and body.get("rows") == 2 and body.get("csv") == 'id,note\r\n1,"žuto, ""x"""\r\n2,.\r\n' and body.get("text") == "Žute, 2 rows", (said["hook"], paths, body))
        check("SEND-01", "A busy one is asked again", said["busy"][0] == 0 and paths.count("/busy") == 2, (said["busy"], paths))
        check("SEND-02", "A redirect is not followed", said["moved"][0] == 1 and "/elsewhere" not in paths and "302" in said["moved"][1], said["moved"])
        check("SEND-02", "A stranger's certificate gets nothing", said["stranger"][0] == 1 and paths.count("/in") == 0 and "certificate" in said["stranger"][1], said["stranger"])
        check("SEND-02", "Without encryption nothing leaves this computer", said["open"][0] == 1 and "https" in said["open"][1] and said["odd"][0] == 1, (said["open"], said["odd"]))
        everything = json.dumps(said) + "".join(open(os.path.join(at, name), errors="replace").read() for at, _, all_names in os.walk(f"{home}/config") for name in all_names)
        check("SEND-02", "The address stays secret", "404" in said["gone"][1] and "s3cret" not in everything, said["gone"])
        letters = {}
        for safe, words, data in Mail.got:
            one = email.message_from_bytes(data, policy=email.policy.default)
            letters[one["Subject"]] = (safe, words, one)
        safe, words, one = letters.get("Žute, 2 rows", (False, {}, None))
        parts = list(one.iter_attachments()) if one else []
        good = safe and words["RCPT"] == "RCPT TO:<boss@example.com>" and one["To"] == "boss@example.com" and len(parts) == 1 and parts[0].get_filename() == "Žute.csv" and parts[0].get_payload(decode=True).decode() == 'id,note\r\n1,"žuto, ""x"""\r\n2,.\r\n' and "2 rows" in one.get_body().get_content()
        check("SEND-03", "An email arrives encrypted, with the rows attached", said["mail"][0] == 0 and good, (said["mail"], safe, words, str(one)))
        parts = [p for subject, (_, _, one) in letters.items() if subject.startswith("Shop") for p in one.iter_attachments()]
        check("SEND-03", "A board arrives as a PDF", said["report"][0] == 0 and len(parts) == 1 and parts[0].get_content_type() == "application/pdf" and parts[0].get_payload(decode=True).startswith(b"%PDF-"), said["report"])
        count = len(Mail.got)
        settings("eve@example.com")
        wrong = run("mail")
        check("SEND-04", "A wrong password is named and nothing is sent", wrong[0] == 1 and "Wrong password" in wrong[1] and len(Mail.got) == count and "p'w" not in wrong[1], wrong)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
