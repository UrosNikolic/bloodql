#include "pack.h"

#include <stdlib.h>
#include <string.h>

void buf_room(Buf *b, size_t more) {
    if (b->len + more <= b->cap) return;
    size_t cap = b->cap ? b->cap : 4096;
    while (cap < b->len + more) cap *= 2;
    b->data = realloc(b->data, cap);
    if (!b->data) abort();
    b->cap = cap;
}

void buf_add(Buf *b, const void *data, size_t n) {
    if (!n) return;
    buf_room(b, n);
    memcpy(b->data + b->len, data, n);
    b->len += n;
}

void buf_say(Buf *b, const char *text) { buf_add(b, text, strlen(text)); }

static uint32_t crc_table[8][256];
static pthread_once_t crc_once = PTHREAD_ONCE_INIT;

static void crc_fill(void) {
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++) c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
        crc_table[0][i] = c;
    }
    for (uint32_t i = 0; i < 256; i++) for (int k = 1; k < 8; k++) crc_table[k][i] = crc_table[0][crc_table[k - 1][i] & 255] ^ (crc_table[k - 1][i] >> 8);
}

uint32_t crc32_more(uint32_t crc, const void *data, size_t n) {
    pthread_once(&crc_once, crc_fill);
    const uint8_t *p = data;
    crc = ~crc;
    for (; n >= 8; n -= 8, p += 8) {
        uint32_t a, b;
        memcpy(&a, p, 4);
        memcpy(&b, p + 4, 4);
        a ^= crc;
        crc = crc_table[7][a & 255] ^ crc_table[6][a >> 8 & 255] ^ crc_table[5][a >> 16 & 255] ^ crc_table[4][a >> 24]
            ^ crc_table[3][b & 255] ^ crc_table[2][b >> 8 & 255] ^ crc_table[1][b >> 16 & 255] ^ crc_table[0][b >> 24];
    }
    while (n--) crc = crc_table[0][(crc ^ *p++) & 255] ^ (crc >> 8);
    return ~crc;
}

// ---- deflate, with the letters every program knows by heart

static const uint16_t LENGTH_BASE[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const uint8_t LENGTH_MORE[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const uint16_t FAR_BASE[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
static const uint8_t FAR_MORE[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

static void put(Deflate *d, Buf *out, uint32_t value, int bits) {
    d->bits |= (uint64_t)value << d->count;
    d->count += bits;
    while (d->count >= 8) {
        out->data[out->len++] = (char)d->bits;
        d->bits >>= 8;
        d->count -= 8;
    }
}

static uint32_t turned(uint32_t code, int bits) {
    uint32_t out = 0;
    for (int i = 0; i < bits; i++) out |= (code >> i & 1) << (bits - 1 - i);
    return out;
}

static uint16_t letter_code[288];
static uint8_t letter_bits[288], far_code[30], length_slot[259];
static pthread_once_t letter_once = PTHREAD_ONCE_INIT;

static void letter_fill(void) {
    for (uint32_t i = 0; i < 288; i++) {
        uint32_t code = i < 144 ? 0x30 + i : i < 256 ? 0x190 + i - 144 : i < 280 ? i - 256 : 0xc0 + i - 280;
        letter_bits[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        letter_code[i] = (uint16_t)turned(code, letter_bits[i]);
    }
    for (uint32_t i = 0; i < 30; i++) far_code[i] = (uint8_t)turned(i, 5);
    for (int n = 3; n <= 258; n++) {
        int k = 28;
        while (LENGTH_BASE[k] > n) k--;
        length_slot[n] = (uint8_t)k;
    }
}

enum { HASH = 1 << 15, FARTHEST = 32768 };
static uint32_t hash3(const uint8_t *p) { return ((uint32_t)(p[0] | p[1] << 8 | p[2] << 16) * 2654435761u) >> 17; }

void deflate_block(Deflate *d, Buf *out, const uint8_t *data, size_t n, bool last) {
    pthread_once(&letter_once, letter_fill);
    if (!d->heads) {
        d->heads = malloc(HASH * sizeof *d->heads);
        d->chain = malloc(FARTHEST * sizeof *d->chain);
        if (!d->heads || !d->chain) abort();
    }
    memset(d->heads, 0xff, HASH * sizeof *d->heads);
    buf_room(out, n + n / 8 + 64);
    put(d, out, (last ? 1u : 0u) | 2u, 3);
    for (size_t i = 0; i < n;) {
        size_t best = 0, far = 0, most = n - i < 258 ? n - i : 258;
        if (most >= 4) {
            uint32_t h = hash3(data + i), at = d->heads[h];
            for (int tries = 12; at != UINT32_MAX && i - at <= FARTHEST && tries; tries--) {
                if (data[at + best] == data[i + best]) {
                    size_t k = 0;
                    while (k < most && data[at + k] == data[i + k]) k++;
                    if (k > best) { best = k; far = i - at; if (k == most) break; }
                }
                uint32_t before = d->chain[at % FARTHEST];
                if (before >= at) break;
                at = before;
            }
        }
        size_t step = 1;
        if (best >= 4) {
            int slot = length_slot[best], k = 29;
            while (FAR_BASE[k] > far) k--;
            put(d, out, letter_code[257 + slot], letter_bits[257 + slot]);
            put(d, out, (uint32_t)(best - LENGTH_BASE[slot]), LENGTH_MORE[slot]);
            put(d, out, far_code[k], 5);
            put(d, out, (uint32_t)(far - FAR_BASE[k]), FAR_MORE[k]);
            step = best;
        } else put(d, out, letter_code[data[i]], letter_bits[data[i]]);
        for (size_t k = 0; k < step && i + k + 3 < n; k += step > 32 ? 4 : 1) {
            uint32_t h = hash3(data + i + k);
            d->chain[(i + k) % FARTHEST] = d->heads[h];
            d->heads[h] = (uint32_t)(i + k);
        }
        i += step;
    }
    put(d, out, letter_code[256], letter_bits[256]);
    if (last && d->count) put(d, out, 0, 8 - d->count);
}

void deflate_free(Deflate *d) {
    free(d->heads);
    free(d->chain);
    *d = (Deflate){ 0 };
}

// ---- inflate

enum { WINDOW = 65536, FAST = 10 };

typedef struct { uint16_t fast[1 << FAST], count[16], symbol[288]; } Codes;

struct Inflate {
    size_t (*more)(void *arg, const uint8_t **data);
    bool (*take)(void *arg, const uint8_t *data, size_t n);
    void *arg;
    const uint8_t *in;
    size_t left;
    uint64_t bits;
    int count;
    bool bad;
    // The last bytes that came out, twice as many as anything may look back at.
    uint8_t window[WINDOW];
    size_t at, given;
    bool wrapped;
};

static void fill(Inflate *f) {
    while (f->count <= 56) {
        if (!f->left && !(f->left = f->more(f->arg, &f->in))) return;
        f->bits |= (uint64_t)*f->in++ << f->count;
        f->left--;
        f->count += 8;
    }
}

static uint32_t need(Inflate *f, int n) {
    if (!n) return 0;
    if (f->count < n) fill(f);
    if (f->count < n) { f->bad = true; return 0; }
    uint32_t out = (uint32_t)(f->bits & ((1ull << n) - 1));
    f->bits >>= n;
    f->count -= n;
    return out;
}

static bool codes_of(Codes *c, const uint8_t *lengths, int n) {
    memset(c, 0, sizeof *c);
    for (int i = 0; i < n; i++) c->count[lengths[i]]++;
    c->count[0] = 0;
    int left = 1;
    for (int i = 1; i < 16; i++) {
        left = (left << 1) - c->count[i];
        if (left < 0) return false;
    }
    uint16_t offset[16] = { 0 };
    uint32_t next[16] = { 0 }, code = 0;
    for (int i = 1; i < 15; i++) offset[i + 1] = (uint16_t)(offset[i] + c->count[i]);
    for (int i = 1; i < 16; i++) { code = (code + c->count[i - 1]) << 1; next[i] = code; }
    for (int i = 0; i < n; i++) {
        int bits = lengths[i];
        if (!bits) continue;
        c->symbol[offset[bits]++] = (uint16_t)i;
        uint32_t own = turned(next[bits]++, bits);
        // A symbol of nine bits and its length fit in one number.
        if (bits <= FAST) for (uint32_t k = own; k < 1u << FAST; k += 1u << bits) c->fast[k] = (uint16_t)(i << 4 | bits);
    }
    return true;
}

static int symbol(Inflate *f, const Codes *c) {
    if (f->count < 15) fill(f);
    uint32_t quick = c->fast[f->bits & ((1u << FAST) - 1)];
    if (quick && (int)(quick & 15) <= f->count) {
        f->bits >>= quick & 15;
        f->count -= (int)(quick & 15);
        return (int)(quick >> 4);
    }
    int code = 0, first = 0, index = 0;
    for (int n = 1; n < 16; n++) {
        if (f->count < n) break;
        code |= (int)(f->bits >> (n - 1) & 1);
        int count = c->count[n];
        if (code - count < first) {
            f->bits >>= n;
            f->count -= n;
            return c->symbol[index + (code - first)];
        }
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    f->bad = true;
    return -1;
}

static bool hand(Inflate *f) {
    size_t n = f->at - f->given;
    if (n && !f->take(f->arg, f->window + f->given, n)) return false;
    f->given = f->at;
    if (f->at == WINDOW) { f->at = f->given = 0; f->wrapped = true; }
    return true;
}

static bool byte_out(Inflate *f, uint8_t b) {
    f->window[f->at++] = b;
    return f->at < WINDOW || hand(f);
}

static bool inflate_one(Inflate *f) {
    Codes *letters = malloc(sizeof *letters), *fars = malloc(sizeof *fars);
    if (!letters || !fars) abort();
    f->bad = f->wrapped = false;
    f->at = f->given = 0;
    bool ok = true, last = false;
    while (ok && !last) {
        last = need(f, 1);
        uint32_t kind = need(f, 2);
        if (f->bad || kind == 3) { ok = false; break; }
        if (kind == 0) {
            need(f, f->count & 7);
            uint32_t n = need(f, 16), check = need(f, 16);
            if (f->bad || n != (~check & 0xffff)) { ok = false; break; }
            while (n-- && ok) { uint8_t b = (uint8_t)need(f, 8); ok = !f->bad && byte_out(f, b); }
            continue;
        }
        uint8_t lengths[320] = { 0 };
        if (kind == 1) {
            for (int i = 0; i < 288; i++) lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            codes_of(letters, lengths, 288);
            memset(lengths, 5, 30);
            codes_of(fars, lengths, 30);
        } else {
            static const uint8_t order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
            int many = (int)need(f, 5) + 257, wide = (int)need(f, 5) + 1, few = (int)need(f, 4) + 4;
            if (many > 286 || wide > 30) { ok = false; break; }
            for (int i = 0; i < few; i++) lengths[order[i]] = (uint8_t)need(f, 3);
            if (f->bad || !codes_of(letters, lengths, 19)) { ok = false; break; }
            memset(lengths, 0, sizeof lengths);
            for (int i = 0; i < many + wide && ok;) {
                int s = symbol(f, letters);
                if (s < 0) ok = false;
                else if (s < 16) lengths[i++] = (uint8_t)s;
                else {
                    uint8_t what = 0;
                    if (s == 16) { if (!i) { ok = false; break; } what = lengths[i - 1]; }
                    int times = s == 16 ? 3 + (int)need(f, 2) : s == 17 ? 3 + (int)need(f, 3) : 11 + (int)need(f, 7);
                    if (f->bad || i + times > many + wide) ok = false;
                    else while (times--) lengths[i++] = what;
                }
            }
            if (!ok || !codes_of(letters, lengths, many) || !codes_of(fars, lengths + many, wide)) { ok = false; break; }
        }
        for (;;) {
            int s = symbol(f, letters);
            if (s < 0) { ok = false; break; }
            if (s < 256) { if (!byte_out(f, (uint8_t)s)) { ok = false; break; } continue; }
            if (s == 256) break;
            if (s > 285) { ok = false; break; }
            size_t n = LENGTH_BASE[s - 257] + need(f, LENGTH_MORE[s - 257]);
            int k = symbol(f, fars);
            if (k < 0 || k > 29) { ok = false; break; }
            size_t far = FAR_BASE[k] + need(f, FAR_MORE[k]);
            if (f->bad || (far > f->at && !f->wrapped)) { ok = false; break; }
            size_t from = (f->at + WINDOW - far) % WINDOW;
            while (n-- && ok) { ok = byte_out(f, f->window[from]); from = (from + 1) % WINDOW; }
            if (!ok) break;
        }
    }
    if (ok) ok = hand(f);
    free(letters);
    free(fars);
    return ok;
}

bool inflate_all(size_t (*more)(void *arg, const uint8_t **data), bool (*take)(void *arg, const uint8_t *data, size_t n), void *arg) {
    Inflate *f = calloc(1, sizeof *f);
    if (!f) abort();
    f->more = more;
    f->take = take;
    f->arg = arg;
    bool ok = inflate_one(f);
    free(f);
    return ok;
}

typedef struct { bool (*take)(void *arg, const uint8_t *data, size_t n); void *arg; uint32_t crc, size; } Summed;

static bool summed_take(void *arg, const uint8_t *data, size_t n) {
    Summed *s = arg;
    s->crc = crc32_more(s->crc, data, n);
    s->size += (uint32_t)n;
    return s->take(s->arg, data, n);
}

typedef struct { size_t (*more)(void *arg, const uint8_t **data); Summed sum; } Gunzip;
static size_t gunzip_more(void *arg, const uint8_t **data) { Gunzip *g = arg; return g->more(g->sum.arg, data); }
static bool gunzip_take(void *arg, const uint8_t *data, size_t n) { return summed_take(&((Gunzip *)arg)->sum, data, n); }

bool gunzip_all(size_t (*more)(void *arg, const uint8_t **data), bool (*take)(void *arg, const uint8_t *data, size_t n), void *arg) {
    Gunzip g = { more, { take, arg, 0, 0 } };
    Inflate *f = calloc(1, sizeof *f);
    if (!f) abort();
    f->more = gunzip_more;
    f->take = gunzip_take;
    f->arg = &g;
    bool ok = true;
    // A gzip file can be several of them in a row. Anything else behind the last one is only padding.
    for (int part = 0; ok; part++) {
        uint32_t mark = need(f, 16);
        if (f->bad || mark != 0x8b1f) { ok = part > 0; break; }
        uint32_t way = need(f, 8), flags = need(f, 8);
        need(f, 32);
        need(f, 16);
        if (flags & 4) for (uint32_t n = need(f, 16); n-- && !f->bad;) need(f, 8);
        for (int bit = 8; bit <= 16; bit *= 2) if (flags & (uint32_t)bit) while (need(f, 8) && !f->bad) {}
        if (flags & 2) need(f, 16);
        g.sum.crc = g.sum.size = 0;
        ok = !f->bad && way == 8 && inflate_one(f);
        if (!ok) break;
        need(f, f->count & 7);
        uint32_t crc = need(f, 32), size = need(f, 32);
        ok = !f->bad && crc == g.sum.crc && size == g.sum.size;
    }
    free(f);
    return ok;
}

typedef struct { const uint8_t *data; size_t n; Buf *out; size_t most; } Memory;

static size_t memory_more(void *arg, const uint8_t **data) {
    Memory *m = arg;
    size_t n = m->n;
    *data = m->data;
    m->n = 0;
    return n;
}

static bool memory_take(void *arg, const uint8_t *data, size_t n) {
    Memory *m = arg;
    if (m->out->len + n > m->most) return false;
    buf_add(m->out, data, n);
    return true;
}

bool inflate_memory(const uint8_t *data, size_t n, int wrap, Buf *out, size_t most) {
    if (wrap && n > 18 && data[0] == 0x1f && data[1] == 0x8b) {
        size_t at = 10;
        uint8_t flags = data[3];
        if (flags & 4) { at += 2u + data[at] + (size_t)(data[at + 1] << 8); }
        for (int bit = 8; bit <= 16; bit *= 2) if (flags & bit) { while (at < n && data[at]) at++; at++; }
        if (flags & 2) at += 2;
        if (at >= n) return false;
        data += at;
        n -= at;
    } else if (wrap && n > 2 && (data[0] & 15) == 8) { data += 2; n -= 2; }
    Memory m = { data, n, out, most };
    return inflate_all(memory_more, memory_take, &m);
}

// ---- snappy

static void snappy_plain(Buf *out, const uint8_t *data, size_t n) {
    while (n) {
        size_t some = n < 65536 ? n : 65536;
        uint8_t head[3];
        size_t size = 1;
        if (some <= 60) head[0] = (uint8_t)((some - 1) << 2);
        else if (some <= 256) { head[0] = 60 << 2; head[1] = (uint8_t)(some - 1); size = 2; }
        else { head[0] = 61 << 2; head[1] = (uint8_t)(some - 1); head[2] = (uint8_t)((some - 1) >> 8); size = 3; }
        buf_add(out, head, size);
        buf_add(out, data, some);
        data += some;
        n -= some;
    }
}

void snappy_pack(Buf *out, const uint8_t *data, size_t n) {
    uint8_t head[5];
    size_t k = 0;
    for (size_t left = n;; left >>= 7) { head[k++] = (uint8_t)(left > 127 ? left | 128 : left); if (left <= 127) break; }
    buf_add(out, head, k);
    uint16_t *table = malloc(16384 * sizeof *table);
    if (!table) abort();
    // Every 64 KB stand alone, so a place fits in 16 bits.
    for (size_t start = 0; start < n; start += 65536) {
        const uint8_t *p = data + start;
        size_t size = n - start < 65536 ? n - start : 65536, plain = 0, i = 1;
        memset(table, 0, 16384 * sizeof *table);
        size_t misses = 0;
        while (size > 8 && i + 8 < size) {
            uint32_t now, then;
            memcpy(&now, p + i, 4);
            uint32_t h = (now * 0x1e35a7bdu) >> 18;
            size_t at = table[h];
            table[h] = (uint16_t)i;
            memcpy(&then, p + at, 4);
            if (now != then || at >= i) { i += 1 + (misses++ >> 5); continue; }
            misses = 0;
            size_t len = 4;
            while (i + len < size && p[at + len] == p[i + len]) len++;
            if (i > plain) snappy_plain(out, p + plain, i - plain);
            size_t far = i - at;
            i += len;
            plain = i;
            while (len) {
                size_t some = len > 64 ? (len < 68 ? 60 : 64) : len;
                uint8_t copy[3] = { (uint8_t)((some - 1) << 2 | 2), (uint8_t)far, (uint8_t)(far >> 8) };
                buf_add(out, copy, 3);
                len -= some;
            }
        }
        if (size > plain) snappy_plain(out, p + plain, size - plain);
    }
    free(table);
}

bool snappy_unpack(const uint8_t *data, size_t n, Buf *out, size_t most) {
    const uint8_t *end = data + n;
    uint64_t size = 0;
    for (int shift = 0;; shift += 7) {
        if (data == end || shift > 35) return false;
        size |= (uint64_t)(*data & 127) << shift;
        if (*data++ < 128) break;
    }
    // Three bytes give 64 at the most, so whoever claims more is wrong.
    if (size > most || size / 32 > n) return false;
    size_t base = out->len, stop = base + (size_t)size;
    buf_room(out, (size_t)size + 1);
    while (data < end) {
        uint8_t tag = *data++;
        size_t len = tag >> 2, far = 0;
        if ((tag & 3) == 0) {
            if (len >= 60) {
                size_t more = len - 59;
                if ((size_t)(end - data) < more) return false;
                len = 0;
                for (size_t i = 0; i < more; i++) len |= (size_t)*data++ << (8 * i);
            }
            len++;
            if ((size_t)(end - data) < len || out->len + len > stop) return false;
            memcpy(out->data + out->len, data, len);
            out->len += len;
            data += len;
            continue;
        }
        size_t more = (tag & 3) == 1 ? 1 : (tag & 3) == 2 ? 2 : 4;
        if ((size_t)(end - data) < more) return false;
        if (more == 1) { len = (tag >> 2 & 7) + 4; far = (size_t)(tag >> 5) << 8 | data[0]; }
        else { len++; for (size_t i = 0; i < more; i++) far |= (size_t)data[i] << (8 * i); }
        data += more;
        if (!far || far > out->len - base || out->len + len > stop) return false;
        for (; len; len--, out->len++) out->data[out->len] = out->data[out->len - far];
    }
    return out->len == stop;
}
