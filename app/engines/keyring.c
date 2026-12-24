// Passwords live in the system's own keyring. On a Mac that is the login Keychain, and on Linux it
// is the Secret Service, reached through secret-tool so the password is never in an argument.
#include "engine.h"

#include <stdlib.h>
#include <string.h>

#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>

static CFMutableDictionaryRef item(const char *id) {
    CFMutableDictionaryRef d = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFStringRef account = CFStringCreateWithCString(NULL, id, kCFStringEncodingUTF8);
    CFDictionarySetValue(d, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(d, kSecAttrService, CFSTR("BloodQL"));
    CFDictionarySetValue(d, kSecAttrAccount, account);
    CFRelease(account);
    return d;
}

char *keyring_read(const char *id) {
    CFMutableDictionaryRef d = item(id);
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

bool keyring_delete(const char *id) {
    CFMutableDictionaryRef d = item(id);
    OSStatus status = SecItemDelete(d);
    CFRelease(d);
    return status == errSecSuccess || status == errSecItemNotFound;
}

bool keyring_save(const char *id, const char *password) {
    CFMutableDictionaryRef d = item(id);
    CFDataRef data = CFDataCreate(NULL, (const UInt8 *)password, (CFIndex)strlen(password));
    const void *keys[] = { kSecValueData };
    const void *values[] = { data };
    CFDictionaryRef change = CFDictionaryCreate(NULL, keys, values, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    OSStatus status = SecItemUpdate(d, change);
    if (status == errSecItemNotFound) {
        CFDictionarySetValue(d, kSecValueData, data);
        status = SecItemAdd(d, NULL);
    }
    CFRelease(change);
    CFRelease(data);
    CFRelease(d);
    return status == errSecSuccess;
}

#else
#include "process.h"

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
        if (kept && *kept && !keyring_save(s->target, kept)) result_fail(r, BQL_ERROR, "The system keyring did not take the password.");
        for (volatile char *p = kept; p && *p; p++) *p = 0;
        free(kept);
        return;
    }
    bool ok = strcmp(st->sql, "save") == 0 ? st->params && keyring_save(s->target, st->values[0]) : keyring_delete(s->target);
    if (!ok) result_fail(r, BQL_ERROR, "The system keyring did not take the password.");
}

static void ring_close(Session *s) { s->conn = NULL; }
static void ring_cancel(Session *s) { (void)s; }

const Engine keyring_engine = { ring_open, ring_run, ring_close, ring_cancel, .finishes = true, .loader = NULL };
