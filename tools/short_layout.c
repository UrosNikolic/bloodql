// Only for the checks. Loaded into the app it says the length of every keyboard layout as COSMIC 1.12 does, without the
// NUL that ends it.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <string.h>
#include <wayland-client.h>

static struct wl_keyboard_listener theirs, ours;

static void layout(void *data, struct wl_keyboard *keyboard, uint32_t format, int32_t file, uint32_t size) {
    theirs.keymap(data, keyboard, format, file, size - 1);
}

int wl_proxy_add_listener(struct wl_proxy *proxy, void (**listener)(void), void *data) {
    int (*add)(struct wl_proxy *, void (**)(void), void *) = dlsym(RTLD_NEXT, "wl_proxy_add_listener");
    if (strcmp(wl_proxy_get_class(proxy), "wl_keyboard") == 0) {
        memcpy(&theirs, listener, sizeof theirs);
        ours = theirs;
        ours.keymap = layout;
        listener = (void (**)(void))&ours;
    }
    return add(proxy, listener, data);
}
