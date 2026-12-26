"""Hands questions on to a real Cloudflare D1, for tests. The token comes from the keyring and stays in here.

The database is emptied for every test, so its name has to end in -test. What the tests wrote is counted beside the
folder in BLOODQL_D1_COUNT, and at MOST rows nothing more is asked, since all databases of an account share what a free
one may write in a day. The same goes for what they read.
"""
import json
import os
import subprocess
import threading
import urllib.error
import urllib.request

MOST = 8000
MOST_READ = 400_000
LISTED = "select type, name from sqlite_master where type in ('table', 'view') and name not like 'sqlite\\_%' escape '\\' and name not like '\\_cf\\_%' escape '\\' order by type desc, rowid desc"


def token(api):
    if api.startswith("http://127.0.0.1:"):
        return "d1-test-token"
    return subprocess.run(["secret-tool", "lookup", "app", "bloodql-d1-test"], capture_output=True, text=True).stdout.strip()


class Real:
    def __init__(self, address, file):
        account, database = address.split("/")
        self.api = os.environ.get("BLOODQL_D1_API", "https://api.cloudflare.com")
        self.place = f"{self.api}/client/v4/accounts/{account}/d1/database/{database}"
        self.token = token(self.api)
        self.count = os.environ.get("BLOODQL_D1_COUNT", file + ".count")
        self.lock = threading.Lock()
        name = self.send(self.place)[1]["result"]["name"]
        if not name.endswith("-test"):
            raise SystemExit(f"{name} is not a database for tests. Its name has to end in -test.")
        # The file is new for every test, and a test may start this more than once.
        if not os.path.exists(file + ".begun"):
            self.empty()
            open(file + ".begun", "w").close()

    def send(self, url, body=None):
        request = urllib.request.Request(url, body, {"Authorization": f"Bearer {self.token}", "Content-Type": "application/json"})
        try:
            with urllib.request.urlopen(request, timeout=60) as said:
                return said.status, json.loads(said.read())
        except urllib.error.HTTPError as error:
            return error.code, json.loads(error.read())

    def used(self):
        """Rows written and rows read."""
        try:
            with open(self.count) as f:
                lines = [line.split() for line in f]
            return sum(int(a) for a, _ in lines), sum(int(b) for _, b in lines)
        except FileNotFoundError:
            return 0, 0

    def ask(self, body):
        with self.lock:
            written, read = self.used()
            if written >= MOST or read >= MOST_READ:
                return 429, {"success": False, "errors": [{"code": 1, "message": f"The tests wrote {written} rows and read {read}, which is all they may in one run."}], "messages": [], "result": []}
        code, answer = self.send(self.place + "/raw", body)
        written, read = (sum(one.get("meta", {}).get(what, 0) for one in answer.get("result") or []) for what in ("rows_written", "rows_read"))
        with self.lock, open(self.count, "a") as f:
            f.write(f"{written} {read}\n")
        return code, answer

    def tell(self, *statements):
        code, answer = self.ask(json.dumps({"batch": [{"sql": one, "params": []} for one in statements]}).encode())
        return code == 200, answer

    def empty(self):
        """Children go before their parents, which takes a few rounds when the names do not tell."""
        for _ in range(12):
            ok, answer = self.tell(LISTED)
            if not ok:
                raise SystemExit(answer["errors"][0]["message"])
            left = [f"drop {kind} if exists " + '"' + name.replace('"', '""') + '"' for kind, name in answer["result"][0]["results"]["rows"]]
            if not left:
                return
            if not self.tell("pragma defer_foreign_keys = on", *left)[0]:
                for one in left:
                    self.tell(one)
        raise SystemExit("The database for tests could not be emptied.")
