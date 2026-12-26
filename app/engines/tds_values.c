#include "tds.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

enum {
    IMAGE = 0x22, TEXT = 0x23, GUID = 0x24, INTN = 0x26, DATE = 0x28, TIME = 0x29, DATETIME2 = 0x2a, DATETIMEOFFSET = 0x2b,
    TINYINT = 0x30, BIT = 0x32, SMALLINT = 0x34, INT = 0x38, SMALLDATETIME = 0x3a, REAL = 0x3b, MONEY = 0x3c,
    DATETIME = 0x3d, FLOAT = 0x3e, VARIANT = 0x62, NTEXT = 0x63, BITN = 0x68, DECIMAL = 0x6a, NUMERIC = 0x6c,
    FLOATN = 0x6d, MONEYN = 0x6e, DATETIMEN = 0x6f, SMALLMONEY = 0x7a, BIGINT = 0x7f, VARBINARY = 0xa5,
    VARCHAR = 0xa7, BINARY = 0xad, CHAR = 0xaf, NVARCHAR = 0xe7, NCHAR = 0xef, UDT = 0xf0, XML = 0xf1
};

static bool skip_name(TdsRead *r, unsigned prefix) {
    size_t units = (size_t)tds_read(r, prefix);
    return tds_take(r, NULL, units * 2);
}

bool tds_table_name(TdsRead *r) {
    unsigned parts = (unsigned)tds_read(r, 1);
    if (parts > 4) return false;
    for (unsigned i = 0; i < parts; i++) if (!skip_name(r, 2)) return false;
    return !r->bad;
}

bool tds_type(TdsRead *r, TdsColumn *c) {
    *c = (TdsColumn){ .type = (uint8_t)tds_read(r, 1), .length = TDS_FIXED };
    switch (c->type) {
        case TINYINT: case BIT: c->width = 1; break;
        case SMALLINT: c->width = 2; break;
        case INT: case SMALLDATETIME: case REAL: case SMALLMONEY: c->width = 4; break;
        case BIGINT: case DATETIME: case MONEY: case FLOAT: c->width = 8; break;
        case GUID: case INTN: case BITN: case FLOATN: case MONEYN: case DATETIMEN:
        case DECIMAL: case NUMERIC:
            c->length = TDS_BYTE;
            c->width = (uint32_t)tds_read(r, 1);
            if (c->type == DECIMAL || c->type == NUMERIC) {
                c->precision = (uint8_t)tds_read(r, 1);
                c->scale = (uint8_t)tds_read(r, 1);
                if (c->precision > 38 || c->scale > c->precision) return false;
            }
            break;
        case DATE: c->length = TDS_BYTE; c->width = 3; break;
        case TIME: case DATETIME2: case DATETIMEOFFSET:
            c->length = TDS_BYTE;
            c->scale = (uint8_t)tds_read(r, 1);
            if (c->scale > 7) return false;
            c->width = c->scale <= 2 ? 3 : c->scale <= 4 ? 4 : 5;
            if (c->type != TIME) c->width += c->type == DATETIME2 ? 3 : 5;
            break;
        case VARBINARY: case BINARY: case VARCHAR: case CHAR: case NVARCHAR: case NCHAR:
            c->width = (uint32_t)tds_read(r, 2);
            c->length = c->width == 0xffff ? TDS_PLP : TDS_SHORT;
            if (c->type != VARBINARY && c->type != BINARY) tds_take(r, c->collation, 5);
            break;
        case TEXT: case NTEXT: case IMAGE: case VARIANT:
            c->width = (uint32_t)tds_read(r, 4);
            c->length = c->type == VARIANT ? TDS_LONG : TDS_LOB;
            if (c->type == TEXT || c->type == NTEXT) tds_take(r, c->collation, 5);
            break;
        case XML:
            c->length = TDS_PLP;
            if (tds_read(r, 1) && !(skip_name(r, 1) && skip_name(r, 1) && skip_name(r, 2))) return false;
            break;
        case UDT:
            c->length = TDS_PLP;
            c->width = (uint32_t)tds_read(r, 2);
            if (!(skip_name(r, 1) && skip_name(r, 1) && skip_name(r, 1) && skip_name(r, 2))) return false;
            break;
        default: return false;
    }
    return !r->bad;
}

const char *tds_type_name(const TdsColumn *c) {
    switch (c->type) {
        case TINYINT: return "tinyint";
        case SMALLINT: return "smallint";
        case INT: return "int";
        case BIGINT: return "bigint";
        case INTN: return c->width == 1 ? "tinyint" : c->width == 2 ? "smallint" : c->width == 4 ? "int" : "bigint";
        case BIT: case BITN: return "bit";
        case DECIMAL: return "decimal";
        case NUMERIC: return "numeric";
        case SMALLMONEY: return "smallmoney";
        case MONEY: return "money";
        case MONEYN: return c->width == 4 ? "smallmoney" : "money";
        case REAL: return "real";
        case FLOAT: return "float";
        case FLOATN: return c->width == 4 ? "real" : "float";
        case CHAR: return "char";
        case VARCHAR: return c->length == TDS_PLP ? "varchar(max)" : "varchar";
        case NCHAR: return "nchar";
        case NVARCHAR: return c->length == TDS_PLP ? "nvarchar(max)" : "nvarchar";
        case TEXT: return "text";
        case NTEXT: return "ntext";
        case XML: return "xml";
        case BINARY: return "binary";
        case VARBINARY: return c->length == TDS_PLP ? "varbinary(max)" : "varbinary";
        case IMAGE: return "varbinary";
        case UDT: return "varbinary";
        case VARIANT: return "sql_variant";
        case GUID: return "uniqueidentifier";
        case DATE: return "date";
        case TIME: return "time";
        case SMALLDATETIME: return "smalldatetime";
        case DATETIME: return "datetime";
        case DATETIMEN: return c->width == 4 ? "smalldatetime" : "datetime";
        case DATETIME2: return "datetime2";
        case DATETIMEOFFSET: return "datetimeoffset";
        default: return "";
    }
}

// The display API needs a complete value. Drain larger cells without allocating their advertised size.
enum { VALUE_LIMIT = 64 << 20 };

static bool chunk(TdsRead *r, Buf *b, uint32_t n, bool keep, bool *large) {
    if (keep && n > VALUE_LIMIT - b->len) *large = true;
    if (!keep || *large || !n) return tds_take(r, NULL, n);
    tds_reserve(b, b->len + n);
    if (!tds_take(r, b->data + b->len, n)) return false;
    b->len += n;
    return true;
}

bool tds_value(TdsRead *r, const TdsColumn *c, Buf *bytes, bool *null, bool keep, bool *large) {
    *null = *large = false;
    bytes->len = 0;
    uint32_t len = c->width;
    switch (c->length) {
        case TDS_FIXED: break;
        case TDS_BYTE: len = (uint32_t)tds_read(r, 1); *null = len == 0; break;
        case TDS_SHORT: len = (uint32_t)tds_read(r, 2); *null = len == 0xffff; break;
        case TDS_LONG: len = (uint32_t)tds_read(r, 4); *null = len == 0; break;
        case TDS_LOB: {
            size_t pointer = (size_t)tds_read(r, 1);
            if (!pointer) { *null = true; return !r->bad; }
            tds_take(r, NULL, pointer + 8); // Text pointer and timestamp
            len = (uint32_t)tds_read(r, 4);
            break;
        }
        case TDS_PLP: {
            uint64_t total = tds_read(r, 8), seen = 0;
            if (total == UINT64_MAX) { *null = true; return !r->bad; }
            while (!r->bad && (len = (uint32_t)tds_read(r, 4)) != 0) {
                if (len > UINT64_MAX - seen || !chunk(r, bytes, len, keep, large)) return false;
                seen += len;
            }
            return !r->bad && (total == UINT64_MAX - 1 || total == seen);
        }
    }
    return !r->bad && (*null || (len <= c->width && chunk(r, bytes, len, keep, large)));
}

static int64_t signed_number(uint64_t n, unsigned width) {
    uint64_t sign = UINT64_C(1) << (width * 8 - 1);
    return n & sign ? -1 - (int64_t)(n ^ (sign | (sign - 1))) : (int64_t)n;
}

static void decimal(Buf *text, const uint8_t *p, unsigned n, unsigned scale, bool negative) {
    // Multiply a decimal digit array by 256 and add each successive little-endian byte.
    uint8_t digits[40] = { 0 };
    unsigned many = 1;
    while (n) {
        unsigned carry = p[--n];
        for (unsigned i = 0; i < many; i++) {
            carry += digits[i] * 256u;
            digits[i] = (uint8_t)(carry % 10);
            carry /= 10;
        }
        for (; carry; carry /= 10) digits[many++] = (uint8_t)(carry % 10);
    }
    if (negative && (many > 1 || digits[0])) tds_put(text, '-', 1);
    if (many <= scale) many = scale + 1;
    while (many) {
        tds_put(text, '0' + digits[--many], 1);
        if (many && many == scale) tds_put(text, '.', 1);
    }
}

static void western(Buf *out, const uint8_t *p, size_t n) {
    static const uint16_t cp1252[] = {
        0x20ac, 0x81, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021, 0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0x8d, 0x017d, 0x8f,
        0x90, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0x9d, 0x017e, 0x0178
    };
    for (size_t i = 0; i < n; i++) tds_codepoint(out, p[i] >= 0x80 && p[i] <= 0x9f ? cp1252[p[i] - 0x80] : p[i]);
}

static bool date_text(char *out, size_t room, int64_t days) {
    if (days < 0 || days > 3652058) return false;
    time_t seconds = (time_t)((days - 719162) * 86400); // Days from 0001-01-01 to the Unix epoch
    struct tm date;
    if (!gmtime_r(&seconds, &date)) return false;
    snprintf(out, room, "%04d-%02d-%02d", date.tm_year + 1900, date.tm_mon + 1, date.tm_mday);
    return true;
}

static bool temporal(const TdsColumn *c, const uint8_t *p, size_t n, Buf *text) {
    int64_t days = 0, offset = 0;
    uint64_t ticks = 0, units = 1;
    unsigned scale = c->scale;
    bool has_date = c->type != TIME, has_time = c->type != DATE;
    char out[64];
    if (c->type == DATE) {
        if (n != 3) return false;
        days = (int64_t)tds_le(p, 3);
    } else if (c->type == DATETIME || c->type == SMALLDATETIME || c->type == DATETIMEN) {
        if (n != 4 && n != 8) return false;
        if (n == 4) {
            days = 693595 + (int64_t)tds_le(p, 2);
            ticks = tds_le(p + 2, 2) * 60;
        } else {
            days = 693595 + signed_number(tds_le(p, 4), 4);
            ticks = (tds_le(p + 4, 4) * 1000 + 150) / 300;
            scale = 3;
        }
    } else {
        size_t width = scale <= 2 ? 3 : scale <= 4 ? 4 : 5;
        if (n != width + (has_date ? 3 : 0) + (c->type == DATETIMEOFFSET ? 2 : 0)) return false;
        ticks = tds_le(p, (unsigned)width);
        if (has_date) days = (int64_t)tds_le(p + width, 3);
        if (c->type == DATETIMEOFFSET) offset = signed_number(tds_le(p + width + 3, 2), 2);
    }
    for (unsigned i = 0; i < scale; i++) units *= 10;
    if (ticks >= units * 86400 || offset < -840 || offset > 840) return false;
    int64_t seconds = (int64_t)(ticks / units) + offset * 60; // The wire uses UTC for datetimeoffset.
    if (seconds < 0) { days--; seconds += 86400; }
    if (seconds >= 86400) { days++; seconds -= 86400; }
    if (has_date) {
        if (!date_text(out, sizeof out, days)) return false;
        tds_add(text, out, 10);
    }
    if (has_time) {
        if (has_date) tds_put(text, ' ', 1);
        int len = snprintf(out, sizeof out, "%02d:%02d:%02d", (int)(seconds / 3600), (int)(seconds / 60 % 60), (int)(seconds % 60));
        tds_add(text, out, (size_t)len);
        if (scale) {
            len = snprintf(out, sizeof out, ".%0*u", (int)scale, (unsigned)(ticks % units));
            tds_add(text, out, (size_t)len);
        }
        if (c->type == DATETIMEOFFSET) {
            unsigned minutes = (unsigned)(offset < 0 ? -offset : offset);
            len = snprintf(out, sizeof out, "%c%02u:%02u", offset < 0 ? '-' : '+', minutes / 60, minutes % 60);
            tds_add(text, out, (size_t)len);
        }
    }
    return true;
}

static bool display(const TdsColumn *c, const uint8_t *p, size_t n, Buf *text, bool *raw) {
    char out[64];
    int len;
    switch (c->type) {
        case BIT: case BITN: case TINYINT: case SMALLINT: case INT: case BIGINT: case INTN:
            if (n != 1 && n != 2 && n != 4 && n != 8) return false;
            len = snprintf(out, sizeof out, "%" PRId64, n == 1 ? *p : signed_number(tds_le(p, (unsigned)n), (unsigned)n));
            break;
        case REAL: case FLOAT: case FLOATN:
            if (n == 4) {
                uint32_t bits = (uint32_t)tds_le(p, 4);
                float f;
                memcpy(&f, &bits, sizeof f);
                len = snprintf(out, sizeof out, "%.9g", (double)f);
            } else if (n == 8) {
                uint64_t bits = tds_le(p, 8);
                double f;
                memcpy(&f, &bits, sizeof f);
                len = snprintf(out, sizeof out, "%.17g", f);
            } else return false;
            break;
        case MONEY: case SMALLMONEY: case MONEYN: {
            if (n != 4 && n != 8) return false;
            uint64_t bits = tds_le(p, 4);
            if (n == 8) bits = (bits << 32) | tds_le(p + 4, 4); // High word travels first.
            int64_t amount = signed_number(bits, (unsigned)n);
            uint64_t magnitude = amount < 0 ? (uint64_t)(-(amount + 1)) + 1 : (uint64_t)amount;
            len = snprintf(out, sizeof out, "%s%" PRIu64 ".%04" PRIu64, amount < 0 ? "-" : "", magnitude / 10000, magnitude % 10000);
            break;
        }
        case DECIMAL: case NUMERIC:
            if (n < 2 || n > 17 || p[0] > 1) return false;
            decimal(text, p + 1, (unsigned)n - 1, c->scale, p[0] == 0);
            return true;
        case CHAR: case VARCHAR: case TEXT:
            if (c->collation[3] & 0x04) tds_add(text, p, n); // A UTF-8 collation on a narrow string
            else western(text, p, n);
            return true;
        case NCHAR: case NVARCHAR: case NTEXT: case XML: return tds_utf8(text, p, n);
        case BINARY: case VARBINARY: case IMAGE: case UDT:
            tds_add(text, "0x", 2);
            tds_reserve(text, 2 + n * 2);
            if (n) hex_of(text->data + 2, p, n);
            text->len = 2 + n * 2;
            *raw = true;
            return true;
        case GUID:
            if (n != 16) return false;
            len = snprintf(out, sizeof out, "%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                (unsigned)tds_le(p, 4), (unsigned)tds_le(p + 4, 2), (unsigned)tds_le(p + 6, 2),
                p[8], p[9], p[10], p[11], p[12], p[13], p[14], p[15]);
            break;
        case DATE: case TIME: case DATETIME: case SMALLDATETIME: case DATETIMEN: case DATETIME2: case DATETIMEOFFSET:
            return temporal(c, p, n, text);
        default: return false;
    }
    tds_add(text, out, (size_t)len);
    return true;
}

static bool variant(const uint8_t *p, size_t n, Buf *text, bool *raw) {
    if (n < 2 || p[1] > n - 2 || p[0] == VARIANT) return false;
    TdsColumn col = { .type = p[0] };
    switch (col.type) {
        case DECIMAL: case NUMERIC:
            if (p[1] != 2 || p[3] > p[2] || p[2] > 38) return false;
            col.scale = p[3];
            break;
        case TIME: case DATETIME2: case DATETIMEOFFSET:
            if (p[1] != 1 || p[2] > 7) return false;
            col.scale = p[2];
            break;
        case CHAR: case VARCHAR: case NCHAR: case NVARCHAR:
            if (p[1] != 7) return false;
            memcpy(col.collation, p + 2, 5);
            break;
        default: break;
    }
    size_t header = 2u + p[1];
    return display(&col, p + header, n - header, text, raw);
}

bool tds_display(const TdsColumn *c, const Buf *bytes, Buf *text, bool *raw) {
    const uint8_t *p = (const uint8_t *)bytes->data;
    text->len = 0;
    *raw = false;
    return c->type == VARIANT ? variant(p, bytes->len, text, raw) : display(c, p, bytes->len, text, raw);
}
