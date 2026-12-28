// ClickHouse over HTTP. Every value comes back as text, in the format that has names and types on top.
#include "load.h"
#include "wire.h"

#include <ctype.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

typedef struct {
    Wire wire;
    // Settings, temporary tables and the chosen database live in a session on the server.
    char session[33], query[33];
    bool open, dead;
    // The server already allows this user only reading, and then refuses any settings from us.
    bool locked;
    // The answer being read.
    bool chunked, ended, broken;
    uint64_t left;
    unsigned status;
    // The question itself when the body is only rows, as a part of the address.
    const char *insert;
    char format[64], code[16], summary[1024];
} Conn;

static void add(Buf *b, const char *data, size_t n) {
    if (b->len + n + 1 > b->cap) {
        b->cap = (b->len + n) * 2 + 256;
        b->data = realloc(b->data, b->cap);
        if (!b->data) abort();
    }
    if (n) memcpy(b->data + b->len, data, n);
    b->len += n;
    b->data[b->len] = 0;
}

static void say(Buf *b, const char *text) { add(b, text, strlen(text)); }

static void say_encoded(Buf *b, const char *text) {
    for (; *text; text++) {
        char three[4];
        unsigned char c = (unsigned char)*text;
        if (isalnum(c) || c == '-' || c == '_' || c == '.') add(b, text, 1);
        else {
            snprintf(three, sizeof three, "%%%02X", c);
            add(b, three, 3);
        }
    }
}

static void random_name(char out[33]) {
    unsigned char raw[16];
    RAND_bytes(raw, sizeof raw);
    for (int i = 0; i < 16; i++) snprintf(out + 2 * i, 3, "%02x", raw[i]);
}

static bool line(Conn *c, char *out, size_t room) {
    size_t n = 0;
    for (char one; wire_exactly(&c->wire, &one, 1);) {
        if (one == '\n') {
            if (n && out[n - 1] == '\r') n--;
            out[n] = 0;
            return true;
        }
        if (n + 1 < room) out[n++] = one;
    }
    out[n] = 0;
    return false;
}

// Reads some of the answer. Returns 0 at its end, and sets `broken` when it stopped too early.
static size_t body(Conn *c, char *out, size_t room) {
    if (c->ended) return 0;
    if (c->chunked && c->left == 0) {
        char size[32];
        if (!line(c, size, sizeof size) || !isxdigit((unsigned char)*size)) goto broken;
        c->left = strtoull(size, NULL, 16);
        if (c->left == 0) {
            line(c, size, sizeof size);
            c->ended = true;
            return 0;
        }
    }
    if (c->left == 0) {
        c->ended = true;
        return 0;
    }
    size_t n = wire_some(&c->wire, out, c->left < room ? (size_t)c->left : room);
    if (!n) goto broken;
    c->left -= n;
    if (c->chunked && c->left == 0) {
        char end[4];
        if (!line(c, end, sizeof end)) goto broken;
    }
    return n;
broken:
    c->ended = c->broken = c->dead = true;
    return 0;
}

static bool dial_up(Conn *c, Session *s, const Tunnel *beside, bool second, Result *r) {
    bool ok = second ? wire_open_beside(&c->wire, s, wire_wants_tls(s->target) ? "8443" : "8123", beside, r)
                     : wire_open(&c->wire, s, wire_wants_tls(s->target) ? "8443" : "8123", r);
    if (ok && wire_wants_tls(s->target)) ok = wire_encrypt(&c->wire, s, r);
    if (!ok) {
        wire_close(&c->wire);
        return false;
    }
    c->open = true;
    c->dead = false;
    return true;
}

static void hang_up(Conn *c) {
    if (c->open) wire_close(&c->wire);
    c->open = false;
}

// The same, for the session's own connection, which another thread may be reading to stop it.
static void drop(Session *s) {
    pthread_mutex_lock(&s->lock);
    hang_up(s->conn);
    pthread_mutex_unlock(&s->lock);
}

// Sends one statement and reads the answer up to where its body begins.
static bool post(Conn *c, Session *s, const Statement *st, const char *extra, bool in_session) {
    Buf url = { 0 }, head = { 0 };
    say(&url, "/?default_format=TabSeparatedWithNamesAndTypes&query_id=");
    say(&url, c->query);
    if (in_session) {
        say(&url, "&session_id=");
        say(&url, c->session);
        say(&url, "&session_timeout=3600");
    }
    say(&url, extra);
    // How far it has come arrives in the head of the answer, for as long as the first row takes.
    if (s->listens) say(&url, "&send_progress_in_http_headers=1&http_headers_progress_interval_ms=250");
    if (c->insert) say(&url, c->insert);
    for (uint32_t i = 0; i < st->params; i++) {
        char name[32];
        snprintf(name, sizeof name, "&param_p%u=", i + 1);
        say(&url, name);
        // Values are read the way the server writes them, so these four need a backslash.
        Buf safe = { 0 };
        add(&safe, "", 0);
        if (!st->values[i]) say(&safe, "\\N");
        else for (const char *p = st->values[i]; *p; p++) {
            if (*p == '\\') say(&safe, "\\\\");
            else if (*p == '\t') say(&safe, "\\t");
            else if (*p == '\n') say(&safe, "\\n");
            else if (*p == '\r') say(&safe, "\\r");
            else add(&safe, p, 1);
        }
        say_encoded(&url, safe.data);
        free(safe.data);
    }
    char *host = wire_setting(s->target, "host", "localhost"), *user = wire_setting(s->target, "user", "default");
    char *database = wire_setting(s->target, "dbname", ""), *certificate = wire_setting(s->target, "sslcert", "");
    say(&head, "POST ");
    add(&head, url.data, url.len);
    say(&head, " HTTP/1.1\r\nHost: ");
    say(&head, host);
    say(&head, "\r\nUser-Agent: BloodQL\r\nX-ClickHouse-User: ");
    // A name with a line break in it could add headers of its own.
    for (const char *p = user; *p; p++) if ((unsigned char)*p >= 32) add(&head, p, 1);
    if (*database) {
        say(&head, "\r\nX-ClickHouse-Database: ");
        for (const char *p = database; *p; p++) if ((unsigned char)*p >= 32) add(&head, p, 1);
    }
    if (*certificate && !(s->password && *s->password)) say(&head, "\r\nX-ClickHouse-SSL-Certificate-Auth: on");
    else if (s->password && *s->password) {
        say(&head, "\r\nX-ClickHouse-Key: ");
        for (const char *p = s->password; *p; p++) if ((unsigned char)*p >= 32) add(&head, p, 1);
    }
    char size[64];
    snprintf(size, sizeof size, "\r\nContent-Length: %zu\r\n\r\n", strlen(st->sql));
    say(&head, size);
    bool ok = wire_send(&c->wire, head.data, head.len) && wire_send(&c->wire, st->sql, strlen(st->sql));
    OPENSSL_cleanse(head.data, head.len);
    free(url.data);
    free(head.data);
    free(host);
    free(user);
    free(database);
    free(certificate);
    c->chunked = c->ended = c->broken = false;
    c->left = 0;
    c->status = 0;
    c->format[0] = c->code[0] = c->summary[0] = 0;
    char text[2048];
    if (!ok || !line(c, text, sizeof text) || strncmp(text, "HTTP/1.", 7) != 0) {
        c->dead = true;
        return false;
    }
    c->status = (unsigned)strtoul(text + 9, NULL, 10);
    while (line(c, text, sizeof text) && *text) {
        char *value = strchr(text, ':');
        if (!value) continue;
        *value++ = 0;
        while (*value == ' ') value++;
        if (strcasecmp(text, "Transfer-Encoding") == 0) c->chunked = strcasecmp(value, "chunked") == 0;
        else if (strcasecmp(text, "Content-Length") == 0) c->left = strtoull(value, NULL, 10);
        else if (strcasecmp(text, "Connection") == 0 && strcasecmp(value, "close") == 0) c->dead = true;
        else if (strcasecmp(text, "X-ClickHouse-Format") == 0) snprintf(c->format, sizeof c->format, "%s", value);
        else if (strcasecmp(text, "X-ClickHouse-Exception-Code") == 0) snprintf(c->code, sizeof c->code, "%s", value);
        else if (strcasecmp(text, "X-ClickHouse-Progress") == 0) {
            const char *read = strstr(value, "\"read_rows\":\""), *all = strstr(value, "\"total_rows_to_read\":\"");
            if (read) s->seen_rows = strtoull(read + 13, NULL, 10);
            if (all) s->seen_all = strtoull(all + 22, NULL, 10);
            session_wake();
        }
        else if (strcasecmp(text, "X-ClickHouse-Summary") == 0) snprintf(c->summary, sizeof c->summary, "%s", value);
    }
    return true;
}

// `Code: 60. DB::Exception: Unknown table 'x'. (UNKNOWN_TABLE) (version 24.8)` as a person would say it.
static void complain(Result *r, const char *sql, char *text) {
    char code[16] = "";
    char *at = strstr(text, "Code: ");
    if (at) {
        snprintf(code, sizeof code, "%lu", strtoul(at + 6, NULL, 10));
        char *start = strstr(at, "DB::Exception: ");
        if (start) text = start + 15;
        // The inner reason repeats the same words when one server asked another.
        while (strncmp(text, "Received from", 13) == 0 && (start = strstr(text, "DB::Exception: "))) text = start + 15;
    }
    char *version = strstr(text, " (version ");
    if (version) *version = 0;
    // What the server was in the middle of helps nobody here.
    static const char *const asides[] = { ": while executing", ": While processing", ": While executing", ": In scope ", ". In scope " };
    for (size_t i = 0; i < sizeof asides / sizeof *asides; i++) {
        char *aside = strstr(text, asides[i]);
        // A full stop still belongs to the sentence.
        if (aside) aside[*aside == '.'] = 0;
    }
    // Advice for the administrator follows after an empty line.
    char *advice = strstr(text, "\n\n");
    if (advice) *advice = 0;
    size_t n = strlen(text);
    while (n && isspace((unsigned char)text[n - 1])) text[--n] = 0;
    if (n && text[n - 1] == ')') {
        char *name = strrchr(text, '(');
        if (name && name > text && name[-1] == ' ' && strspn(name + 1, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") == strlen(name) - 2) name[-1] = 0;
    }
    bool stopped = strcmp(code, "394") == 0;
    bool outside = strcmp(code, "516") == 0 || strcmp(code, "192") == 0 || strcmp(code, "193") == 0 || strcmp(code, "194") == 0;
    result_fail(r, stopped ? BQL_CANCELLED : outside ? BQL_LOST : BQL_ERROR, text);
    free(r->code);
    r->code = copy_text(outside ? "28P01" : code);
    char *place = strstr(text, "failed at position ");
    if (place) r->position = (uint32_t)strtoul(place + 19, NULL, 10);
    else {
        // Unknown names are quoted in the message, one way or the other.
        const char *names[] = { "Unknown expression identifier ", "Unknown expression identifier ", "Unknown table expression identifier ", "Missing columns: ", "Unknown function " };
        for (size_t i = 0; i < sizeof names / sizeof *names && !r->position; i++) {
            const char *p = strstr(text, names[i]);
            if (!p) continue;
            p += strlen(names[i]);
            char quote = *p == '`' || *p == '\'' ? *p++ : 0;
            size_t len = quote ? (size_t)(strchr(p, quote) ? strchr(p, quote) - p : 0) : strcspn(p, " .,(");
            for (const char *q = sql; len && *q && !r->position; q++) {
                bool begins = q == sql || !(isalnum((unsigned char)q[-1]) || q[-1] == '_');
                if (!begins || strncmp(q, p, len) != 0 || isalnum((unsigned char)q[len]) || q[len] == '_') continue;
                r->position = 1;
                for (const char *b = sql; b < q; b++) r->position += ((unsigned char)*b & 0xc0) != 0x80;
            }
        }
        return;
    }
    // The server counts bytes, and the editor counts letters.
    uint32_t letters = 1;
    for (uint32_t i = 0; i + 1 < r->position && sql[i]; i++) letters += ((unsigned char)sql[i] & 0xc0) != 0x80;
    r->position = letters;
}

static void whole_body(Conn *c, Buf *out) {
    char part[8192];
    add(out, "", 0);
    for (size_t n; (n = body(c, part, sizeof part));) if (out->len < 1 << 20) add(out, part, n);
}

// Undoes the backslashes of one value in place, and returns its new length.
static size_t plain(char *p, size_t n) {
    char *to = p, *end = p + n;
    for (char *from = p; from < end; from++) {
        if (*from != '\\' || from + 1 == end) { *to++ = *from; continue; }
        switch (*++from) {
        case 'n': *to++ = '\n'; break;
        case 't': *to++ = '\t'; break;
        case 'r': *to++ = '\r'; break;
        case 'b': *to++ = '\b'; break;
        case 'f': *to++ = '\f'; break;
        case '0': *to++ = '\0'; break;
        default: *to++ = *from;
        }
    }
    return (size_t)(to - p);
}

// `LowCardinality(Nullable(DateTime('UTC')))` leaves no room for the column's name, so the grid gets `DateTime`.
static char *short_type(const char *type) {
    size_t n = strlen(type);
    static const char *const wraps[] = { "LowCardinality(", "Nullable(" };
    for (size_t i = 0; i < 2; i++) {
        size_t w = strlen(wraps[i]);
        if (n > w && strncmp(type, wraps[i], w) == 0) { type += w; n -= w + 1; }
    }
    static const char *const heads[] = { "Enum8(", "Enum16(", "DateTime(", "DateTime64(", "AggregateFunction(", "SimpleAggregateFunction(" };
    for (size_t i = 0; i < sizeof heads / sizeof *heads; i++) if (strncmp(type, heads[i], strlen(heads[i])) == 0) n = strlen(heads[i]) - 1;
    if (n > 28) n = strcspn(type, "(");
    char *out = malloc(n + 1);
    if (!out) abort();
    memcpy(out, type, n);
    out[n] = 0;
    return out;
}

static bool nested(const char *type) {
    static const char *const kinds[] = { "Array(", "Map(", "Tuple(", "Nested(", "Variant(", "Dynamic", "JSON", "Object(", "Tuple", "Map", "Array", "Variant" };
    for (size_t i = 0; i < sizeof kinds / sizeof *kinds; i++) if (strncmp(type, kinds[i], strlen(kinds[i])) == 0) return true;
    return false;
}

static void cells(Result *r, char *text, size_t len) {
    char *end = text + len;
    for (uint32_t i = 0; i < r->columns; i++) {
        char *stop = memchr(text, '\t', (size_t)(end - text));
        if (!stop) stop = end;
        size_t n = (size_t)(stop - text);
        bool null = n == 2 && text[0] == '\\' && text[1] == 'N';
        // Text inside a list keeps its quotes and backslashes, or its ends could not be told apart.
        result_value(r, text, null ? 0 : nested(r->types[i]) ? n : plain(text, n), null);
        text = stop < end ? stop + 1 : end;
    }
}

static uint32_t count_columns(const char *text) {
    uint32_t n = 1;
    for (; *text; text++) n += *text == '\t';
    return n;
}

// An error after rows were already sent comes as text at the end of them.
static char *late_error(char *text) {
    char *at = strstr(text, "__exception__");
    if (at) return strstr(at, "Code: ");
    return strncmp(text, "Code: ", 6) == 0 && strstr(text, "DB::Exception: ") ? text : NULL;
}

static bool answer(Session *s, Conn *c, Request *q, const Statement *st, Result *r) {
    if (strcmp(c->format, "TabSeparatedWithNamesAndTypes") != 0) {
        // The statement asked for a format of its own, which is shown as it is.
        Buf all = { 0 };
        whole_body(c, &all);
        char *late = late_error(all.data);
        if (late) complain(r, st->sql, late);
        else if (all.len && *c->format) {
            result_columns(r, 1);
            r->names[0] = copy_text(c->format);
            r->types[0] = copy_text("String");
            result_value(r, all.data, all.len, false);
        }
        free(all.data);
        return !late;
    }
    Buf text = { 0 };
    char part[65536];
    int stage = 0;
    bool ok = true, cut = false;
    add(&text, "", 0);
    while (ok && !cut) {
        size_t n = body(c, part, sizeof part);
        if (!n) break;
        add(&text, part, n);
        size_t from = 0;
        for (char *stop; ok && !cut && (stop = memchr(text.data + from, '\n', text.len - from));) {
            char *row = text.data + from;
            size_t len = (size_t)(stop - row);
            *stop = 0;
            from += len + 1;
            if (strstr(row, "__exception__") || strncmp(row, "Code: ", 6) == 0) {
                // Everything from here on belongs to the error.
                *stop = '\n';
                for (size_t more; (more = body(c, part, sizeof part));) add(&text, part, more);
                char *late = late_error(text.data + from - len - 1);
                if (late) {
                    char *end = strstr(late, "\n__exception__");
                    if (end) *end = 0;
                    complain(r, st->sql, late);
                    ok = false;
                    break;
                }
                row = text.data + from - len - 1;
                row[len] = 0;
            }
            if (stage == 0) {
                result_columns(r, count_columns(row));
                char *at = row;
                for (uint32_t i = 0; i < r->columns; i++) {
                    char *tab = memchr(at, '\t', (size_t)(row + len - at));
                    size_t size = tab ? (size_t)(tab - at) : (size_t)(row + len - at);
                    size = plain(at, size);
                    char *name = malloc(size + 1);
                    if (!name) abort();
                    memcpy(name, at, size);
                    name[size] = 0;
                    r->names[i] = name;
                    at = tab ? tab + 1 : row + len;
                }
                stage = 1;
            } else if (stage == 1) {
                char *at = row;
                for (uint32_t i = 0; i < r->columns; i++) {
                    char *tab = memchr(at, '\t', (size_t)(row + len - at));
                    size_t size = plain(at, tab ? (size_t)(tab - at) : (size_t)(row + len - at));
                    at[size] = 0;
                    r->types[i] = short_type(at);
                    at = tab ? tab + 1 : row + len;
                }
                stage = 2;
            } else if ((q->max_rows && r->rows >= q->max_rows) || r->truncated) {
                r->truncated = cut = true;
            } else cells(r, row, len);
        }
        if (from) {
            memmove(text.data, text.data + from, text.len - from + 1);
            text.len -= from;
        }
    }
    if (ok && !cut && text.len) {
        char *late = late_error(text.data);
        if (late) { complain(r, st->sql, late); ok = false; }
    }
    free(text.data);
    for (uint32_t i = 0; i < r->columns; i++) if (!r->types[i]) r->types[i] = copy_text("");
    if (cut) {
        if (q->flags & BQL_READ_ONLY) drop(s);
        else while (body(c, part, sizeof part)) {}
    } else if (ok && c->broken) {
        result_fail(r, BQL_LOST, "The connection to the server was lost.");
        ok = false;
    }
    r->affected = r->rows;
    return ok;
}

// The server's own reading mode still lets a user stop other people's queries, so only statements that
// begin like a question are sent at all. Whatever cannot be read for certain here is refused.
static bool asks(const char *p) {
    for (;;) {
        if (isspace((unsigned char)*p) || *p == '(') p++;
        else if (p[0] == '-' && p[1] == '-') while (*p && *p != '\n') p++;
        else if (p[0] == '/' && p[1] == '*') {
            const char *stop = strstr(p + 2, "*/"), *inner = strstr(p + 2, "/*");
            if (!stop || (inner && inner < stop)) return false;
            p = stop + 2;
        } else break;
    }
    static const char *const words[] = { "select", "with", "from", "show", "describe", "desc", "explain", "exists", "use", "set", "check" };
    size_t n = 0;
    while (isalnum((unsigned char)p[n]) || p[n] == '_') n++;
    for (size_t i = 0; i < sizeof words / sizeof *words; i++) if (strlen(words[i]) == n && strncasecmp(p, words[i], n) == 0) return true;
    return false;
}

static bool one(Session *s, Request *q, const Statement *st, Result *r) {
    Conn *c = s->conn;
    bool read = (q->flags & BQL_READ_ONLY) != 0;
    const char *no = !read ? NULL : asks(st->sql) ? reaches_out(st->sql, 'c', true, false, s->agent) : "Only reading is allowed here, and this statement does more than read.";
    if (no) {
        result_fail(r, BQL_ERROR, no);
        free(r->code);
        r->code = copy_text("reading");
        return false;
    }
    for (int go = 0, waits = 0;; go++) {
        bool used = c->open;
        if (c->open && (c->dead || wire_gone(&c->wire))) {
            drop(s);
            used = false;
        }
        if (!c->open && !dial_up(c, s, NULL, false, r)) return false;
        wire_be_patient(&c->wire);
        pthread_mutex_lock(&s->lock);
        random_name(c->query);
        pthread_mutex_unlock(&s->lock);
        char extra[300] = "";
        if (c->locked) {}
        else if (!read) snprintf(extra, sizeof extra, "&wait_end_of_query=1&mutations_sync=1&lightweight_deletes_sync=1");
        else {
            // One row more than is kept shows whether there is more. The server stops on its own soon after.
            int n = snprintf(extra, sizeof extra, "&readonly=2&cancel_http_readonly_queries_on_client_close=1");
            if (q->max_rows) snprintf(extra + n, sizeof extra - (size_t)n, "&max_result_rows=%llu&result_overflow_mode=break", (unsigned long long)q->max_rows + 1);
        }
        if (post(c, s, st, extra, true)) {
            // The answer before this one was cut short, and the server is still letting go of it.
            if (strcmp(c->code, "373") != 0 || waits++ > 100) break;
            Buf text = { 0 };
            whole_body(c, &text);
            free(text.data);
            poll(NULL, 0, 30);
            go--;
            continue;
        }
        drop(s);
        // Asking again is always safe, writing again is not.
        if (go || !used || !read || s->cancelled) {
            result_fail(r, BQL_LOST, s->cancelled ? "Stopped." : used || go ? "The connection to the server was lost." : "The server did not answer the way ClickHouse does.");
            return false;
        }
    }
    r->affected = 0;
    if (c->status != 200 || *c->code) {
        Buf text = { 0 };
        whole_body(c, &text);
        if (text.len) complain(r, st->sql, text.data);
        else {
            char why[80];
            snprintf(why, sizeof why, "The server answered with status %u.", c->status);
            result_fail(r, BQL_ERROR, why);
        free(r->code);
        r->code = copy_text("reading");
        }
        free(text.data);
        return false;
    }
    if (!answer(s, c, q, st, r)) return false;
    const char *wrote = strstr(c->summary, "\"written_rows\":\"");
    if (!r->columns && wrote) r->affected = strtoull(wrote + 16, NULL, 10);
    const char *p = st->sql;
    while (isspace((unsigned char)*p)) p++;
    char said[32];
    size_t n = 0;
    for (; n < sizeof said - 1 && isalpha((unsigned char)p[n]); n++) said[n] = (char)toupper((unsigned char)p[n]);
    said[n] = 0;
    free(r->command);
    r->command = copy_text(said);
    return true;
}

static void clickhouse_close(Session *s) {
    pthread_mutex_lock(&s->lock);
    Conn *c = s->conn;
    s->conn = NULL;
    pthread_mutex_unlock(&s->lock);
    if (!c) return;
    hang_up(c);
    free(c);
}

static bool clickhouse_open(Session *s, Result *r) {
    Conn *c = calloc(1, sizeof *c);
    if (!c) abort();
    random_name(c->session);
    random_name(c->query);
    if (!dial_up(c, s, NULL, false, r)) {
        free(c);
        return false;
    }
    Statement hello = { .sql = "SELECT value FROM system.settings WHERE name = 'readonly'", .expected = -1 };
    Buf text = { 0 };
    bool ok = post(c, s, &hello, "", false);
    if (!ok) result_fail(r, BQL_LOST, "The server did not answer the way ClickHouse does.");
    else {
        whole_body(c, &text);
        if (c->status != 200 || *c->code) {
            if (strstr(text.data, "Code: ")) complain(r, "", text.data);
            else result_fail(r, BQL_LOST, "The server did not answer the way ClickHouse does.");
            if (r->code && strcmp(r->code, "28P01") == 0 && !(s->password && *s->password)) { free(r->code); r->code = copy_text("password"); }
            r->status = BQL_LOST;
            ok = false;
        } else {
            // After the name and the type comes the value.
            char *value = strchr(text.data, '\n');
            value = value ? strchr(value + 1, '\n') : NULL;
            c->locked = value && (value[1] == '1' || value[1] == '2');
        }
    }
    free(text.data);
    if (!ok) {
        hang_up(c);
        free(c);
        return false;
    }
    wire_be_patient(&c->wire);
    pthread_mutex_lock(&s->lock);
    s->conn = c;
    pthread_mutex_unlock(&s->lock);
    return true;
}

// Asks for the statement to be stopped over a second connection, since the first one is busy with it.
static void clickhouse_cut(Session *s) {
    Conn *c = s->conn;
    wire_stop(&c->wire);
    tunnel_dead(c->wire.tunnel);
}

static void clickhouse_cancel(Session *s) {
    Conn *c = s->conn, *second = calloc(1, sizeof *second);
    Result *none = calloc(1, sizeof *none);
    if (!second || !none) abort();
    random_name(second->query);
    if (dial_up(second, s, c->wire.tunnel, true, none)) {
        char sql[120];
        snprintf(sql, sizeof sql, "KILL QUERY WHERE query_id = '%s' ASYNC", c->query);
        Statement st = { .sql = sql, .expected = -1 };
        Buf text = { 0 };
        if (post(second, s, &st, "", false)) whole_body(second, &text);
        free(text.data);
        hang_up(second);
    }
    free(second);
    free(none->error);
    free(none->code);
    free(none);
}

static void clickhouse_run(Session *s, Request *q, Result *r) {
    // There are no transactions here, so statements run one after another and the first failure ends it.
    for (uint32_t i = 0; i < q->statements; i++) {
        const Statement *st = &q->list[i];
        if (!(q->flags & BQL_READ_ONLY)) s->stage = 2;
        bool ok = one(s, q, st, r);
        if (ok && st->expected >= 0 && r->columns && r->rows != (uint64_t)st->expected) {
            // A check before a change, which asks for the row and must find exactly that many.
            result_fail(r, BQL_ERROR, r->rows ? "More than one row looks exactly like this one, so nothing was changed." : "The row may have been changed or deleted by someone else, so it was left alone.");
            free(r->code);
            r->code = copy_text("conflict");
            ok = false;
        }
        if (!ok) {
            r->failed_at = i;
            return;
        }
        result_step(s, q, r, i);
    }
}

// ---- rows from a file

static bool clickhouse_load_begin(Session *s, Load *l, Result *r) {
    Request q = { .flags = 0 };
    if (*l->before) {
        Statement make = { .sql = l->before, .expected = -1 };
        if (!one(s, &q, &make, r)) return false;
        l->made = true;
    }
    Buf insert = { 0 }, safe = { 0 };
    load_names(l, &insert, "INSERT INTO ");
    // Two files with the same rows are both wanted, so nothing is left out as a repetition.
    buf_say(&insert, " SETTINGS date_time_input_format = 'best_effort', insert_deduplicate = 0 FORMAT TabSeparated");
    buf_add(&insert, "", 1);
    buf_say(&l->other, "&query=");
    say_encoded(&safe, insert.data);
    buf_add(&l->other, safe.data, safe.len + 1);
    free(insert.data);
    free(safe.data);
    return true;
}

static bool clickhouse_load_send(Session *s, Load *l, Result *r) {
    Conn *c = s->conn;
    char *data = l->rows.data;
    size_t from = l->starts[l->from], end = l->starts[l->from + l->many];
    // The rows are the body of the question, up to a zero byte that stands here for a moment.
    buf_room(&l->rows, 1);
    data = l->rows.data;
    char kept = data[end];
    data[end] = 0;
    Statement st = { .sql = data + from, .expected = -1 };
    Request q = { .flags = 0 };
    c->insert = l->other.data;
    bool ok = one(s, &q, &st, r);
    c->insert = NULL;
    data[end] = kept;
    if (ok) return true;
    static const int rows[] = { 6, 25, 26, 27, 32, 33, 38, 41, 53, 69, 70, 72, 117, 131, 190, 321, 349, 376, 407, 441, 467, 469, 675, 676, 691 };
    int code = r->code ? atoi(r->code) : 0;
    l->fatal = true;
    for (size_t i = 0; i < sizeof rows / sizeof *rows; i++) if (rows[i] == code) l->fatal = false;
    char *at = r->error ? strstr(r->error, "(at row ") : NULL;
    if (at) {
        l->fault = strtoll(at + 8, NULL, 10) - 1;
        while (at > r->error && (at[-1] == ' ' || at[-1] == ':' || at[-1] == '\n')) at--;
        *at = 0;
    }
    // Constraint `small` for table shop.t (its number) is violated at row 5. Expression: (n < 1000). Column values: n = 5000
    char *table = r->error ? strstr(r->error, " for table ") : NULL, *is = table ? strstr(table, " is violated") : NULL;
    if (is) {
        char *row = strstr(is, " at row "), *rest = strstr(is, ". ");
        if (row && (!rest || row < rest)) l->fault = strtoll(row + 8, NULL, 10) - 1;
        memmove(table, " is violated", 12);
        if (rest) memmove(table + 12, rest, strlen(rest) + 1); else table[12] = 0;
    }
    return false;
}

static bool clickhouse_load_end(Session *s, Load *l, Result *r, bool keep) {
    (void)r;
    if (!keep && l->made && *l->undo) {
        // Only the table that was made for this goes away again.
        Request q = { .flags = 0 };
        Statement st = { .sql = l->undo, .expected = -1 };
        Result *said = result_new();
        one(s, &q, &st, said);
        result_drop(said);
        l->in = 0;
    }
    return keep;
}

const Loader clickhouse_loader = { 16 << 20, 250000, clickhouse_load_begin, clickhouse_load_send, clickhouse_load_end, one, NULL };

const Engine clickhouse_engine = { clickhouse_open, clickhouse_run, clickhouse_close, clickhouse_cancel, clickhouse_cut, .loader = &clickhouse_loader, .speaks = 'c', .title = "ClickHouse", .lasting = true };
