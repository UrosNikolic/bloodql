#include "zip.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void put16(Buf *b, uint32_t v) { uint8_t x[2] = { (uint8_t)v, (uint8_t)(v >> 8) }; buf_add(b, x, 2); }
static void put32(Buf *b, uint32_t v) { put16(b, v & 0xffff); put16(b, v >> 16); }
static void put64(Buf *b, uint64_t v) { put32(b, (uint32_t)v); put32(b, (uint32_t)(v >> 32)); }

void zip_begin(Zip *z, Buf *out, uint64_t before, const char *name) {
    z->now = (ZipEntry){ .at = before + out->len };
    snprintf(z->now.name, sizeof z->now.name, "%s", name);
    z->deflate.bits = 0;
    z->deflate.count = 0;
    // The sizes follow the data, which bit 3 says. Bit 11 is for names in UTF-8. The date is 1 January 1980.
    put32(out, 0x04034b50);
    put16(out, 45);
    put16(out, 8 | 2048);
    put16(out, 8);
    put32(out, 0x00210000);
    put32(out, 0);
    put32(out, 0xffffffff);
    put32(out, 0xffffffff);
    put16(out, (uint32_t)strlen(z->now.name));
    // With this part every reader expects sizes of 64 bits behind the data.
    put16(out, 20);
    buf_say(out, z->now.name);
    put16(out, 1);
    put16(out, 16);
    put64(out, 0);
    put64(out, 0);
}

void zip_some(Zip *z, Buf *out, const void *data, size_t n, bool last) {
    z->now.crc = crc32_more(z->now.crc, data, n);
    z->now.size += n;
    size_t before = out->len;
    deflate_block(&z->deflate, out, data, n, last);
    z->now.packed += out->len - before;
    if (!last) return;
    put32(out, 0x08074b50);
    put32(out, z->now.crc);
    put64(out, z->now.packed);
    put64(out, z->now.size);
    z->entries = realloc(z->entries, (z->count + 1) * sizeof *z->entries);
    if (!z->entries) abort();
    z->entries[z->count++] = z->now;
}

void zip_close(Zip *z, Buf *out, uint64_t before) {
    uint64_t from = before + out->len;
    for (uint32_t i = 0; i < z->count; i++) {
        const ZipEntry *e = &z->entries[i];
        put32(out, 0x02014b50);
        put16(out, 45); put16(out, 45); put16(out, 8 | 2048); put16(out, 8);
        put32(out, 0x00210000);
        put32(out, e->crc);
        put32(out, 0xffffffff); put32(out, 0xffffffff);
        put16(out, (uint32_t)strlen(e->name)); put16(out, 28); put16(out, 0); put16(out, 0); put16(out, 0);
        put32(out, 0); put32(out, 0xffffffff);
        buf_say(out, e->name);
        put16(out, 1); put16(out, 24);
        put64(out, e->size); put64(out, e->packed); put64(out, e->at);
    }
    uint64_t end = before + out->len;
    put32(out, 0x06064b50); put64(out, 44); put16(out, 45); put16(out, 45); put32(out, 0); put32(out, 0);
    put64(out, z->count); put64(out, z->count); put64(out, end - from); put64(out, from);
    put32(out, 0x07064b50); put32(out, 0); put64(out, end); put32(out, 1);
    put32(out, 0x06054b50); put16(out, 0); put16(out, 0); put16(out, 0xffff); put16(out, 0xffff); put32(out, 0xffffffff); put32(out, 0xffffffff); put16(out, 0);
}

void zip_free(Zip *z) {
    free(z->entries);
    deflate_free(&z->deflate);
    *z = (Zip){ 0 };
}
