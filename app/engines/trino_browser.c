// The server names a page where the person signs in, and an address that tells the token once they are done. Many sessions of
// one connection need the same token, so the first one asks and the others wait for it.
#include "trino_browser.h"

#include <openssl/crypto.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "asking.h"
#include "walk.h"

bool keyring_save(const char *id, const char *password);
bool keyring_delete(const char *id);

typedef struct Known {
    struct Known *next;
    // Where it is valid, and which connection keeps it in the keyring.
    char *place, *secret, *token;
    bool busy, looked;
    // How the last attempt went wrong, and when, or empty.
    char why[400];
    int64_t failed;
    // It was the person who did not want to.
    bool no;
} Known;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static Known *all;

static int64_t moment(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void wipe(char *text) {
    if (text) OPENSSL_cleanse(text, strlen(text));
    free(text);
}

void browser_place(Place *out, Session *s, const Address *a) {
    char *user = wire_setting(s->target, "user", "");
    snprintf(out->text, sizeof out->text, "%s|%s|%.500s", a->host, a->port, user);
    free(user);
}

// The lock is held.
static Known *of(Session *s, const Place *place) {
    Known *k = all;
    while (k && (strcmp(k->place, place->text) || strcmp(k->secret, s->secret))) k = k->next;
    if (k) return k;
    k = calloc(1, sizeof *k);
    if (!k) abort();
    k->place = copy_text(place->text);
    k->secret = copy_text(s->secret);
    k->next = all;
    all = k;
    return k;
}

// The keyring has the place in front of the token, with a line between them.
static char *kept(const Known *k) {
    if (!*k->secret) return NULL;
    char name[330];
    snprintf(name, sizeof name, "%.300s#browser", k->secret);
    char *both = keyring_read(name), *line = both ? strchr(both, '\n') : NULL, *token = NULL;
    if (line && (size_t)(line - both) == strlen(k->place) && !strncmp(both, k->place, strlen(k->place)) && line[1]) token = copy_text(line + 1);
    wipe(both);
    return token;
}

char *browser_known(Session *s, const Place *place) {
    pthread_mutex_lock(&lock);
    Known *k = of(s, place);
    if (!k->token && !k->looked) k->token = kept(k);
    k->looked = true;
    char *token = k->token ? copy_text(k->token) : NULL;
    pthread_mutex_unlock(&lock);
    return token;
}

static void *keep(void *arg) {
    char **both = arg;
    if (both[1]) keyring_save(both[0], both[1]); else keyring_delete(both[0]);
    free(both[0]);
    wipe(both[1]);
    free(both);
    return NULL;
}

// The keyring may want to be unlocked first, and nobody should wait for that. Without a text it forgets.
static void keep_apart(const char *secret, const char *place, const char *token) {
    if (!*secret) return;
    char **both = calloc(2, sizeof *both);
    size_t room = strlen(secret) + 16;
    if (!both || !(both[0] = malloc(room))) abort();
    snprintf(both[0], room, "%.300s#browser", secret);
    if (token) {
        size_t n = strlen(place) + strlen(token) + 2;
        if (!(both[1] = malloc(n))) abort();
        snprintf(both[1], n, "%s\n%s", place, token);
    }
    pthread_t thread;
    if (pthread_create(&thread, NULL, keep, both) == 0) pthread_detach(thread); else keep(both);
}

// Somebody wants to sign in as somebody else, or the connection is gone.
void bql_forget_browser(const uint8_t *secret, size_t len) {
    char *which = copy_bytes(secret, len);
    pthread_mutex_lock(&lock);
    for (Known *k = all; k; k = k->next) if (!strcmp(k->secret, which)) { wipe(k->token); k->token = NULL; k->looked = true; }
    pthread_mutex_unlock(&lock);
    keep_apart(which, "", NULL);
    free(which);
}

typedef struct { Session *s; Service *v; } Waiting;

static void give_up(void *to) {
    Waiting *w = to;
    pthread_mutex_lock(&w->s->lock);
    service_cancel(w->v);
    pthread_mutex_unlock(&w->s->lock);
}

// Only the path counts, since the server may not know by which name, or through which tunnel, we came.
static bool path_of(const char *url, char *out, size_t room) {
    const char *path = strstr(url, "://");
    path = path ? strchr(path + 3, '/') : NULL;
    if (!path || strlen(path) >= room || path[strcspn(path, " \r\n")]) return false;
    snprintf(out, room, "%s", path);
    return true;
}

// The address comes from the server and goes to the program that opens pages, so it has to be nothing but one.
static bool is_page(const char *url) {
    Address a;
    if (strlen(url) > 3900 || !web_address(url, &a) || !(a.tls || web_here(a.host))) return false;
    for (const char *p = url; *p; p++) if ((unsigned char)*p <= ' ' || (unsigned char)*p > '~' || strchr("\"'<>\\^`{|}", *p)) return false;
    return true;
}

static bool refused(const Asking *a) { return a && asking_refused(a); }

static void rest(Session *s, const Asking *a, int ms) { for (; ms > 0 && !service_stopped(s) && !refused(a); ms -= 50) poll(NULL, 0, 50); }

// Asks until the server has a token. It answers after a while when there is none yet, and then names where to ask next.
static char *wait_for(Session *s, Service *v, const Asking *a, const char *asks, char *why, size_t room, Result *r) {
    static const char *const names[] = { "token", "nextUri", "error" };
    char path[1024], *token = NULL;
    Buf reply = { 0 };
    if (!path_of(asks, path, sizeof path)) { snprintf(why, room, "Trino named no place that tells when the sign-in is done."); return NULL; }
    // The server is quiet for some seconds before it says that nobody was there yet. Without this it would be asked twice.
    v->brief = 60;
    for (int lost = 0; !token && !*why;) {
        if (refused(a)) { snprintf(why, room, "Signing in was cancelled."); break; }
        reply.len = 0;
        v->address.path = path;
        v->address.path_len = strlen(path);
        bool ok = service_ask(s, v, "", NULL, true, false, &reply, r);
        if (refused(a)) { snprintf(why, room, "Signing in was cancelled."); break; }
        if (service_stopped(s)) { snprintf(why, room, "Stopped."); break; }
        int code = v->web.code;
        // A line on the way may end what is quiet for long, so asking again is normal.
        if (!ok || code == 429 || code >= 502) {
            if (++lost > 20) snprintf(why, room, "The connection to Trino was lost during the sign-in.");
            else rest(s, a, lost * 200);
            continue;
        }
        result_forget(r);
        lost = 0;
        buf_add(&reply, "", 1);
        reply.len--;
        Json f[3];
        Json all_of = { reply.data, reply.data + reply.len };
        char *next = NULL, *said = NULL;
        if (code == 200 && json_fields(&all_of, names, f, 3)) {
            token = json_string(f[0]);
            next = json_string(f[1]);
            said = json_string(f[2]);
        }
        if (token && (!*token || token[strcspn(token, " \r\n")])) { wipe(token); token = NULL; }
        if (token) break;
        if (said) snprintf(why, room, "The sign-in did not work. %.300s", said);
        else if (!next || !path_of(next, path, sizeof path)) snprintf(why, room, "The sign-in was not finished in time. Try again.");
        free(next);
        free(said);
    }
    v->brief = 0;
    if (reply.data) OPENSSL_cleanse(reply.data, reply.len);
    free(reply.data);
    if (!token) return NULL;
    // The server keeps it until somebody says that it arrived.
    Buf left = { 0 };
    v->web.method = "DELETE ";
    service_ask(s, v, "", NULL, true, false, &left, r);
    v->web.method = NULL;
    free(left.data);
    result_forget(r);
    return token;
}

char *browser_sign_in(Session *s, Service *v, const Place *place, const char *page, const char *asks, const char *stale, Result *r) {
    pthread_mutex_lock(&lock);
    Known *k = of(s, place);
    int64_t from = moment();
    while (k->busy) {
        struct timespec t;
        clock_gettime(CLOCK_REALTIME, &t);
        t.tv_nsec += 50000000;
        if (t.tv_nsec >= 1000000000) { t.tv_sec++; t.tv_nsec -= 1000000000; }
        pthread_cond_timedwait(&changed, &lock, &t);
        if (service_stopped(s)) { pthread_mutex_unlock(&lock); service_fail(r, BQL_CANCELLED, "", "Stopped."); return NULL; }
    }
    // Another session was quicker.
    if (k->token && (!stale || strcmp(k->token, stale))) {
        char *token = copy_text(k->token);
        pthread_mutex_unlock(&lock);
        return token;
    }
    // Nobody wants to be asked again right after they said no, and what was asked before that gets the same answer. A window
    // has a few things waiting when it opens a connection.
    if (*k->why && (k->failed >= from || (k->no && from - k->failed < 1500))) {
        char why[400];
        snprintf(why, sizeof why, "%s", k->why);
        pthread_mutex_unlock(&lock);
        service_fail(r, BQL_LOST, "browser", why);
        return NULL;
    }
    k->busy = true;
    pthread_mutex_unlock(&lock);

    char why[400] = "", *token = NULL;
    bool no = false;
    // Without a page the server renews the token by itself, and only the new one has to be fetched.
    if (*page && !is_page(page)) snprintf(why, sizeof why, "Trino named a sign-in page that is not a safe address, so BloodQL does not open it.");
    else {
        Waiting w = { s, v };
        Asking *a = *page ? asking_page(s->window, v->address.host, page, give_up, &w) : NULL;
        if (a && asking_unanswered(a)) snprintf(why, sizeof why, "Trino wants you to sign in again. Open this connection in the BloodQL window and sign in there.");
        else token = wait_for(s, v, a, asks, why, sizeof why, r);
        no = refused(a);
        asking_close(a);
    }
    pthread_mutex_lock(&lock);
    k->busy = false;
    wipe(k->token);
    k->token = token ? copy_text(token) : NULL;
    k->looked = true;
    snprintf(k->why, sizeof k->why, "%s", why);
    k->failed = moment();
    k->no = no;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&lock);
    if (token) keep_apart(k->secret, k->place, token);
    else service_fail(r, service_stopped(s) ? BQL_CANCELLED : BQL_LOST, "browser", why);
    return token;
}
