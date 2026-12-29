// Talks to a database behind a web API. See `service.h`.
#include "begin.h"
#include "pack.h"
#include "service.h"
#include "tunnel.h"

#include <openssl/crypto.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool service_fail(Result *r, uint32_t status, const char *code, const char *why) {
    result_fail(r, status, why);
    free(r->code);
    r->code = copy_text(code);
    return false;
}

bool service_say(const Service *v, Result *r, uint32_t status, const char *code, const char *why) {
    Buf b = { 0 };
    for (const char *p = why; *p; p++) {
        if (*p == '@') buf_say(&b, v->about->title);
        else if (*p == '^') buf_say(&b, v->about->owner);
        else buf_add(&b, p, 1);
    }
    buf_add(&b, "", 1);
    service_fail(r, status, code, b.data);
    free(b.data);
    return false;
}

bool service_stopped(Session *s) {
    pthread_mutex_lock(&s->lock);
    bool stopped = s->cancelled;
    pthread_mutex_unlock(&s->lock);
    return stopped;
}

bool service_address(Session *s, Address *a, const char *usual_host) {
    a->tls = wire_wants_tls(s->target);
    const char *usual = a->tls ? "443" : "80";
    char *host = wire_setting(s->target, "host", usual_host), *port = wire_setting(s->target, "port", usual);
    int number = strlen(port) <= 5 && !port[strspn(port, "0123456789")] ? atoi(port) : 0;
    bool ok = web_plain(host) && number > 0 && number <= 65535;
    if (ok) {
        snprintf(a->host, sizeof a->host, "%s", host);
        snprintf(a->port, sizeof a->port, "%s", port);
        a->own_port = strcmp(port, usual) != 0;
    }
    free(host);
    free(port);
    return ok;
}

bool service_key(const Session *s, const Service *v, const char *what, Result *r) {
    char why[200];
    if (!*s->password) {
        snprintf(why, sizeof why, "@ wants %s. Enter one in the connection settings.", what);
        return service_say(v, r, BQL_LOST, "password", why);
    }
    for (const unsigned char *p = (const unsigned char *)s->password; *p; p++) {
        if (*p > ' ' && *p < 127) continue;
        const char *name = strchr(what, ' ');
        snprintf(why, sizeof why, "@ refused the%s. Check it for spaces or line breaks.", name ? name : " key");
        return service_say(v, r, BQL_LOST, "28P01", why);
    }
    return true;
}

void service_disconnect(Session *s, Service *v) {
    pthread_mutex_lock(&s->lock);
    wire_close(&v->web.wire);
    pthread_mutex_unlock(&s->lock);
}

static bool halted(Session *s, Service *v, Result *r) {
    service_disconnect(s, v);
    return service_fail(r, BQL_CANCELLED, "", "Stopped.");
}

// The same after something was sent. The other side goes on with a change when nobody listens any more.
static bool left(Session *s, Service *v, bool read, Result *r) {
    halted(s, v, r);
    return read ? false : service_say(v, r, BQL_CANCELLED, "", "Stopped. ^ may still have done it, so look before you run it again.");
}

void service_hold(Session *s, Service *v, bool on) {
    pthread_mutex_lock(&s->lock);
    v->held = on;
    pthread_mutex_unlock(&s->lock);
}

bool service_reach(Session *s, Service *v, bool force, Result *r) {
    Wire *w = &v->web.wire;
    if (w->fd >= 0 && wire_gone(w)) service_disconnect(s, v);
    if (w->fd < 0) {
        // Connecting gives up when somebody stopped, which must not happen to what has to be done anyway.
        bool was = false;
        pthread_mutex_lock(&s->lock);
        if (force && !s->closing) { was = s->cancelled; s->cancelled = false; }
        pthread_mutex_unlock(&s->lock);
        Wire fresh = { .fd = -1 };
        bool opened = wire_open(&fresh, s, v->address.port, r);
        pthread_mutex_lock(&s->lock);
        if (was) s->cancelled = true;
        if (opened) *w = fresh;
        pthread_mutex_unlock(&s->lock);
        if (!opened) return false;
        if (!force && service_stopped(s)) return halted(s, v, r);
        if (v->address.tls && !wire_encrypt(w, s, r)) { service_disconnect(s, v); return false; }
    }
    // The servers themselves give up on a statement after 30 seconds at most.
    if (force) wire_patience(w, 10); else if (v->brief) wire_patience(w, v->brief); else if (v->held) wire_patience(w, 40); else wire_be_patient(w);
    return (force || !service_stopped(s)) || halted(s, v, r);
}

static bool talk(Session *s, Service *v, const char *more, const char *body, bool read, bool force, Result *r) {
    Web *web = &v->web;
    const char *scheme = v->about->scheme;
    size_t room = strlen(s->password) + (scheme ? strlen(scheme) : 0) + strlen(more) + (v->acting ? strlen(v->acting) : 0) + 24;
    char *head = malloc(room);
    if (!head) abort();
    if (!scheme) snprintf(head, room, "%s", more);
    else snprintf(head, room, "Authorization: %s %s%s%s\r\n%s", scheme, s->password, v->acting ? ":" : "", v->acting ? v->acting : "", more);
    bool sent = false;
    // A connection that was open before may have ended meanwhile. Reading is then tried once more, and writing never is.
    for (bool again = (read || force) && !v->brief && web->wire.fd >= 0; service_reach(s, v, force, r); again = false) {
        web->keep = !force;
        web->broken = false;
        if (!read) s->stage = 2;
        if ((sent = web_ask(web, &v->address, head, body))) break;
        service_disconnect(s, v);
        if (!force && service_stopped(s)) { left(s, v, read, r); break; }
        if (!again) { service_say(v, r, BQL_LOST, "", "@ closed the connection. Check the database before trying again."); break; }
    }
    OPENSSL_cleanse(head, room);
    free(head);
    return sent;
}

bool service_ask(Session *s, Service *v, const char *more, const char *body, bool read, bool force, Buf *reply, Result *r) {
    Web *web = &v->web;
    pthread_mutex_lock(&s->lock);
    v->forcing = force;
    pthread_mutex_unlock(&s->lock);
    bool ok = talk(s, v, more, body, read, force, r);
    if (ok && web->code >= 300 && web->code < 400) {
        service_disconnect(s, v);
        ok = service_say(v, r, BQL_ERROR, "", "@ sent a redirect. Check the host.");
    }
    char piece[16384];
    size_t n;
    while (ok && (n = web_some(web, piece, sizeof piece))) {
        if (v->into && web->code == 200) {
            if (fwrite(piece, 1, n, v->into) != n) { service_disconnect(s, v); ok = service_fail(r, BQL_ERROR, "", "The file could not be written to the end. Is the disk full?"); }
            EVP_DigestUpdate(v->sum, piece, n);
            v->poured += n;
            s->seen_bytes = v->poured;
            continue;
        }
        if (reply->len + n > (size_t)v->about->most << 20) {
            char why[200];
            service_disconnect(s, v);
            snprintf(why, sizeof why, "@ sent an answer larger than %u MB. %s", v->about->most, v->about->smaller);
            ok = service_say(v, r, BQL_ERROR, "", why);
        } else web_push(reply, piece, n);
    }
    if (ok) {
        if (!web->keep || web->broken) service_disconnect(s, v);
        if (!force && !v->held && service_stopped(s)) ok = left(s, v, read, r);
    }
    pthread_mutex_lock(&s->lock);
    v->forcing = false;
    pthread_mutex_unlock(&s->lock);
    return ok;
}

void service_cancel(Service *v) { if (!v->forcing && !v->held) wire_stop(&v->web.wire); }

void service_cut(Service *v) {
    wire_stop(&v->web.wire);
    tunnel_dead(v->web.wire.tunnel);
}
