"""The sign-in of a pretend company, which the lab's Trino asks. It lets everybody in at once, as `reader` for an hour, until
`/next?user=ana&seconds=5` or `/next?refuse=1` says how the next one goes. Nothing in it is safe, and it needs nothing."""

import base64
import hashlib
import json
import random
import time
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

ISSUER = "http://127.0.0.1:56644"
CLIENT = "bloodql-lab"
USUAL = {"user": "reader", "seconds": "3600"}


def prime(bits):
    while True:
        n = random.getrandbits(bits) | 1 | 3 << bits - 2
        if any(n % p == 0 for p in (3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37)) or n % 65537 == 1:
            continue
        if all(pow(a, n - 1, n) == 1 for a in (2, 3, 5, 7)):
            return n


P, Q = prime(1024), prime(1024)
N, E, D = P * Q, 65537, pow(65537, -1, (P - 1) * (Q - 1))
upcoming, codes = dict(USUAL), {}


def plain(data):
    return base64.urlsafe_b64encode(data).rstrip(b"=").decode()


def number(n):
    return plain(n.to_bytes((n.bit_length() + 7) // 8))


def signed(claims):
    """A JWT with RS256."""
    said = plain(json.dumps({"alg": "RS256", "typ": "JWT", "kid": "lab"}).encode()) + "." + plain(json.dumps(claims).encode())
    digest = bytes.fromhex("3031300d060960864801650304020105000420") + hashlib.sha256(said.encode()).digest()
    block = b"\0\1" + b"\xff" * (256 - 3 - len(digest)) + b"\0" + digest
    return said + "." + plain(pow(int.from_bytes(block), D, N).to_bytes(256))


class Company(BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def say(self, code, body=None, **headers):
        data = json.dumps(body or {}).encode()
        self.send_response(code)
        for name, value in {"Content-Type": "application/json", "Content-Length": str(len(data)), **headers}.items():
            self.send_header(name, value)
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        path, _, query = self.path.partition("?")
        asked = dict(urllib.parse.parse_qsl(query))
        if path == "/keys":
            self.say(200, {"keys": [{"kty": "RSA", "use": "sig", "alg": "RS256", "kid": "lab", "n": number(N), "e": number(E)}]})
        elif path == "/next":
            upcoming.clear()
            upcoming.update(USUAL | asked)
            self.say(200)
        elif path == "/authorize":
            code = plain(random.randbytes(12))
            codes[code] = (dict(upcoming), asked.get("nonce"))
            answer = {"error": "access_denied", "error_description": "Not today"} if "refuse" in upcoming else {"code": code}
            upcoming.clear()
            upcoming.update(USUAL)
            self.say(302, Location=asked["redirect_uri"] + "?" + urllib.parse.urlencode(answer | {"state": asked["state"]}))
        else:
            self.say(404)

    def do_POST(self):
        asked = dict(urllib.parse.parse_qsl(self.rfile.read(int(self.headers["Content-Length"])).decode()))
        who, nonce = codes.pop(asked.get("code"), (None, None))
        if self.path != "/token" or not who:
            return self.say(400, {"error": "invalid_grant"})
        now, lasts = int(time.time()), int(who["seconds"])
        claims = {"iss": ISSUER, "aud": CLIENT, "azp": CLIENT, "sub": who["user"], "iat": now, "exp": now + lasts}
        self.say(200, {"access_token": signed(claims), "id_token": signed(claims | {"nonce": nonce}), "token_type": "Bearer", "expires_in": lasts})


ThreadingHTTPServer(("", 8000), Company).serve_forever()
