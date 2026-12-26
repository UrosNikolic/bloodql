#include "tds.h"
#include "codepages.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

// The second byte of a pair goes from 0x40 to 0xfe, and the first one begins at 0x81.
enum { LOW = 0x40, SPAN = 0xff - LOW, LEAD = 0x81, NONE = 0xfffd };

struct CodePage {
    const char *alone, *pairs;
    uint16_t *one, *two;
    size_t leads;
};

static struct CodePage pages[] = {
    { CP1252, NULL, NULL, NULL, 0 }, { CP437, NULL, NULL, NULL, 0 }, { CP850, NULL, NULL, NULL, 0 }, { CP874, NULL, NULL, NULL, 0 },
    { CP1250, NULL, NULL, NULL, 0 }, { CP1251, NULL, NULL, NULL, 0 }, { CP1253, NULL, NULL, NULL, 0 }, { CP1254, NULL, NULL, NULL, 0 },
    { CP1255, NULL, NULL, NULL, 0 }, { CP1256, NULL, NULL, NULL, 0 }, { CP1257, NULL, NULL, NULL, 0 }, { CP1258, NULL, NULL, NULL, 0 },
    { CP932, CP932_PAIRS, NULL, NULL, 0 }, { CP936, CP936_PAIRS, NULL, NULL, 0 }, { CP949, CP949_PAIRS, NULL, NULL, 0 }, { CP950, CP950_PAIRS, NULL, NULL, 0 },
};
enum { WESTERN, P437, P850, THAI, CENTRAL, CYRILLIC, GREEK, TURKISH, HEBREW, ARABIC, BALTIC, VIETNAMESE, JAPANESE, CHINESE, KOREAN, TAIWANESE };

// The first two bytes of a collation name its language.
static int by_language(unsigned language) {
    switch (language) {
        case 0x041e: return THAI;
        case 0x0411: return JAPANESE;
        case 0x0804: return CHINESE;
        case 0x0412: return KOREAN;
        case 0x0404: case 0x0c04: case 0x1404: return TAIWANESE;
        case 0x0405: case 0x040e: case 0x0415: case 0x0418: case 0x041a: case 0x041b: case 0x041c: case 0x0424: case 0x0442: case 0x081a: case 0x141a: return CENTRAL;
        case 0x0419: case 0x0422: case 0x042f: case 0x043f: case 0x0444: case 0x046d: case 0x0485: case 0x082c: case 0x0c1a: case 0x201a: return CYRILLIC;
        case 0x0408: return GREEK;
        case 0x041f: case 0x042c: case 0x0443: return TURKISH;
        case 0x040d: return HEBREW;
        case 0x0401: case 0x0420: case 0x0429: case 0x0480: case 0x048c: return ARABIC;
        case 0x0425: case 0x0426: case 0x0427: return BALTIC;
        case 0x042a: return VIETNAMESE;
        default: return WESTERN;
    }
}

// The oldest collations have a number of their own, which says more than their language.
static int by_order(unsigned order) {
    if (order >= 30 && order <= 34) return P437;
    if ((order >= 40 && order <= 49) || (order >= 55 && order <= 61)) return P850;
    if (order >= 80 && order <= 98) return CENTRAL;
    if (order >= 104 && order <= 108) return CYRILLIC;
    if (order >= 112 && order <= 124) return GREEK;
    if (order >= 128 && order <= 130) return TURKISH;
    if (order >= 136 && order <= 138) return HEBREW;
    if (order >= 144 && order <= 146) return ARABIC;
    if (order >= 152 && order <= 160) return BALTIC;
    return WESTERN;
}

static size_t letters(const char *text, size_t bytes, uint16_t **out) {
    uint16_t *to = malloc(bytes * sizeof *to);
    if (!to) abort();
    size_t n = 0;
    for (const uint8_t *p = (const uint8_t *)text, *end = p + bytes; p < end; n++) {
        if (*p < 0x80) to[n] = *p++;
        else if (*p < 0xe0) { to[n] = (uint16_t)((p[0] & 0x1f) << 6 | (p[1] & 0x3f)); p += 2; }
        else { to[n] = (uint16_t)((p[0] & 0x0f) << 12 | (p[1] & 0x3f) << 6 | (p[2] & 0x3f)); p += 3; }
    }
    *out = to;
    return n;
}

static pthread_mutex_t filling = PTHREAD_MUTEX_INITIALIZER;

// Only the pages somebody meets take memory.
const struct CodePage *codepage_of(const uint8_t collation[5]) {
    struct CodePage *page = &pages[collation[4] ? by_order(collation[4]) : by_language((unsigned)tds_le(collation, 2))];
    pthread_mutex_lock(&filling);
    if (!page->one) {
        if (page->pairs) page->leads = letters(page->pairs, strlen(page->pairs), &page->two) / SPAN;
        letters(page->alone, strlen(page->alone), &page->one);
    }
    pthread_mutex_unlock(&filling);
    return page;
}

void codepage_text(Buf *out, const struct CodePage *page, const uint8_t *p, size_t n) {
    // No letter takes more than three bytes.
    tds_reserve(out, out->len + n * 3);
    uint8_t *to = (uint8_t *)out->data + out->len;
    for (const uint8_t *end = p + n; p < end; ) {
        if (*p < 0x80) { *to++ = *p++; continue; }
        unsigned c = page->one[*p - 0x80];
        if (c == NONE && page->two && *p >= LEAD && (size_t)(*p - LEAD) < page->leads && end - p > 1 && p[1] >= LOW && p[1] < 0xff) {
            c = page->two[(size_t)(*p - LEAD) * SPAN + p[1] - LOW];
            p++;
        }
        p++;
        if (c < 0x80) *to++ = (uint8_t)c;
        else if (c < 0x800) { *to++ = (uint8_t)(0xc0 | c >> 6); *to++ = (uint8_t)(0x80 | (c & 0x3f)); }
        else { *to++ = (uint8_t)(0xe0 | c >> 12); *to++ = (uint8_t)(0x80 | (c >> 6 & 0x3f)); *to++ = (uint8_t)(0x80 | (c & 0x3f)); }
    }
    out->len = (size_t)(to - (uint8_t *)out->data);
}
