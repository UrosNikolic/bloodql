// Where MariaDB is not like MySQL on the line. How it counts its versions, two ways to sign in that only it has, and the
// types it sends under the name of others.
#include "maria.h"

#include <openssl/bn.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/crypto.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *mysql_said(const char *version) { return strncmp(version, "5.5.5-", 6) ? version : version + 6; }

int mysql_number(const char *version, bool maria) {
    int major = 0, minor = 0, patch = 0;
    sscanf(mysql_said(version), "%d.%d.%d", &major, &minor, &patch);
    return (maria ? MARIA : 0) + major * 10000 + minor * 100 + (patch > 99 ? 99 : patch);
}

// ---- ed25519

// The usual signature begins with 32 random bytes. MariaDB begins with the password itself, of any length, which OpenSSL has no
// call for. So the few steps on the curve are here, as RFC 8032 writes them.
typedef struct { BN_CTX *ctx; BIGNUM *p, *order, *twice_d; } Curve;
typedef struct { BIGNUM *x, *y, *z, *t; } Point;

static bool point_new(Point *p) { return (p->x = BN_new()) && (p->y = BN_new()) && (p->z = BN_new()) && (p->t = BN_new()); }

static void point_free(Point *p) {
    BN_clear_free(p->x);
    BN_clear_free(p->y);
    BN_clear_free(p->z);
    BN_clear_free(p->t);
}

// Holds for every two points, also for the same one twice.
static bool add(const Curve *c, Point *out, const Point *a, const Point *b) {
    BN_CTX_start(c->ctx);
    BIGNUM *v[8];
    for (int i = 0; i < 8; i++) v[i] = BN_CTX_get(c->ctx);
    bool ok = v[7] && BN_mod_sub(v[0], a->y, a->x, c->p, c->ctx) && BN_mod_sub(v[1], b->y, b->x, c->p, c->ctx) && BN_mod_mul(v[0], v[0], v[1], c->p, c->ctx) &&
        BN_mod_add(v[1], a->y, a->x, c->p, c->ctx) && BN_mod_add(v[2], b->y, b->x, c->p, c->ctx) && BN_mod_mul(v[1], v[1], v[2], c->p, c->ctx) &&
        BN_mod_mul(v[2], a->t, b->t, c->p, c->ctx) && BN_mod_mul(v[2], v[2], c->twice_d, c->p, c->ctx) &&
        BN_mod_mul(v[3], a->z, b->z, c->p, c->ctx) && BN_mod_add(v[3], v[3], v[3], c->p, c->ctx) &&
        BN_mod_sub(v[4], v[1], v[0], c->p, c->ctx) && BN_mod_sub(v[5], v[3], v[2], c->p, c->ctx) &&
        BN_mod_add(v[6], v[3], v[2], c->p, c->ctx) && BN_mod_add(v[7], v[1], v[0], c->p, c->ctx) &&
        BN_mod_mul(out->x, v[4], v[5], c->p, c->ctx) && BN_mod_mul(out->y, v[6], v[7], c->p, c->ctx) &&
        BN_mod_mul(out->t, v[4], v[7], c->p, c->ctx) && BN_mod_mul(out->z, v[5], v[6], c->p, c->ctx);
    BN_CTX_end(c->ctx);
    return ok;
}

// The base point `times` over, in the 32 bytes a point is written in. Every bit costs the same work, whatever it is.
static bool times_base(const Curve *c, const BIGNUM *times, uint8_t out[32]) {
    Point at[2] = { 0 };
    BIGNUM *x = NULL, *y = NULL, *inverse = NULL;
    // It starts between nothing, which is (0, 1), and the base point.
    bool ok = point_new(&at[0]) && point_new(&at[1]) && BN_one(at[0].y) && BN_one(at[0].z) &&
        BN_dec2bn(&at[1].x, "15112221349535400772501151409588531511454012693041857206046113283949847762202") &&
        BN_dec2bn(&at[1].y, "46316835694926478169428394003475163141307993866256225615783033603165251855960") &&
        BN_one(at[1].z) && BN_mod_mul(at[1].t, at[1].x, at[1].y, c->p, c->ctx);
    for (int i = 255; ok && i >= 0; i--) {
        int bit = BN_is_bit_set(times, i);
        ok = add(c, &at[!bit], &at[0], &at[1]) && add(c, &at[bit], &at[bit], &at[bit]);
    }
    ok = ok && (x = BN_new()) && (y = BN_new()) && (inverse = BN_mod_inverse(NULL, at[0].z, c->p, c->ctx)) &&
        BN_mod_mul(x, at[0].x, inverse, c->p, c->ctx) && BN_mod_mul(y, at[0].y, inverse, c->p, c->ctx) && BN_bn2lebinpad(y, out, 32) == 32;
    if (ok && BN_is_odd(x)) out[31] |= 0x80;
    BN_clear_free(x);
    BN_clear_free(y);
    BN_clear_free(inverse);
    point_free(&at[0]);
    point_free(&at[1]);
    return ok;
}

static bool sha512(uint8_t out[64], const void *a, size_t an, const void *b, size_t bn, const void *d, size_t dn) {
    EVP_MD_CTX *m = EVP_MD_CTX_new();
    bool ok = m && EVP_DigestInit_ex(m, EVP_sha512(), NULL) && EVP_DigestUpdate(m, a, an) && EVP_DigestUpdate(m, b, bn) && EVP_DigestUpdate(m, d, dn) && EVP_DigestFinal_ex(m, out, NULL);
    EVP_MD_CTX_free(m);
    return ok;
}

bool maria_ed25519(const char *password, const uint8_t challenge[32], uint8_t out[64]) {
    uint8_t secret[64], hash[64], own[32];
    Curve c = { .ctx = BN_CTX_secure_new() };
    BIGNUM *a = NULL, *r = NULL, *h = NULL, *s = BN_new();
    bool ok = c.ctx && s && sha512(secret, password, strlen(password), "", 0, "", 0) &&
        BN_hex2bn(&c.p, "7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffed") &&
        BN_hex2bn(&c.order, "1000000000000000000000000000000014def9dea2f79cd65812631a5cf5d3ed") &&
        BN_hex2bn(&c.twice_d, "2406d9dc56dffce7198e80f2eef3d13000e0149a8283b156ebd69b9426b2f159");
    if (ok) {
        secret[0] &= 248;
        secret[31] = (uint8_t)((secret[31] & 63) | 64);
        ok = (a = BN_lebin2bn(secret, 32, NULL)) && times_base(&c, a, own) &&
            sha512(hash, secret + 32, 32, challenge, 32, "", 0) && (r = BN_lebin2bn(hash, 64, NULL)) && BN_nnmod(r, r, c.order, c.ctx) && times_base(&c, r, out) &&
            sha512(hash, out, 32, own, 32, challenge, 32) && (h = BN_lebin2bn(hash, 64, NULL)) &&
            BN_mod_mul(s, h, a, c.order, c.ctx) && BN_mod_add(s, s, r, c.order, c.ctx) && BN_bn2lebinpad(s, out + 32, 32) == 32;
    }
    OPENSSL_cleanse(secret, sizeof secret);
    OPENSSL_cleanse(hash, sizeof hash);
    BN_clear_free(a);
    BN_clear_free(r);
    BN_clear_free(h);
    BN_clear_free(s);
    BN_free(c.p);
    BN_free(c.order);
    BN_free(c.twice_d);
    BN_CTX_free(c.ctx);
    return ok;
}

// ---- parsec

bool maria_parsec(const char *password, const uint8_t challenge[32], const uint8_t *salt, size_t n, uint8_t out[96]) {
    // A P, how often to go round as a power of two above 1024, and the salt. More rounds than this would hang the window.
    if (n < 3 || salt[0] != 'P' || salt[1] > 14) return false;
    uint8_t seed[32], both[64];
    size_t size = 64;
    memcpy(both, challenge, 32);
    EVP_PKEY *key = NULL;
    EVP_MD_CTX *m = EVP_MD_CTX_new();
    bool ok = m && RAND_bytes(both + 32, 32) == 1 &&
        PKCS5_PBKDF2_HMAC(password, (int)strlen(password), salt + 2, (int)(n - 2), 1024 << salt[1], EVP_sha512(), sizeof seed, seed) == 1 &&
        (key = EVP_PKEY_new_raw_private_key(EVP_PKEY_ED25519, NULL, seed, sizeof seed)) && EVP_DigestSignInit(m, NULL, NULL, NULL, key) == 1 &&
        EVP_DigestSign(m, out + 32, &size, both, sizeof both) == 1 && size == 64;
    memcpy(out, both + 32, 32);
    OPENSSL_cleanse(seed, sizeof seed);
    EVP_MD_CTX_free(m);
    EVP_PKEY_free(key);
    return ok;
}

// ---- types

const char *maria_type(const uint8_t *extra, size_t n) {
    static const char *const known[] = { "json", "uuid", "inet4", "inet6", "xml", "vector" };
    // Pieces of a byte that says what follows, its length and the word.
    for (size_t at = 0; at + 2 <= n;) {
        size_t size = extra[at + 1];
        const char *word = (const char *)extra + at + 2;
        if (extra[at] > 1 || at + 2 + size > n) break;
        for (size_t i = 0; i < sizeof known / sizeof *known; i++) if (strlen(known[i]) == size && !memcmp(known[i], word, size)) return known[i];
        at += 2 + size;
    }
    return NULL;
}
