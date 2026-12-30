// Vectors of MySQL 9 and MariaDB. On the way they are the bytes of small numbers, and people read and write `[1,0.5,-2.25]`.
#include "vector.h"
#include "pack.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *digits_to(char *out, uint64_t n, unsigned least) {
    char back[20];
    unsigned many = 0;
    do back[many++] = (char)('0' + n % 10); while (n /= 10);
    while (many < least) back[many++] = '0';
    while (many) *out++ = back[--many];
    return out;
}

// The shortest text that is read back as the same number. One vector has thousands of them, so the usual ones do without printf.
static size_t small_text(char *out, size_t room, float n) {
    float size = fabsf(n);
    char *to = out;
    if (size < 1e6f && (size >= 1e-4f || n == 0)) {
        double unit = 1;
        for (unsigned places = 0; places <= 13; places++, unit *= 10) {
            double whole = nearbyint((double)size * unit);
            if (whole >= 1e15) break;
            // The quotient can be off in its last bit, so its neighbours have to give the same number too.
            double near = whole / unit;
            if ((float)near != size || (float)(near * (1 + 0x1p-51)) != size || (float)(near * (1 - 0x1p-51)) != size) continue;
            uint64_t all = (uint64_t)whole, part = (uint64_t)unit;
            if (n < 0) *to++ = '-';
            to = digits_to(to, all / part, 1);
            if (places) { *to++ = '.'; to = digits_to(to, all % part, places); }
            return (size_t)(to - out);
        }
    }
    int len = 0;
    for (int digits = 6; digits <= 9; digits++) {
        len = snprintf(out, room, "%.*g", digits, (double)n);
        if (strtof(out, NULL) == n) break;
    }
    return (size_t)len;
}

void vector_text(Buf *out, const char *data, size_t n) {
    out->len = 0;
    buf_room(out, n * 4 + 2);
    buf_add(out, "[", 1);
    for (size_t i = 0; i + 4 <= n; i += 4) {
        const uint8_t *b = (const uint8_t *)data + i;
        uint32_t bits = b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
        float one;
        memcpy(&one, &bits, 4);
        char text[40];
        if (i) buf_add(out, ",", 1);
        buf_add(out, text, small_text(text, sizeof text, one));
    }
    buf_add(out, "]", 1);
}

bool vector_hex(Buf *out, const char *text, size_t n) {
    static const char hex[] = "0123456789abcdef";
    const char *p = text, *end = text + n;
    size_t before = out->len;
    while (p < end && (*p == ' ' || *p == '\n' || *p == '\t')) p++;
    while (end > p && (end[-1] == ' ' || end[-1] == '\n' || end[-1] == '\t')) end--;
    // PostgreSQL has braces around a list.
    if (end - p < 2 || !((*p == '[' && end[-1] == ']') || (*p == '{' && end[-1] == '}'))) return false;
    p++;
    end--;
    buf_add(out, "x'", 2);
    for (bool first = true; p < end || !first; first = false) {
        char one[64];
        size_t k = 0;
        while (p < end && *p != ',') { if (*p != ' ' && *p != '\n' && *p != '\t' && *p != '\r') { if (k + 1 >= sizeof one) goto no; one[k++] = *p; } p++; }
        one[k] = 0;
        char *stop;
        // Only numbers as people write them. `strtof` would also read `nan`, `inf` and `0x1p3`.
        if (!k || strspn(one, "+-0123456789.eE") != k) goto no;
        float f = strtof(one, &stop);
        if (*stop || !isfinite(f)) goto no;
        uint32_t bits;
        memcpy(&bits, &f, 4);
        for (int i = 0; i < 4; i++, bits >>= 8) { char two[2] = { hex[bits >> 4 & 15], hex[bits & 15] }; buf_add(out, two, 2); }
        if (p >= end) break;
        p++;
    }
    buf_add(out, "'", 1);
    return true;
no:
    out->len = before;
    return false;
}
