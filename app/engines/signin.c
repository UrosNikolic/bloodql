#include "signin.h"
#include "begin.h"
#include "tds.h"

#include <dlfcn.h>
#include <locale.h>
#include <netdb.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <wctype.h>
#ifdef __APPLE__
#include <xlocale.h>
#endif

SignIn sign_in_kind(const char *user, const char *password) {
    if (strchr(user, '\\')) return SIGN_WINDOWS;
    if (*user) return SIGN_LOGIN;
    if (!*password) return SIGN_TICKET;
    const char *dot = strchr(password, '.');
    return !strncmp(password, "eyJ", 3) && dot && strchr(dot + 1, '.') ? SIGN_TOKEN : SIGN_LOGIN;
}

// Windows accounts with a password, which is NTLM of the second version. MS-NLMP says how it goes.

static uint32_t turned(uint32_t x, int by) { return x << by | x >> (32 - by); }

// OpenSSL no longer brings this one along, and the name of a Windows password is made with it.
static void md4(const uint8_t *data, size_t len, uint8_t out[16]) {
    uint32_t s[4] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476 };
    size_t whole = (len + 9 + 63) / 64 * 64;
    uint8_t *all = calloc(1, whole);
    if (!all) abort();
    if (len) memcpy(all, data, len);
    all[len] = 0x80;
    for (int i = 0; i < 8; i++) all[whole - 8 + (size_t)i] = (uint8_t)((uint64_t)len * 8 >> (8 * i));
    static const uint8_t places[3][16] = { { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 }, { 0, 4, 8, 12, 1, 5, 9, 13, 2, 6, 10, 14, 3, 7, 11, 15 }, { 0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15 } };
    static const uint8_t turns[3][4] = { { 3, 7, 11, 19 }, { 3, 5, 9, 13 }, { 3, 9, 11, 15 } };
    static const uint32_t more[3] = { 0, 0x5a827999, 0x6ed9eba1 };
    for (size_t at = 0; at < whole; at += 64) {
        uint32_t w[16], v[4] = { s[0], s[1], s[2], s[3] };
        for (int i = 0; i < 16; i++) w[i] = (uint32_t)tds_le(all + at + 4 * (size_t)i, 4);
        for (int i = 0; i < 48; i++) {
            int round = i / 16, a = (48 - i) % 4;
            uint32_t b = v[(a + 1) % 4], c = v[(a + 2) % 4], d = v[(a + 3) % 4];
            uint32_t f = round == 0 ? (b & c) | (~b & d) : round == 1 ? (b & c) | (b & d) | (c & d) : b ^ c ^ d;
            v[a] = turned(v[a] + f + w[places[round][i % 16]] + more[round], turns[round][i % 4]);
        }
        for (int i = 0; i < 4; i++) s[i] += v[i];
    }
    for (int i = 0; i < 16; i++) out[i] = (uint8_t)(s[i / 4] >> (8 * (i % 4)));
    OPENSSL_cleanse(all, whole);
    free(all);
}

static bool keyed(const uint8_t key[16], const void *data, size_t len, uint8_t out[16]) {
    unsigned n = 16;
    return HMAC(EVP_md5(), key, 16, data, len, out, &n) && n == 16;
}

static locale_t letters;
static pthread_once_t letters_once = PTHREAD_ONCE_INIT;
static void find_letters(void) {
    letters = newlocale(LC_CTYPE_MASK, "C.UTF-8", NULL);
    if (!letters) letters = newlocale(LC_CTYPE_MASK, "en_US.UTF-8", NULL);
}

static bool capitals(Buf *out, const char *name) {
    size_t from = out->len;
    if (!tds_utf16(out, name)) return false;
    pthread_once(&letters_once, find_letters);
    for (size_t i = from; i + 1 < out->len; i += 2) {
        wint_t c = (wint_t)tds_le(out->data + i, 2);
        if (c >= 0xd800 && c < 0xe000) continue;
        wint_t big = c < 128 ? (c >= 'a' && c <= 'z' ? c - 32 : c) : letters ? towupper_l(c, letters) : c;
        if (big > 0xffff) continue;
        out->data[i] = (char)big;
        out->data[i + 1] = (char)(big >> 8);
    }
    return true;
}

struct Proof {
    SignIn kind;
    char *host, *port, *domain, *user, *password;
    Buf first;
    int step;
    void *context;
};

enum { NTLM_FLAGS = 0x22888205 }; // Unicode, target, NTLM, always sign, extended security, target information, version, 128 bits

static void place(Buf *out, size_t field, size_t at, size_t len) {
    for (int i = 0; i < 2; i++) out->data[field + (size_t)i] = out->data[field + 2 + (size_t)i] = (char)(len >> (8 * i));
    for (int i = 0; i < 4; i++) out->data[field + 4 + (size_t)i] = (char)(at >> (8 * i));
}

static void ntlm_hello(Buf *out) {
    tds_add(out, "NTLMSSP", 8);
    tds_put(out, 1, 4);
    tds_put(out, NTLM_FLAGS, 4);
    for (int i = 0; i < 2; i++) { tds_put(out, 0, 4); tds_put(out, 40, 4); }
    tds_put(out, 0x0f0000000001000a, 8); // Version 10.0 and revision 15
}

// Answers a challenge. `ours` are the eight random bytes and `now` the time when the server names none.
bool ntlm_answer(Buf *out, const Buf *hello, const Buf *said, const char *domain, const char *user, const char *password, const uint8_t ours[8], uint64_t now) {
    const uint8_t *p = (const uint8_t *)said->data;
    if (said->len < 48 || memcmp(p, "NTLMSSP", 8) || tds_le(p + 8, 4) != 2) return false;
    size_t n = (size_t)tds_le(p + 40, 2), at = (size_t)tds_le(p + 44, 4);
    if (at > said->len || n > said->len - at) return false;
    Buf words = { 0 }, blob = { 0 };
    uint8_t secret[16], hash[16], proof[16], session[16], weak[24] = { 0 }, mic[16];
    bool good = tds_utf16(&words, password), signs = false;
    if (good) md4((const uint8_t *)words.data, words.len, secret);
    if (words.data) OPENSSL_cleanse(words.data, words.len);
    words.len = 0;
    good = good && capitals(&words, user) && tds_utf16(&words, domain) && keyed(secret, words.data, words.len, hash);
    // What the server tells of itself comes back to it, with the news that this answer is signed.
    Buf target = { 0 };
    uint32_t flags = 0;
    for (size_t i = 0; good && i + 4 <= n;) {
        unsigned id = (unsigned)tds_le(p + at + i, 2);
        size_t len = (size_t)tds_le(p + at + i + 2, 2);
        if (!id) break;
        if (len > n - i - 4) { good = false; break; }
        const uint8_t *value = p + at + i + 4;
        if (id == 7 && len == 8) { now = tds_le(value, 8); signs = true; }
        if (id == 6 && len == 4) flags = (uint32_t)tds_le(value, 4);
        // For whom this is and through which connection is not for the server to say. Somebody between could name another one.
        else if (id != 9 && id != 10) tds_add(&target, p + at + i, len + 4);
        i += len + 4;
    }
    if (signs) flags |= 2;
    if (flags) { tds_put(&target, 6, 2); tds_put(&target, 4, 2); tds_put(&target, flags, 4); }
    tds_put(&target, 0, 4);
    tds_add(&blob, p + 24, 8);
    tds_put(&blob, 0x0101, 8);
    tds_put(&blob, now, 8);
    tds_add(&blob, ours, 8);
    tds_put(&blob, 0, 4);
    tds_add(&blob, target.data, target.len);
    tds_put(&blob, 0, 4);
    good = good && keyed(hash, blob.data, blob.len, proof) && keyed(hash, proof, 16, session);
    if (good && !signs) {
        uint8_t both[16];
        memcpy(both, p + 24, 8);
        memcpy(both + 8, ours, 8);
        good = keyed(hash, both, 16, weak);
        memcpy(weak + 16, ours, 8);
    }
    if (good) {
        size_t from = out->len;
        tds_add(out, "NTLMSSP", 8);
        tds_put(out, 3, 4);
        for (int i = 0; i < 6; i++) tds_put(out, 0, 8);
        tds_put(out, NTLM_FLAGS & ((uint32_t)tds_le(p + 20, 4) | 0x02008000), 4);
        tds_put(out, 0x0f0000000001000a, 8);
        tds_put(out, 0, 8);
        tds_put(out, 0, 8);
        // The places of these are 12 weak, 20 strong, 28 domain, 36 user, 44 computer and 52 key.
        size_t start = out->len - from;
        good = tds_utf16(out, domain);
        place(out, from + 28, start, out->len - from - start);
        start = out->len - from;
        good = good && tds_utf16(out, user);
        place(out, from + 36, start, out->len - from - start);
        start = out->len - from;
        good = good && tds_utf16(out, "BloodQL");
        place(out, from + 44, start, out->len - from - start);
        start = out->len - from;
        tds_add(out, weak, 24);
        place(out, from + 12, start, 24);
        start = out->len - from;
        tds_add(out, proof, 16);
        tds_add(out, blob.data + 8, blob.len - 8);
        place(out, from + 20, start, 16 + blob.len - 8);
        place(out, from + 52, out->len - from, 0);
        if (good && signs) {
            Buf all = { 0 };
            tds_add(&all, hello->data, hello->len);
            tds_add(&all, said->data, said->len);
            tds_add(&all, out->data + from, out->len - from);
            good = keyed(session, all.data, all.len, mic);
            memcpy(out->data + from + 72, mic, 16);
            free(all.data);
        }
    }
    OPENSSL_cleanse(secret, sizeof secret);
    OPENSSL_cleanse(hash, sizeof hash);
    OPENSSL_cleanse(session, sizeof session);
    free(words.data);
    free(blob.data);
    free(target.data);
    return good;
}

// The ticket of this computer, which is Kerberos. Its library is part of the system where Kerberos is used, and only looked
// for when somebody signs in that way.

#if defined(__APPLE__) && defined(__x86_64__)
#pragma pack(push, 2)
#endif
typedef struct { uint32_t length; const void *elements; } Oid;
typedef struct { size_t length; void *value; } Token;
#if defined(__APPLE__) && defined(__x86_64__)
#pragma pack(pop)
#endif

static struct {
    uint32_t (*import)(uint32_t *, Token *, const Oid *, void **);
    uint32_t (*init)(uint32_t *, void *, void **, void *, const Oid *, uint32_t, uint32_t, void *, Token *, Oid **, Token *, uint32_t *, uint32_t *);
    uint32_t (*display)(uint32_t *, uint32_t, int, const Oid *, uint32_t *, Token *);
    uint32_t (*release_name)(uint32_t *, void **), (*release_token)(uint32_t *, Token *), (*forget)(uint32_t *, void **, Token *);
    bool ready;
} gss;
static pthread_once_t gss_once = PTHREAD_ONCE_INIT;

static void find_gss(void) {
    static const char *const names[] = {
#ifdef __APPLE__
        "/System/Library/Frameworks/GSS.framework/GSS", "/usr/lib/libgssapi_krb5.dylib",
#endif
        "libgssapi_krb5.so.2", "libgssapi.so.3", NULL };
    void *lib = NULL;
    for (int i = 0; names[i] && !lib; i++) lib = dlopen(names[i], RTLD_NOW | RTLD_LOCAL);
    if (!lib) return;
    *(void **)&gss.import = dlsym(lib, "gss_import_name");
    *(void **)&gss.init = dlsym(lib, "gss_init_sec_context");
    *(void **)&gss.display = dlsym(lib, "gss_display_status");
    *(void **)&gss.release_name = dlsym(lib, "gss_release_name");
    *(void **)&gss.release_token = dlsym(lib, "gss_release_buffer");
    *(void **)&gss.forget = dlsym(lib, "gss_delete_sec_context");
    gss.ready = gss.import && gss.init && gss.display && gss.release_name && gss.release_token && gss.forget;
}

// The whole name of the computer, since that is what its account in the directory has.
static char *whole_name(const char *host) {
    struct addrinfo want = { .ai_socktype = SOCK_STREAM, .ai_flags = AI_CANONNAME }, *all = NULL;
    char name[NI_MAXHOST], *out = NULL;
    if (getaddrinfo(host, NULL, &want, &all)) return copy_text(host);
    bool number = strspn(host, "0123456789.") == strlen(host) || strchr(host, ':');
    if (number && !getnameinfo(all->ai_addr, all->ai_addrlen, name, sizeof name, NULL, 0, NI_NAMEREQD)) out = copy_text(name);
    else if (!number && !strchr(host, '.') && all->ai_canonname) out = copy_text(all->ai_canonname);
    freeaddrinfo(all);
    return out ? out : copy_text(host);
}

static bool ticket(Proof *p, const Buf *said, Buf *out, char *why, size_t room) {
    pthread_once(&gss_once, find_gss);
    if (!gss.ready) {
        snprintf(why, room, "This computer has no Kerberos, which signing in without a user needs. Install it, or enter a user such as CORP\\ana.");
        return false;
    }
    static const Oid principal = { 10, "\x2a\x86\x48\x86\xf7\x12\x01\x02\x02\x01" }, negotiate = { 6, "\x2b\x06\x01\x05\x05\x02" };
    char *host = whole_name(p->host), text[700];
    snprintf(text, sizeof text, "MSSQLSvc/%s:%s", host, p->port);
    free(host);
    uint32_t small = 0, big, ignored;
    void *name = NULL;
    Token wanted = { strlen(text), text }, given = { said ? said->len : 0, said ? said->data : NULL }, next = { 0, NULL };
    big = gss.import(&small, &wanted, &principal, &name);
    // Both sides prove who they are, and nothing can be sent again.
    if (!(big & 0xffff0000)) big = gss.init(&small, NULL, &p->context, name, &negotiate, 2 | 4, 0, NULL, &given, NULL, &next, NULL, NULL);
    if (name) gss.release_name(&ignored, &name);
    bool good = !(big & 0xffff0000);
    if (good && next.length) tds_add(out, next.value, next.length);
    gss.release_token(&ignored, &next);
    if (!good) {
        uint32_t more = 0;
        Token told = { 0, NULL };
        gss.display(&ignored, small ? small : big, small ? 2 : 1, NULL, &more, &told);
        int n = (int)told.length;
        while (n && strchr(". \n", ((char *)told.value)[n - 1])) n--;
        snprintf(why, room, "The ticket of this computer does not open %s. %.*s. Get one with kinit, or enter a user such as CORP\\ana.", text, n < 300 ? n : 300, n ? (char *)told.value : "Kerberos does not say why");
        gss.release_token(&ignored, &told);
    }
    return good;
}

Proof *proof_new(SignIn kind, const char *host, const char *port, const char *user, const char *password) {
    Proof *p = calloc(1, sizeof *p);
    if (!p) abort();
    const char *slash = strchr(user, '\\');
    p->kind = kind;
    p->host = copy_text(host);
    p->port = copy_text(port);
    p->domain = slash ? strndup(user, (size_t)(slash - user)) : copy_text("");
    p->user = copy_text(slash ? slash + 1 : user);
    p->password = copy_text(password);
    if (!p->domain) abort();
    return p;
}

bool proof_next(Proof *p, const Buf *said, Buf *out, char *why, size_t room) {
    if (p->step++ > 8) { snprintf(why, room, "SQL Server asks for ever more proof of who this is."); return false; }
    if (p->kind == SIGN_TICKET) return ticket(p, said, out, why, room);
    if (!said) {
        ntlm_hello(&p->first);
        tds_add(out, p->first.data, p->first.len);
        return true;
    }
    uint8_t ours[8];
    struct timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    uint64_t since = ((uint64_t)now.tv_sec + 11644473600u) * 10000000u + (uint64_t)now.tv_nsec / 100u;
    if (p->step == 2 && RAND_bytes(ours, sizeof ours) == 1 && ntlm_answer(out, &p->first, said, p->domain, p->user, p->password, ours, since)) return true;
    snprintf(why, room, "SQL Server asked for a Windows account in a way BloodQL could not read.");
    return false;
}

void proof_free(Proof *p) {
    if (!p) return;
    if (p->context) { uint32_t ignored; gss.forget(&ignored, &p->context, NULL); }
    free(p->host);
    free(p->port);
    free(p->domain);
    free(p->user);
    secret_wipe(p->password);
    free(p->first.data);
    free(p);
}
