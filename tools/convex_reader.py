"""A key that may only read, for a Convex server of our own. The cloud makes these on its own pages, and a server of our own
has no page for it, so this seals one with the secret of that server, the way Convex does."""

import ctypes, ctypes.util, hashlib, hmac, os, sys, time


def varint(n):
    out = b""
    while n > 127:
        out, n = out + bytes([n & 127 | 128]), n >> 7
    return out + bytes([n])


def reader_key(name, secret):
    """`name` and `secret` are what the server was started with."""
    key = hmac.new(bytes.fromhex(secret), (1).to_bytes(4, "big") + b"admin key", hashlib.sha256).digest()[:16]
    # When it was made, for which person, and that it only reads.
    plain = b"\x10" + varint(int(time.time())) + b"\x18\x00" + b"\x28\x01"
    c = ctypes.CDLL(ctypes.util.find_library("crypto"))
    for one in ("EVP_CIPHER_fetch", "EVP_CIPHER_CTX_new"):
        getattr(c, one).restype = ctypes.c_void_p
    kind, box = ctypes.c_void_p(c.EVP_CIPHER_fetch(None, b"AES-128-GCM-SIV", None)), ctypes.c_void_p(c.EVP_CIPHER_CTX_new())
    nonce, n, out, tag = os.urandom(12), ctypes.c_int(), ctypes.create_string_buffer(len(plain) + 16), ctypes.create_string_buffer(16)
    good = (
        c.EVP_EncryptInit_ex(box, kind, None, key, nonce) == 1
        and c.EVP_EncryptUpdate(box, None, ctypes.byref(n), b"\x01", 1) == 1
        and c.EVP_EncryptUpdate(box, out, ctypes.byref(n), plain, len(plain)) == 1
        and c.EVP_CIPHER_CTX_ctrl(box, 0x10, 16, tag) == 1
    )
    if not good:
        raise RuntimeError("OpenSSL here cannot seal a key")
    return f"{name}|{(bytes([1]) + nonce + out.raw[: len(plain)] + tag.raw).hex()}"


if __name__ == "__main__":
    home = sys.argv[1]
    print(reader_key(*(open(os.path.join(home, f)).read().strip() for f in ("instance_name.txt", "secret.txt"))))
