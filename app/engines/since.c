// What the app asks PostgreSQL about itself is not the same in every version. A question that needs something newer
// says so where it needs it, as `{{12 a.attgenerated {{else}} ''}}`, and gets the words for the server it goes to.
// Only questions of the app are looked at, never what a person or an agent wrote. What stands between quotes is left
// alone, so a table can be called anything. MariaDB counts as newer than every MySQL, and `{{maria 11.5 ...}}` is for it alone.
#include "pack.h"
#include "since.h"
#include "maria.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The number behind the opening, as the server writes it: 9.5 is 90500 and 12 is 120000. Moves past it, or gives 0.
static int number(const char **at) {
    const char *p = *at + 2;
    bool maria = !strncmp(p, "maria ", 6);
    if (maria) {
        p += 6;
        if (!isdigit((unsigned char)*p) || !strchr(" .", p[strspn(p, "0123456789")])) { *at = p; return MARIA; }
    }
    if (!isdigit((unsigned char)*p)) return 0;
    char *end;
    long major = strtol(p, &end, 10), minor = 0;
    if (*end == '.') minor = strtol(end + 1, &end, 10);
    if (*end != ' ' && *end != '\n') return 0;
    *at = end + 1;
    return (maria ? MARIA : 0) + (int)(major * 10000 + minor * 100);
}

static const char *past_quotes(const char *p) {
    char quote = *p++;
    while (*p && *p != quote) p++;
    return *p ? p + 1 : p;
}

// Writes what this server gets, until the text ends or the part that was opened does.
static const char *fill(Buf *out, const char *p, int version, bool inside, bool kept) {
    while (*p) {
        const char *from = p;
        if (*p == '\'' || *p == '"' || *p == '`') p = past_quotes(p);
        else if (p[0] == '-' && p[1] == '-') p += strcspn(p, "\n");
        else if (inside && p[0] == '}' && p[1] == '}') return p + 2;
        else if (inside && !strncmp(p, "{{else}}", 8)) { kept = !kept; p += 8; continue; }
        else if (p[0] == '{' && p[1] == '{') {
            int needs = number(&p);
            if (needs) {
                // Neither side of a part that is left out comes back, whatever it says itself.
                Buf none = { 0 };
                p = fill(kept ? out : &none, p, version, true, version >= needs);
                free(none.data);
                continue;
            }
            p += 2;
        } else p++;
        if (kept) buf_add(out, from, (size_t)(p - from));
    }
    return p;
}

char *words_for(const char *sql, int version) {
    if (!strstr(sql, "{{")) return NULL;
    Buf out = { 0 };
    fill(&out, sql, version, false, true);
    buf_add(&out, "", 1);
    return out.data;
}

int decimals(unsigned type) {
    switch (type) {
    case 700: case 1021: return 1;
    case 701: case 1022: return 2;
    // point, lseg, path, box, polygon, line and circle
    case 600: case 601: case 602: case 603: case 604: case 628: case 718: return 2;
    default: return 0;
    }
}

void shorten(char *text, bool single) {
    char *to = text;
    for (const char *p = text; *p;) {
        bool number = (*p >= '0' && *p <= '9') || (*p == '-' && p[1] >= '0' && p[1] <= '9');
        if (!number) {
            // NaN, NULL and Infinity have no digits, so they pass by as they are.
            *to++ = *p++;
            continue;
        }
        size_t n = strspn(p, "0123456789.eE+-");
        char whole[48], said[48];
        bool same = false;
        if (n < sizeof whole) {
            memcpy(whole, p, n);
            whole[n] = 0;
            char *end;
            double exact = single ? strtof(whole, &end) : strtod(whole, &end);
            for (int digits = single ? 6 : 15; !*end && !same && digits <= (single ? 9 : 17); digits++) {
                snprintf(said, sizeof said, "%.*g", digits, exact);
                same = (single ? strtof(said, NULL) : strtod(said, NULL)) == exact && strlen(said) <= n;
            }
        }
        if (same) {
            size_t m = strlen(said);
            memcpy(to, said, m);
            to += m;
        } else {
            memmove(to, p, n);
            to += n;
        }
        p += n;
    }
    *to = 0;
}
