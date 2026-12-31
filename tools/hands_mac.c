// What a person's hands and a screen reader do on a Mac, for tests: hands_mac tree PID | hands_mac press PID NAME
#include <ApplicationServices/ApplicationServices.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *said(CFTypeRef v) {
    if (!v) return strdup("");
    CFStringRef s = CFGetTypeID(v) == CFStringGetTypeID() ? (CFStringRef)CFRetain(v) : CFGetTypeID(v) == CFNumberGetTypeID() ? CFStringCreateWithFormat(NULL, NULL, CFSTR("%@"), v) : NULL;
    if (!s) return strdup("");
    CFIndex room = CFStringGetMaximumSizeForEncoding(CFStringGetLength(s), kCFStringEncodingUTF8) + 1;
    char *out = calloc(1, (size_t)room);
    CFStringGetCString(s, out, room, kCFStringEncodingUTF8);
    CFRelease(s);
    for (char *c = out; *c; c++) if (*c == '\n' || *c == '\t') *c = ' ';
    return out;
}

static char *part(AXUIElementRef e, CFStringRef what) {
    CFTypeRef v = NULL;
    AXError bad = AXUIElementCopyAttributeValue(e, what, &v);
    char *out = said(bad ? NULL : v);
    if (v) CFRelease(v);
    return out;
}

// Prints every part, or presses the first one with the name. Says whether to go on.
static bool walk(AXUIElementRef e, int depth, const char *wanted) {
    char *role = part(e, kAXRoleAttribute), *title = part(e, kAXTitleAttribute), *about = part(e, kAXDescriptionAttribute);
    const char *name = *title ? title : about;
    bool on = true;
    if (!wanted) {
        char *value = part(e, kAXValueAttribute);
        printf("%s\t%s\t%s\n", role, name, value);
        free(value);
    } else if (!strcmp(name, wanted) && strcmp(role, "AXWindow")) {
        AXError bad = AXUIElementPerformAction(e, kAXPressAction);
        if (!bad) { printf("pressed\n"); on = false; }
        else fprintf(stderr, "%s %s refuses a press with %d\n", role, name, (int)bad);
    }
    free(role); free(title); free(about);
    CFTypeRef kids = NULL;
    if (on && depth < 60 && !AXUIElementCopyAttributeValue(e, kAXChildrenAttribute, &kids) && kids) {
        for (CFIndex i = 0; on && i < CFArrayGetCount(kids); i++) on = walk((AXUIElementRef)CFArrayGetValueAtIndex(kids, i), depth + 1, wanted);
    }
    if (kids) CFRelease(kids);
    return on;
}

int main(int n, char **words) {
    if (n < 3) return 2;
    if (!AXIsProcessTrusted()) fprintf(stderr, "macOS does not let this program see other windows\n");
    AXUIElementRef app = AXUIElementCreateApplication((pid_t)atoi(words[2]));
    AXUIElementSetMessagingTimeout(app, 10);
    CFTypeRef windows = NULL;
    AXError bad = AXUIElementCopyAttributeValue(app, kAXWindowsAttribute, &windows);
    if (bad) { fprintf(stderr, "no windows, error %d\n", (int)bad); return 1; }
    const char *wanted = !strcmp(words[1], "press") && n > 3 ? words[3] : NULL;
    bool on = true;
    for (CFIndex i = 0; on && i < CFArrayGetCount(windows); i++) on = walk((AXUIElementRef)CFArrayGetValueAtIndex(windows, i), 0, wanted);
    return wanted && on ? 1 : 0;
}
