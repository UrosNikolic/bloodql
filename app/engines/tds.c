#include "tds.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool tds_memory(void *arg, void *to, size_t len) {
    TdsMemory *m = arg;
    if (len > m->left) return false;
    if (len) {
        if (to) memcpy(to, m->data, len);
        m->data += len;
        m->left -= len;
    }
    return true;
}

bool tds_take(TdsRead *r, void *to, size_t len) {
    if (!r->bad && !r->take(r->arg, to, len)) r->bad = true;
    return !r->bad;
}

uint64_t tds_le(const void *data, unsigned width) {
    const uint8_t *p = data;
    uint64_t n = 0;
    while (width) n = (n << 8) | p[--width];
    return n;
}

uint64_t tds_read(TdsRead *r, unsigned width) {
    uint8_t data[8];
    return tds_take(r, data, width) ? tds_le(data, width) : 0;
}

void tds_reserve(Buf *b, size_t len) {
    if (len <= b->cap) return;
    size_t cap = b->cap ? b->cap : 128;
    while (cap < len) cap = cap <= SIZE_MAX / 2 ? cap * 2 : len;
    char *data = realloc(b->data, cap);
    if (!data) abort();
    b->data = data;
    b->cap = cap;
}

void tds_add(Buf *b, const void *data, size_t len) {
    if (!len) return;
    if (len > SIZE_MAX - b->len) abort();
    tds_reserve(b, b->len + len);
    memcpy(b->data + b->len, data, len);
    b->len += len;
}

static void le(void *out, uint64_t number, unsigned width) {
    uint8_t *p = out;
    for (unsigned i = 0; i < width; i++, number >>= 8) p[i] = (uint8_t)number;
}

void tds_put(Buf *b, uint64_t number, unsigned width) {
    uint8_t bytes[8];
    le(bytes, number, width);
    tds_add(b, bytes, width);
}

static unsigned be16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }

bool tds_packet(TdsPackets *p) {
    uint8_t h[TDS_HEADER];
    if (p->bad || p->left || !p->take(p->arg, h, sizeof h)) { p->bad = true; return false; }
    unsigned len = be16(h + 2);
    if (len < sizeof h || len > TDS_MAX_PACKET || (h[0] != p->type && (!p->alternative || h[0] != p->alternative))) {
        p->bad = true;
        return false;
    }
    p->left = len - sizeof h;
    p->spid = (uint16_t)be16(h + 4);
    p->end = (h[1] & 1) != 0;
    return true;
}

bool tds_available(TdsPackets *p) {
    // No server sends one packet with nothing in it after another.
    for (int empty = 0; !p->left && !p->end && !p->bad; empty++) if (empty < 64) tds_packet(p); else p->bad = true;
    return !p->bad && p->left != 0;
}

bool tds_payload(void *arg, void *to, size_t len) {
    TdsPackets *p = arg;
    uint8_t discard[4096], *out = to;
    while (len && tds_available(p)) {
        size_t n = len < p->left ? len : p->left;
        if (!out && n > sizeof discard) n = sizeof discard;
        if (!p->take(p->arg, out ? out : discard, n)) { p->bad = true; return false; }
        if (out) out += n;
        p->left -= n;
        len -= n;
    }
    return !len && !p->bad;
}

static bool packet_out(TdsStream *one, TdsWrite write, void *arg, uint8_t type, bool last) {
    unsigned total = (unsigned)one->held + TDS_HEADER;
    const uint8_t head[TDS_HEADER] = { type, last, (uint8_t)(total >> 8), (uint8_t)total, 0, 0, ++one->sent, 0 };
    memcpy(one->packet, head, sizeof head);
    one->held = 0;
    return write(arg, one->packet, total);
}

bool tds_more(TdsStream *one, TdsWrite write, void *arg, size_t packet_size, uint8_t type, const void *data, size_t len, bool last) {
    if (packet_size <= TDS_HEADER || packet_size > TDS_MAX_PACKET) return false;
    const uint8_t *p = data;
    while (len) {
        // A full packet waits until more follows, since the last one has to say that it is.
        if (one->held == packet_size - TDS_HEADER && !packet_out(one, write, arg, type, false)) return false;
        size_t n = packet_size - TDS_HEADER - one->held;
        if (len < n) n = len;
        memcpy(one->packet + TDS_HEADER + one->held, p, n);
        one->held += n;
        p += n;
        len -= n;
    }
    return !last || packet_out(one, write, arg, type, true);
}

bool tds_send(TdsWrite write, void *arg, size_t packet_size, uint8_t type, const void *data, size_t len) {
    TdsStream one;
    one.held = 0;
    one.sent = 0;
    bool sent = tds_more(&one, write, arg, packet_size, type, data, len, true);
    // A password was in it.
    if (type == TDS_LOGIN || type == TDS_PROOF) for (volatile uint8_t *p = one.packet, *end = p + sizeof one.packet; p < end; p++) *p = 0;
    return sent;
}

bool tds_utf16(Buf *out, const char *text) {
    const uint8_t *p = (const uint8_t *)text;
    for (; *p; p++) {
        uint32_t c = *p;
        if (c >= 0x80) {
            unsigned more = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
            if (c < 0xc2 || c > 0xf4) return false;
            c &= 0x7fU >> (more + 1);
            for (unsigned i = 0; i < more; i++) {
                if ((p[1] & 0xc0) != 0x80) return false;
                c = (c << 6) | (*++p & 0x3f);
            }
            if ((more == 2 && c < 0x800) || (more == 3 && c < 0x10000) || (c >= 0xd800 && c <= 0xdfff) || c > 0x10ffff) return false;
        }
        if (c > 0xffff) {
            c -= 0x10000;
            tds_put(out, 0xd800 | (c >> 10), 2);
            c = 0xdc00 | (c & 0x3ff);
        }
        tds_put(out, c, 2);
    }
    return true;
}

void tds_codepoint(Buf *out, uint32_t c) {
    uint8_t text[4];
    unsigned n = c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
    for (unsigned i = n; i > 1; c >>= 6) text[--i] = 0x80 | (c & 0x3f);
    static const uint8_t base[] = { 0, 0xc0, 0xe0, 0xf0 };
    text[0] = base[n - 1] | (uint8_t)c;
    tds_add(out, text, n);
}

bool tds_utf8(Buf *out, const void *data, size_t bytes) {
    if (bytes & 1) return false;
    const uint8_t *p = data;
    for (size_t i = 0; i < bytes; i += 2) {
        uint32_t c = (uint32_t)tds_le(p + i, 2);
        if (c >= 0xd800 && c <= 0xdfff) {
            uint32_t low = i + 2 < bytes ? (uint32_t)tds_le(p + i + 2, 2) : 0;
            if (c <= 0xdbff && low >= 0xdc00 && low <= 0xdfff) {
                c = 0x10000 + ((c - 0xd800) << 10) + (low - 0xdc00);
                i += 2;
            } else c = 0xfffd;
        }
        tds_codepoint(out, c);
    }
    return true;
}

char *tds_string(TdsRead *r, size_t units) {
    Buf out = { 0 };
    char *wide = malloc(units * 2 + 1);
    if (!wide) abort();
    if (tds_take(r, wide, units * 2)) tds_utf8(&out, wide, units * 2);
    free(wide);
    tds_put(&out, 0, 1);
    return out.data;
}

void tds_prelogin(Buf *out, bool encrypted, bool token) {
    if (token) {
        static const uint8_t more[] = {
            0, 0, 21, 0, 6,
            1, 0, 27, 0, 1,
            4, 0, 28, 0, 1,
            6, 0, 29, 0, 1, // FEDAUTHREQUIRED
            0xff, 16, 0, 0, 0, 0, 0, TDS_ENCRYPT_ON, 0, 1
        };
        tds_add(out, more, sizeof more);
        return;
    }
    static const uint8_t options[] = {
        0, 0, 16, 0, 6, // VERSION
        1, 0, 22, 0, 1, // ENCRYPTION
        4, 0, 23, 0, 1, // MARS
        0xff, 16, 0, 0, 0, 0, 0
    };
    tds_add(out, options, sizeof options);
    tds_put(out, encrypted ? TDS_ENCRYPT_ON : TDS_ENCRYPT_OFF, 1);
    tds_put(out, 0, 1);
}

int tds_encryption(const void *data, size_t len) {
    const uint8_t *p = data;
    size_t end = 0;
    while (end < len && p[end] != 0xff) {
        if (len - end < 5) return -1;
        end += 5;
    }
    if (end == len) return -1;
    int encryption = -1;
    for (size_t i = 0; i < end; i += 5) {
        unsigned at = be16(p + i + 1), n = be16(p + i + 3);
        if (at <= end || at > len || n > len - at) return -1;
        if (p[i] == 1) {
            if (n != 1 || encryption >= 0 || p[at] > TDS_ENCRYPT_REQUIRED) return -1;
            encryption = p[at];
        }
    }
    return encryption;
}

bool tds_takes_token(const void *data, size_t len) {
    const uint8_t *p = data;
    for (size_t i = 0; i + 5 <= len && p[i] != 0xff; i += 5) if (p[i] == 6) {
        unsigned at = be16(p + i + 1);
        return be16(p + i + 3) == 1 && at < len && p[at] == 1;
    }
    return false;
}

static bool login_field(Buf *out, size_t field, const char *text) {
    size_t at = out->len;
    if (!tds_utf16(out, text) || out->len - at > 256) return false;
    le(out->data + field, at, 2);
    le(out->data + field + 2, (out->len - at) / 2, 2);
    return true;
}

bool tds_login(Buf *out, const TdsLogin *who) {
    bool own = !who->proof && !who->token;
    uint8_t fixed[94] = { 0 };
    le(fixed + 4, who->strict ? 0x08000000 : 0x74000004, 4);
    le(fixed + 8, TDS_MAX_PACKET, 4); // The server answers with the size it agrees to.
    le(fixed + 16, who->pid, 4);
    fixed[24] = 0xe0; // Request database and language changes, fail when the initial database cannot be opened.
    fixed[25] = who->proof ? 0x82 : 0x02; // ANSI defaults and no implicit transactions, and whether Windows says who this is.
    if (who->token) fixed[27] = 0x10; // More follows behind the names.
    le(fixed + 32, 0x0409, 4);
    tds_add(out, fixed, sizeof fixed);
    if (!login_field(out, 36, "BloodQL") || !login_field(out, 40, own ? who->user : "")) return false;
    size_t from = out->len;
    if (!login_field(out, 44, own ? who->password : "")) return false;
    for (size_t i = from; i < out->len; i++) {
        uint8_t c = (uint8_t)out->data[i];
        out->data[i] = (char)(((c << 4) | (c >> 4)) ^ 0xa5);
    }
    if (!login_field(out, 48, "BloodQL") || !login_field(out, 52, who->host) || !login_field(out, 60, "BloodQL") ||
        !login_field(out, 68, who->database)) return false;
    if (who->proof) {
        size_t n = who->proof->len;
        le(out->data + 78, out->len, 2);
        le(out->data + 80, n < 0xffff ? n : 0xffff, 2);
        if (n >= 0xffff) le(out->data + 90, n, 4);
        tds_add(out, who->proof->data, n);
    }
    if (who->token) {
        le(out->data + 56, out->len, 2);
        le(out->data + 58, 4, 2);
        tds_put(out, out->len + 4, 4);
        size_t at = out->len;
        tds_put(out, 2, 1); // Someone else vouches for this person, with a token that is here already.
        tds_put(out, 0, 4);
        tds_put(out, 1 << 1 | (who->agreed ? 1 : 0), 1);
        tds_put(out, 0, 4);
        size_t from = out->len;
        if (!tds_utf16(out, who->token)) return false;
        le(out->data + from - 4, out->len - from, 4);
        le(out->data + at + 1, out->len - at - 5, 4);
        tds_put(out, 0xff, 1);
    }
    le(out->data, out->len, 4);
    return true;
}

// All values go into RPC parameter fields. The SQL text and declarations are separate parameters.
static bool parameter(Buf *out, const char *name, const char *value, const uint8_t collation[5], Buf *wide) {
    tds_put(out, strlen(name), 1);
    if (!tds_utf16(out, name)) return false;
    tds_put(out, 0, 1);
    tds_put(out, 0xe7, 1); // NVARCHAR(MAX)
    tds_put(out, 0xffff, 2);
    tds_add(out, collation, 5);
    if (!value) { tds_put(out, UINT64_MAX, 8); return true; }
    wide->len = 0;
    if (!tds_utf16(wide, value) || wide->len > INT32_MAX) return false;
    tds_put(out, wide->len, 8);
    if (wide->len) {
        tds_put(out, wide->len, 4);
        tds_add(out, wide->data, wide->len);
    }
    tds_put(out, 0, 4);
    return true;
}

bool tds_query(Buf *out, const Statement *st, uint64_t transaction, const uint8_t collation[5], bool apart) {
    tds_put(out, 22, 4); // ALL_HEADERS length including this field
    tds_put(out, 18, 4);
    tds_put(out, 2, 2); // Transaction Descriptor header
    tds_put(out, transaction, 8);
    tds_put(out, 1, 4); // One outstanding request, including in autocommit
    if (!st->params && !apart) return tds_utf16(out, st->sql);
    if (st->params > 2098 || (st->params && !st->values)) return false;
    tds_put(out, 0xffff, 2);
    tds_put(out, 10, 2); // sp_executesql
    tds_put(out, 0, 2);
    Buf declarations = { 0 }, wide = { 0 };
    for (uint32_t i = 1; i <= st->params; i++) {
        char field[48];
        int n = snprintf(field, sizeof field, "%s@p%u nvarchar(max)", i == 1 ? "" : ",", i);
        tds_add(&declarations, field, (size_t)n);
    }
    tds_put(&declarations, 0, 1);
    bool ok = parameter(out, "", st->sql, collation, &wide) && (!st->params || parameter(out, "", declarations.data, collation, &wide));
    for (uint32_t i = 0; ok && i < st->params; i++) {
        char name[16];
        snprintf(name, sizeof name, "@p%u", i + 1);
        ok = parameter(out, name, st->values[i], collation, &wide);
    }
    free(declarations.data);
    free(wide.data);
    return ok;
}
