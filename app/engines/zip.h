// ZIP files that are written while their contents come, for Excel and for what goes into Convex.
#pragma once
#include "pack.h"

typedef struct { char name[200]; uint32_t crc; uint64_t size, packed, at; } ZipEntry;

typedef struct {
    ZipEntry *entries;
    uint32_t count;
    ZipEntry now;
    Deflate deflate;
} Zip;

// All of it goes to the end of `out`. `before` is how much of the file has left `out` already.
void zip_begin(Zip *z, Buf *out, uint64_t before, const char *name);
// One piece of the entry. The last one ends it.
void zip_some(Zip *z, Buf *out, const void *data, size_t n, bool last);
// The list of what is inside, at the very end.
void zip_close(Zip *z, Buf *out, uint64_t before);
void zip_free(Zip *z);
