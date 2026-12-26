// The part of the app that keeps passwords, by itself, so that two builds of it can be tried against one Keychain.
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

char *keyring_read(const char *id);
bool keyring_save(const char *id, const char *password);
bool keyring_delete(const char *id);

// Makes every build another one for the Keychain.
const char *const which = BUILD;

static CFMutableDictionaryRef as_before(const char *id) {
    CFMutableDictionaryRef d = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFStringRef account = CFStringCreateWithCString(NULL, id, kCFStringEncodingUTF8);
    CFDictionarySetValue(d, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(d, kSecAttrService, CFSTR("BloodQL"));
    CFDictionarySetValue(d, kSecAttrAccount, account);
    CFRelease(account);
    return d;
}

// Nobody waits for news here.
void session_wake(void) {}

int main(int argc, char **argv) {
    if (argc < 3) return 2;
    // Fails instead of asking, since nobody is here to answer.
    SecKeychainSetUserInteractionAllowed(false);
    const char *does = argv[1], *id = argv[2];
    if (!strcmp(does, "build")) { puts(which); return 0; }
    if (!strcmp(does, "read")) { char *found = keyring_read(id); if (!found) return 1; fputs(found, stdout); return 0; }
    if (!strcmp(does, "save")) return keyring_save(id, argv[3]) ? 0 : 1;
    if (!strcmp(does, "delete")) return keyring_delete(id) ? 0 : 1;
    CFMutableDictionaryRef d = as_before(id);
    if (!strcmp(does, "old-save")) {
        CFDataRef data = CFDataCreate(NULL, (const UInt8 *)argv[3], (CFIndex)strlen(argv[3]));
        CFDictionarySetValue(d, kSecValueData, data);
        return SecItemAdd(d, NULL) == errSecSuccess ? 0 : 1;
    }
    if (!strcmp(does, "old-read")) {
        CFDictionarySetValue(d, kSecReturnData, kCFBooleanTrue);
        CFTypeRef found = NULL;
        OSStatus status = SecItemCopyMatching(d, &found);
        printf("%d", (int)status);
        return status == errSecSuccess ? 0 : 1;
    }
    return 2;
}
