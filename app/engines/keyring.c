// Passwords live in the system's own keyring. On a Mac that is the login Keychain, reached through security, and on Linux
// it is the Secret Service, reached through secret-tool. The password is never in an argument.
#include "begin.h"
#include "engine.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "process.h"

#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#include <stdio.h>

// The Keychain lets a program in by its signature, and without a certificate from Apple that is another one in every
// version. The person would be asked for the password of the Mac after each update, once for every session. So the
// system's own tool keeps the passwords, like secret-tool does on Linux, and it stays the same.
#define TOOL "/usr/bin/security"
#define SERVICE "BloodQL passwords"
enum { NOT_THERE = 44, LONGEST = 4000 };

static void wipe_text(char *text) {
    for (volatile char *p = text; p && *p; p++) *p = 0;
    free(text);
}

// What an earlier version kept under its own name.
static CFMutableDictionaryRef old_item(const char *id) {
    CFMutableDictionaryRef d = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFStringRef account = CFStringCreateWithCString(NULL, id, kCFStringEncodingUTF8);
    CFDictionarySetValue(d, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(d, kSecAttrService, CFSTR("BloodQL"));
    if (account) { CFDictionarySetValue(d, kSecAttrAccount, account); CFRelease(account); }
    return d;
}

static bool old_delete(const char *id) {
    CFMutableDictionaryRef d = old_item(id);
    OSStatus status = SecItemDelete(d);
    CFRelease(d);
    return status == errSecSuccess || status == errSecItemNotFound;
}

static char *old_read(const char *id) {
    CFMutableDictionaryRef d = old_item(id);
    CFDictionarySetValue(d, kSecReturnData, kCFBooleanTrue);
    CFTypeRef found = NULL;
    OSStatus status = SecItemCopyMatching(d, &found);
    CFRelease(d);
    if (status != errSecSuccess || !found) return NULL;
    CFIndex n = CFDataGetLength(found);
    char *out = calloc(1, (size_t)n + 1);
    if (out) memcpy(out, CFDataGetBytePtr(found), (size_t)n);
    CFRelease(found);
    return out;
}

static char *hex_text(const char *text) {
    size_t n = strlen(text);
    char *out = calloc(1, n * 2 + 1);
    for (size_t i = 0; out && i < n; i++) snprintf(out + i * 2, 3, "%02x", (unsigned char)text[i]);
    return out;
}

// The tool prints whatever is not plain text as digits and does not say so, so such a password is kept as digits.
// It takes no empty one either.
static bool is_plain(const char *text) {
    if (!*text || !strncmp(text, "hex:", 4)) return false;
    for (const char *p = text; *p; p++) if ((unsigned char)*p < 0x20 || (unsigned char)*p > 0x7e) return false;
    return true;
}

static char *tool_read(const char *id, int *code) {
    const char *args[] = { TOOL, "find-generic-password", "-s", SERVICE, "-a", id, "-w", NULL };
    char *out = NULL;
    *code = run_program(args, NULL, &out);
    if (*code != 0 || !out) { wipe_text(out); return NULL; }
    size_t n = strlen(out);
    if (n && out[n - 1] == '\n') out[--n] = 0;
    if (strncmp(out, "hex:", 4)) return out;
    char *text = calloc(1, n);
    for (size_t i = 4, at = 0; text && i + 1 < n; i += 2) {
        unsigned value = 0;
        if (sscanf(out + i, "%2x", &value) != 1) break;
        text[at++] = (char)value;
    }
    wipe_text(out);
    return text;
}

bool keyring_save(const char *id, const char *password) {
    if (strpbrk(id, "\"\\\n")) return false;
    char *kept = NULL, *digits = NULL;
    if (is_plain(password)) kept = hex_text(password);
    else if ((digits = hex_text(password))) {
        size_t n = strlen(digits) + 5;
        char *marked = calloc(1, n);
        if (marked) { snprintf(marked, n, "hex:%s", digits); kept = hex_text(marked); }
        wipe_text(marked);
    }
    wipe_text(digits);
    size_t room = kept ? strlen(kept) + strlen(id) + 160 : 0;
    // The tool cuts a longer line in two.
    char *line = room && room < LONGEST ? calloc(1, room) : NULL;
    if (line) snprintf(line, room, "add-generic-password -U -s \"" SERVICE "\" -l BloodQL -a \"%s\" -X %s\n", id, kept);
    wipe_text(kept);
    if (!line) return false;
    // Read from its input, so that no other program sees the password among the arguments.
    const char *args[] = { TOOL, "-i", NULL };
    run_program(args, line, NULL);
    wipe_text(line);
    // It ends well even when a line did not, so what it kept is looked at.
    int code = 0;
    char *now = tool_read(id, &code);
    bool same = now && !strcmp(now, password);
    wipe_text(now);
    if (same) old_delete(id);
    return same;
}

char *keyring_read(const char *id) {
    int code = 0;
    char *out = tool_read(id, &code);
    if (out || code != NOT_THERE) return out;
    // Moved over the first time it is needed, which is the last time the Mac asks.
    out = old_read(id);
    if (out) keyring_save(id, out);
    return out;
}

bool keyring_delete(const char *id) {
    const char *args[] = { TOOL, "delete-generic-password", "-s", SERVICE, "-a", id, NULL };
    int code = run_program(args, NULL, NULL);
    return old_delete(id) && (code == 0 || code == NOT_THERE);
}

#else

char *keyring_read(const char *id) {
    const char *args[] = { "secret-tool", "lookup", "application", "bloodql", "connection", id, NULL };
    char *out = NULL;
    if (run_program(args, NULL, &out) == 0 && out && *out) return out;
    free(out);
    return NULL;
}

bool keyring_delete(const char *id) {
    const char *args[] = { "secret-tool", "clear", "application", "bloodql", "connection", id, NULL };
    return run_program(args, NULL, NULL) >= 0;
}

bool keyring_save(const char *id, const char *password) {
    const char *args[] = { "secret-tool", "store", "--label=BloodQL", "application", "bloodql", "connection", id, NULL };
    return run_program(args, password, NULL) == 0;
}
#endif

// Nobody waits for a password to be saved, so what went wrong is kept here until the window asks.
static _Atomic uint32_t lost;

// 1 when there is no program that reaches the keyring, and 2 when the keyring said no. It is told once.
uint32_t bql_ring_lost(void) { return atomic_exchange(&lost, 0); }

static void not_kept(Result *r) {
    result_fail(r, BQL_ERROR, "The system keyring did not take the password.");
#ifdef __APPLE__
    atomic_store(&lost, 2);
#else
    const char *args[] = { "secret-tool", "--version", NULL };
    char *said = NULL;
    int code = run_program(args, NULL, &said);
    free(said);
    // Older ones do not know that word, but they are there and say so.
    atomic_store(&lost, code < 0 || code == 127 ? 1 : 2);
#endif
    session_wake();
}

// The keyring may ask the person to unlock it, so it is used through a session like a database.
static bool ring_open(Session *s, Result *r) {
    (void)r;
    s->conn = s;
    return true;
}

static void ring_run(Session *s, Request *q, Result *r) {
    const Statement *st = &q->list[0];
    if (strcmp(st->sql, "read") == 0) {
        // One row with a column for each name that was asked for, and null for what is not there.
        result_columns(r, st->params);
        for (uint32_t i = 0; i < st->params; i++) r->names[i] = copy_text(st->values[i]);
        for (uint32_t i = 0; i < st->params; i++) {
            char *found = keyring_read(st->values[i]);
            result_value(r, found ? found : "", found ? strlen(found) : 0, found == NULL);
            free(found);
        }
        return;
    }
    if (!strcmp(st->sql, "copy")) {
        // Another connection to the same server gets the same password. Without one there is nothing to do.
        char *kept = st->params ? keyring_read(st->values[0]) : NULL;
        if (kept && *kept && !keyring_save(s->target, kept)) not_kept(r);
        secret_wipe(kept);
        // So do the SSH server, the proxy and the client key on the way there.
        static const char *const marks[] = { "#ssh", "#proxy", "#key" };
        for (int i = 0; i < 3 && st->params; i++) {
            char from[400], to[400];
            snprintf(from, sizeof from, "%.300s%s", st->values[0], marks[i]);
            snprintf(to, sizeof to, "%.300s%s", s->target, marks[i]);
            char *more = keyring_read(from);
            if (more && *more) keyring_save(to, more);
            secret_wipe(more);
        }
        return;
    }
    if (strcmp(st->sql, "save") == 0) { if (!st->params || !keyring_save(s->target, st->values[0])) not_kept(r); }
    else if (!keyring_delete(s->target)) result_fail(r, BQL_ERROR, "The system keyring did not take the password away.");
}

static void ring_close(Session *s) { s->conn = NULL; }
static void ring_cancel(Session *s) { (void)s; }

const Engine keyring_engine = { ring_open, ring_run, ring_close, ring_cancel, .finishes = true, .loader = NULL };
