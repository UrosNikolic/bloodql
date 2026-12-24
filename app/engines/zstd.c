// Zstandard and LZ4 back to bytes, from memory to memory. Most Parquet files are packed with one of them.
// It follows RFC 8878. Nothing here trusts the input. Whatever does not add up ends with `false`.
#include "pack.h"
#include <stdlib.h>
#include <string.h>

enum { BLOCK = 128 * 1024 };

// Bits that are read from the end of a piece towards its start.
typedef struct { const uint8_t *data; int64_t at, size; } Back;

static bool back_open(Back *b, const uint8_t *data, size_t n) {
    if (n == 0 || data[n - 1] == 0) return false;
    b->data = data;
    b->size = (int64_t)n;
    // The highest bit that is set only marks where the bits begin.
    b->at = (int64_t)n * 8 - 8 + (31 - __builtin_clz(data[n - 1]));
    return true;
}

// The next `n` bits, up to 56 of them. Before the start of the piece everything is zero, and `at` goes below it.
static inline uint64_t back_look(const Back *b, int n) {
    int64_t from = b->at - n;
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    if (from >= 0 && (from >> 3) + 8 <= b->size) {
        uint64_t v;
        memcpy(&v, b->data + (from >> 3), 8);
        return (v >> (from & 7)) & ((1ull << n) - 1);
    }
#endif
    if (n == 0) return 0;
    uint64_t v = 0;
    int64_t byte = from >> 3;
    int skip = (int)(from & 7);
    for (int i = 0; i < 8; i++) {
        int64_t k = byte + i;
        if (k >= 0 && k * 8 < b->at) v |= (uint64_t)b->data[k] << (8 * i);
    }
    return (v >> skip) & ((1ull << n) - 1);
}

static inline uint64_t back_take(Back *b, int n) {
    uint64_t v = back_look(b, n);
    b->at -= n;
    return v;
}

typedef struct { uint8_t symbol, bits; uint16_t base; } State;
typedef struct { State states[512]; int log; bool ready; } Table;

static bool table_make(Table *t, const int16_t *odds, int symbols, int log) {
    int size = 1 << log, high = size;
    uint16_t next[256];
    for (int s = 0; s < symbols; s++) {
        if (odds[s] == -1) { t->states[--high].symbol = (uint8_t)s; next[s] = 1; }
        else next[s] = (uint16_t)odds[s];
    }
    int step = (size >> 1) + (size >> 3) + 3, at = 0;
    for (int s = 0; s < symbols; s++) for (int i = 0; i < odds[s]; i++) {
        t->states[at].symbol = (uint8_t)s;
        do at = (at + step) & (size - 1); while (at >= high);
    }
    if (at != 0) return false;
    for (int i = 0; i < size; i++) {
        State *x = &t->states[i];
        uint16_t n = next[x->symbol]++;
        if (n == 0) return false;
        x->bits = (uint8_t)(log - (31 - __builtin_clz(n)));
        x->base = (uint16_t)((n << x->bits) - size);
    }
    t->log = log;
    t->ready = true;
    return true;
}

// How often each symbol comes, which stands in front of what was packed with it. Returns how many bytes that took, or 0.
static size_t table_read(Table *t, const uint8_t *p, size_t n, int most_log, int most_symbols) {
    uint64_t bits = 0;
    size_t at = 0;
    int have = 0;
#define FILL(k) while (have < (k)) { bits |= (uint64_t)(at < n ? p[at] : 0) << have; at++; have += 8; if (at > n + 4) return 0; }
    FILL(4)
    int log = (int)(bits & 15) + 5;
    bits >>= 4; have -= 4;
    if (log > most_log) return 0;
    int left = 1 << log, symbols = 0;
    int16_t odds[256] = { 0 };
    while (left > 0) {
        if (symbols >= most_symbols) return 0;
        // A value takes one bit less when it is small, since no more than what is left can come.
        int need = 32 - __builtin_clz((unsigned)left + 1);
        FILL(need)
        int value = (int)(bits & ((1u << need) - 1));
        int low = (1 << (need - 1)) - 1, spare = (1 << need) - 1 - (left + 1);
        if ((value & low) < spare) { value &= low; bits >>= need - 1; have -= need - 1; }
        else { if (value > low) value -= spare; bits >>= need; have -= need; }
        int odd = value - 1;
        left -= odd < 0 ? 1 : odd;
        if (left < 0) return 0;
        odds[symbols++] = (int16_t)odd;
        if (odd == 0) for (;;) {
            FILL(2)
            int more = (int)(bits & 3);
            bits >>= 2; have -= 2;
            symbols += more;
            if (symbols > most_symbols) return 0;
            if (more != 3) break;
        }
    }
#undef FILL
    size_t used = at - (size_t)(have / 8);
    if (used > n || !table_make(t, odds, symbols, log)) return 0;
    return used;
}

typedef struct { uint8_t symbol, bits; } Code;

typedef struct {
    Table lengths, offsets, matches;
    Code codes[2048];
    int longest;
    uint8_t literals[BLOCK + 32];
    size_t many;
    uint64_t last[3];
} Zstd;

static bool codes_make(Zstd *z, uint8_t *weights, int n) {
    uint32_t sum = 0;
    for (int i = 0; i < n; i++) { if (weights[i] > 11) return false; if (weights[i]) sum += 1u << (weights[i] - 1); }
    if (sum == 0) return false;
    int most = 32 - __builtin_clz(sum);
    uint32_t left = (1u << most) - sum;
    if (most > 11 || (left & (left - 1))) return false;
    // The weight of the last symbol is not written, since it follows from the others.
    weights[n++] = (uint8_t)(32 - __builtin_clz(left));
    uint32_t at = 0;
    for (int w = 1; w <= most; w++) for (int s = 0; s < n; s++) if (weights[s] == w) {
        for (uint32_t k = 0; k < 1u << (w - 1); k++) z->codes[at++] = (Code){ (uint8_t)s, (uint8_t)(most + 1 - w) };
    }
    z->longest = most;
    return at == 1u << most;
}

static size_t codes_read(Zstd *z, const uint8_t *p, size_t n) {
    uint8_t weights[256];
    int many = 0;
    if (n < 1) return 0;
    size_t size = p[0];
    if (size >= 128) {
        many = (int)size - 127;
        size = (size_t)(many + 1) / 2;
        if (size + 1 > n) return 0;
        for (int i = 0; i < many; i++) weights[i] = i % 2 ? p[1 + i / 2] & 15 : p[1 + i / 2] >> 4;
    } else {
        Table t;
        Back b;
        if (size + 1 > n) return 0;
        size_t used = table_read(&t, p + 1, size, 6, 256);
        if (used == 0 || used >= size || !back_open(&b, p + 1 + used, size - used)) return 0;
        // Two states take turns, and it ends when the bits do.
        uint64_t one = back_take(&b, t.log), two = back_take(&b, t.log);
        if (b.at < 0) return 0;
        for (;;) {
            if (many > 253) return 0;
            State *x = &t.states[one];
            weights[many++] = x->symbol;
            if (b.at < x->bits) { weights[many++] = t.states[two].symbol; break; }
            one = x->base + back_take(&b, x->bits);
            uint64_t swap = one; one = two; two = swap;
        }
    }
    return codes_make(z, weights, many) ? size + 1 : 0;
}

static bool codes_run(const Zstd *z, const uint8_t *p, size_t n, uint8_t *out, size_t many) {
    Back b;
    if (!back_open(&b, p, n)) return false;
    size_t i = 0;
    int log = z->longest;
    while (i < many) {
        // Four symbols fit in what is looked at once.
        if (many - i >= 4 && b.at >= 64) {
            uint64_t v = back_look(&b, 48);
            int left = 48;
            for (int k = 0; k < 4; k++) { Code c = z->codes[(v >> (left - log)) & ((1u << log) - 1)]; out[i++] = c.symbol; left -= c.bits; }
            b.at -= 48 - left;
            continue;
        }
        Code c = z->codes[back_look(&b, log)];
        out[i++] = c.symbol;
        b.at -= c.bits;
        if (b.at < 0) return false;
    }
    return b.at == 0;
}

static size_t literals_read(Zstd *z, const uint8_t *p, size_t n) {
    if (n < 1) return 0;
    int type = p[0] & 3, form = p[0] >> 2 & 3;
    size_t head, size, packed = 0;
    if (type < 2) {
        head = form == 1 ? 2 : form == 3 ? 3 : 1;
        if (n < head) return 0;
        size = head == 1 ? p[0] >> 3 : head == 2 ? (size_t)p[0] >> 4 | (size_t)p[1] << 4 : (size_t)p[0] >> 4 | (size_t)p[1] << 4 | (size_t)p[2] << 12;
        if (size > BLOCK || head + (type == 0 ? size : 1) > n) return 0;
        if (type == 0) memcpy(z->literals, p + head, size); else memset(z->literals, p[head], size);
        z->many = size;
        return head + (type == 0 ? size : 1);
    }
    head = form < 2 ? 3 : (size_t)form + 2;
    if (n < head) return 0;
    uint64_t v = 0;
    for (size_t i = 0; i < head; i++) v |= (uint64_t)p[i] << (8 * i);
    int wide = form < 2 ? 10 : form == 2 ? 14 : 18;
    size = v >> 4 & ((1u << wide) - 1);
    packed = v >> (4 + wide) & ((1u << wide) - 1);
    if (size > BLOCK || head + packed > n) return 0;
    const uint8_t *q = p + head;
    size_t left = packed;
    if (type == 2) {
        size_t used = codes_read(z, q, left);
        if (used == 0) return 0;
        q += used;
        left -= used;
    } else if (z->longest == 0) return 0;
    if (form == 0) { if (!codes_run(z, q, left, z->literals, size)) return 0; }
    else {
        if (left < 6 || size < 6) return 0;
        size_t a = q[0] | (size_t)q[1] << 8, b = q[2] | (size_t)q[3] << 8, c = q[4] | (size_t)q[5] << 8, each = (size + 3) / 4;
        q += 6;
        left -= 6;
        if (a + b + c > left || each * 3 > size) return 0;
        if (!codes_run(z, q, a, z->literals, each) || !codes_run(z, q + a, b, z->literals + each, each) || !codes_run(z, q + a + b, c, z->literals + each * 2, each)
            || !codes_run(z, q + a + b + c, left - a - b - c, z->literals + each * 3, size - each * 3)) return 0;
    }
    z->many = size;
    return head + packed;
}

static const uint32_t length_base[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 18, 20, 22, 24, 28, 32, 40, 48, 64, 128, 256, 512, 1024, 2048, 4096, 8192, 16384, 32768, 65536 };
static const uint8_t length_bits[] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 3, 3, 4, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };
static const uint32_t match_base[] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 37, 39, 41, 43, 47, 51, 59, 67, 83, 99, 131, 259, 515, 1027, 2051, 4099, 8195, 16387, 32771, 65539 };
static const uint8_t match_bits[] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 3, 3, 4, 4, 5, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };
static const int16_t length_odds[] = { 4, 3, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 3, 2, 1, 1, 1, 1, 1, -1, -1, -1, -1 };
static const int16_t match_odds[] = { 1, 4, 3, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, -1, -1, -1, -1, -1, -1, -1 };
static const int16_t offset_odds[] = { 1, 1, 1, 1, 1, 1, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, -1, -1, -1, -1, -1 };

static bool table_choose(Table *t, int mode, const uint8_t **p, const uint8_t *end, const int16_t *usual, int symbols, int log, int most_log) {
    if (mode == 0) return table_make(t, usual, symbols, log);
    if (mode == 1) {
        if (*p >= end || **p >= symbols + (symbols == 29 ? 3 : 0)) return false;
        t->states[0] = (State){ *(*p)++, 0, 0 };
        t->log = 0;
        t->ready = true;
        return true;
    }
    if (mode == 3) return t->ready;
    size_t used = table_read(t, *p, (size_t)(end - *p), most_log, symbols + (symbols == 29 ? 3 : 0));
    *p += used;
    return used > 0;
}

static bool block_run(Zstd *z, const uint8_t *p, size_t n, Buf *out, size_t start, size_t most) {
    const uint8_t *end = p + n;
    size_t used = literals_read(z, p, n);
    if (used == 0 || used >= n) return false;
    p += used;
    uint32_t many = *p++;
    if (many >= 128) {
        if (many < 255) { if (p >= end) return false; many = ((many - 128) << 8) + *p++; }
        else { if (end - p < 2) return false; many = p[0] + ((uint32_t)p[1] << 8) + 0x7F00; p += 2; }
    }
    size_t taken = 0;
    if (many) {
        if (p >= end) return false;
        int modes = *p++;
        if (modes & 3) return false;
        if (!table_choose(&z->lengths, modes >> 6, &p, end, length_odds, 36, 6, 9)) return false;
        if (!table_choose(&z->offsets, modes >> 4 & 3, &p, end, offset_odds, 29, 5, 8)) return false;
        if (!table_choose(&z->matches, modes >> 2 & 3, &p, end, match_odds, 53, 6, 9)) return false;
        Back b;
        if (!back_open(&b, p, (size_t)(end - p))) return false;
        uint64_t ls = back_take(&b, z->lengths.log), os = back_take(&b, z->offsets.log), ms = back_take(&b, z->matches.log);
        for (uint32_t i = 0; i < many; i++) {
            const State *l = &z->lengths.states[ls], *o = &z->offsets.states[os], *m = &z->matches.states[ms];
            if (o->symbol > 31 || l->symbol > 35 || m->symbol > 52) return false;
            uint64_t far = (1ull << o->symbol) + back_take(&b, o->symbol);
            size_t match = match_base[m->symbol] + back_take(&b, match_bits[m->symbol]);
            size_t length = length_base[l->symbol] + back_take(&b, length_bits[l->symbol]);
            if (i + 1 < many) {
                ls = l->base + back_take(&b, l->bits);
                ms = m->base + back_take(&b, m->bits);
                os = o->base + back_take(&b, o->bits);
            }
            if (b.at < 0) return false;
            // The first three mean one of the last distances again.
            if (far > 3) { far -= 3; z->last[2] = z->last[1]; z->last[1] = z->last[0]; z->last[0] = far; }
            else {
                uint64_t k = far - 1 + (length == 0);
                if (k == 0) far = z->last[0];
                else {
                    far = k == 3 ? z->last[0] - 1 : z->last[k];
                    if (k != 1) z->last[2] = z->last[1];
                    z->last[1] = z->last[0];
                    z->last[0] = far;
                }
            }
            if (length > z->many - taken || out->len - start + length + match > most || far == 0) return false;
            buf_room(out, length + match + 16);
            memcpy(out->data + out->len, z->literals + taken, length);
            out->len += length;
            taken += length;
            if (far > out->len - start) return false;
            char *to = out->data + out->len;
            const char *from = to - far;
            if (far >= match) memcpy(to, from, match); else for (size_t k = 0; k < match; k++) to[k] = from[k];
            out->len += match;
        }
        if (b.at != 0) return false;
    }
    if (out->len - start + z->many - taken > most) return false;
    buf_add(out, z->literals + taken, z->many - taken);
    return true;
}

bool zstd_unpack(const uint8_t *data, size_t n, Buf *out, size_t most) {
    size_t at = 0, all = out->len;
    bool any = false, good = false;
    Zstd *z = malloc(sizeof *z);
    if (!z) abort();
    while (at < n) {
        if (n - at < 5) goto done;
        uint32_t magic = data[at] | (uint32_t)data[at + 1] << 8 | (uint32_t)data[at + 2] << 16 | (uint32_t)data[at + 3] << 24;
        at += 4;
        if ((magic & 0xFFFFFFF0u) == 0x184D2A50u) {
            if (n - at < 4) goto done;
            size_t skip = data[at] | (size_t)data[at + 1] << 8 | (size_t)data[at + 2] << 16 | (size_t)data[at + 3] << 24;
            at += 4;
            if (skip > n - at) goto done;
            at += skip;
            continue;
        }
        if (magic != 0xFD2FB528u) goto done;
        int about = data[at++];
        bool single = about & 32;
        static const size_t dict[] = { 0, 1, 2, 4 }, sizes[] = { 0, 2, 4, 8 };
        size_t skip = (single ? 0 : 1) + dict[about & 3] + ((about >> 6) == 0 && single ? 1 : sizes[about >> 6]);
        // A file packed with a dictionary of its own cannot be read without it.
        for (size_t i = 0; i < dict[about & 3]; i++) if (at + (single ? 0 : 1) + i >= n || data[at + (single ? 0 : 1) + i]) goto done;
        if (about & 8 || skip > n - at) goto done;
        at += skip;
        z->lengths.ready = z->offsets.ready = z->matches.ready = false;
        z->longest = 0;
        z->last[0] = 1; z->last[1] = 4; z->last[2] = 8;
        size_t start = out->len;
        for (bool last = false; !last;) {
            if (n - at < 3) goto done;
            uint32_t head = data[at] | (uint32_t)data[at + 1] << 8 | (uint32_t)data[at + 2] << 16;
            at += 3;
            last = head & 1;
            size_t size = head >> 3, left = most - (start - all);
            int type = head >> 1 & 3;
            if (type == 3 || (type != 1 && size > n - at) || size > BLOCK) goto done;
            if (type == 2) { if (!block_run(z, data + at, size, out, start, left)) goto done; at += size; continue; }
            if (out->len - all + size > most) goto done;
            if (type == 0) { buf_add(out, data + at, size); at += size; continue; }
            if (at >= n) goto done;
            buf_room(out, size);
            memset(out->data + out->len, data[at++], size);
            out->len += size;
        }
        if (about & 4) { if (n - at < 4) goto done; at += 4; }
        any = true;
    }
    good = any;
done:
    free(z);
    return good;
}

bool lz4_unpack(const uint8_t *data, size_t n, Buf *out, size_t most) {
    size_t at = 0, start = out->len;
    while (at < n) {
        int token = data[at++];
        size_t length = (size_t)token >> 4;
        if (length == 15) for (int b = 255; b == 255;) { if (at >= n) return false; b = data[at++]; length += (size_t)b; }
        if (length > n - at || out->len - start + length > most) return false;
        buf_add(out, data + at, length);
        at += length;
        if (at == n) return true;
        if (n - at < 2) return false;
        size_t far = data[at] | (size_t)data[at + 1] << 8, match = (size_t)(token & 15) + 4;
        at += 2;
        if (match == 19) for (int b = 255; b == 255;) { if (at >= n) return false; b = data[at++]; match += (size_t)b; }
        if (far == 0 || far > out->len - start || out->len - start + match > most) return false;
        buf_room(out, match);
        char *to = out->data + out->len;
        for (size_t k = 0; k < match; k++) to[k] = to[(ptrdiff_t)k - (ptrdiff_t)far];
        out->len += match;
    }
    return n == 0;
}
