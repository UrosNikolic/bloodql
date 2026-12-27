#pragma once
#include "engine.h"

enum { TDS_BATCH = 1, TDS_RPC = 3, TDS_REPLY = 4, TDS_ATTENTION = 6, TDS_BULK = 7, TDS_LOGIN = 16, TDS_PROOF = 17, TDS_PRELOGIN = 18 };
enum { TDS_HEADER = 8, TDS_INITIAL_PACKET = 4096, TDS_MAX_PACKET = 32767 };
enum { TDS_ENCRYPT_OFF, TDS_ENCRYPT_ON, TDS_ENCRYPT_NONE, TDS_ENCRYPT_REQUIRED };

typedef bool (*TdsTake)(void *arg, void *to, size_t len);
typedef bool (*TdsWrite)(void *arg, const void *data, size_t len);

typedef struct {
    TdsTake take;
    void *arg;
    bool bad;
} TdsRead;

typedef struct {
    const uint8_t *data;
    size_t left;
} TdsMemory;

typedef struct {
    TdsTake take;
    void *arg;
    size_t left;
    uint16_t spid;
    uint8_t type, alternative;
    bool end, bad;
} TdsPackets;

// `to` may be null to discard the requested bytes.
bool tds_memory(void *arg, void *to, size_t len);
bool tds_take(TdsRead *r, void *to, size_t len);
uint64_t tds_read(TdsRead *r, unsigned width);
uint64_t tds_le(const void *data, unsigned width);
void tds_put(Buf *b, uint64_t number, unsigned width);
void tds_add(Buf *b, const void *data, size_t len);
void tds_reserve(Buf *b, size_t len);

bool tds_packet(TdsPackets *p);
bool tds_available(TdsPackets *p);
bool tds_payload(void *arg, void *to, size_t len);
// A message that goes out while the rest of it is still being made. It begins with everything zero.
typedef struct { size_t held; uint8_t sent, packet[TDS_MAX_PACKET]; } TdsStream;
bool tds_more(TdsStream *one, TdsWrite write, void *arg, size_t packet_size, uint8_t type, const void *data, size_t len, bool last);
bool tds_send(TdsWrite write, void *arg, size_t packet_size, uint8_t type, const void *data, size_t len);

bool tds_utf16(Buf *out, const char *text);
bool tds_utf8(Buf *out, const void *data, size_t bytes);
void tds_codepoint(Buf *out, uint32_t code);
char *tds_string(TdsRead *r, size_t units);
// `token` asks whether the server takes an access token instead of a password.
void tds_prelogin(Buf *out, bool encrypted, bool token);
bool tds_takes_token(const void *data, size_t len);
int tds_encryption(const void *data, size_t len);
typedef struct {
    bool strict;
    const char *host, *user, *password, *database;
    uint32_t pid;
    // Proof of a Windows account, or an access token and whether the server said that it takes one. Null for everybody else.
    const Buf *proof;
    const char *token;
    bool agreed;
} TdsLogin;
bool tds_login(Buf *out, const TdsLogin *who);
bool tds_query(Buf *out, const Statement *st, uint64_t transaction, const uint8_t collation[5], bool apart);

typedef enum { TDS_FIXED, TDS_BYTE, TDS_SHORT, TDS_LONG, TDS_LOB, TDS_PLP } TdsLength;
typedef enum { TDS_NO_SHAPE, TDS_PATH, TDS_FLAT, TDS_ROUND } TdsShape;
typedef struct {
    uint8_t type, precision, scale, collation[5];
    uint32_t width;
    TdsLength length;
    // Set for the types that SQL Server itself makes out of others.
    TdsShape shape;
} TdsColumn;

bool tds_type(TdsRead *r, TdsColumn *col);
bool tds_table_name(TdsRead *r);
const char *tds_type_name(const TdsColumn *col);
bool tds_value(TdsRead *r, const TdsColumn *col, Buf *bytes, bool *null, bool keep, bool *large);
bool tds_display(const TdsColumn *col, const Buf *bytes, Buf *text, bool *raw);

// A `hierarchyid`, `geometry` or `geography` the way the server writes it. False when these bytes are none.
bool tds_shape(TdsShape shape, const uint8_t *p, size_t n, Buf *text);

// The alphabet that a collation keeps its narrow text in.
struct CodePage;
const struct CodePage *codepage_of(const uint8_t collation[5]);
void codepage_text(Buf *out, const struct CodePage *page, const uint8_t *p, size_t n);
