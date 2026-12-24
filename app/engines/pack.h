// Making bytes smaller and back again, for Excel and Parquet files.
#pragma once
#include "engine.h"

void buf_add(Buf *b, const void *data, size_t n);
void buf_say(Buf *b, const char *text);
void buf_room(Buf *b, size_t more);

uint32_t crc32_more(uint32_t crc, const void *data, size_t n);

// One block of raw deflate. `last` ends the stream. A block looks back at nothing before `data`.
typedef struct { uint64_t bits; int count; uint32_t *heads, *chain; } Deflate;
void deflate_block(Deflate *d, Buf *out, const uint8_t *data, size_t n, bool last);
void deflate_free(Deflate *d);

// Raw deflate back to bytes, which arrive in `take` piece by piece. `more` gives the next input and returns zero at its end.
typedef struct Inflate Inflate;
bool inflate_all(size_t (*more)(void *arg, const uint8_t **data), bool (*take)(void *arg, const uint8_t *data, size_t n), void *arg);
// The same for a whole gzip file, with what stands around the bytes, and also when it is several files in a row.
bool gunzip_all(size_t (*more)(void *arg, const uint8_t **data), bool (*take)(void *arg, const uint8_t *data, size_t n), void *arg);
// The same from memory to memory, for at most `most` bytes. `wrap` is 0 for raw, 1 for gzip or zlib.
bool inflate_memory(const uint8_t *data, size_t n, int wrap, Buf *out, size_t most);

void snappy_pack(Buf *out, const uint8_t *data, size_t n);
bool snappy_unpack(const uint8_t *data, size_t n, Buf *out, size_t most);

// These answer `false` for anything damaged, and never give more than `most` bytes.
bool zstd_unpack(const uint8_t *data, size_t n, Buf *out, size_t most);
bool lz4_unpack(const uint8_t *data, size_t n, Buf *out, size_t most);
