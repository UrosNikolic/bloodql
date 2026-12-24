// SSH tunnels through the system's own ssh, so keys, agents, jump hosts and ~/.ssh/config all work.
// Sessions of one connection share a tunnel.
#include "asking.h"
#include "engine.h"
#include "process.h"
#include "tunnel.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

struct Tunnel {
    struct Tunnel *next;
    char *key;
    Program ssh;
    int port;
    uint32_t users;
    enum { OPENING, OPEN, FAILED, GIVEN_UP } state;
    // Why it could not open, for everybody who waited for it.
    char *why;
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static struct Tunnel *tunnels;

static int free_port(void) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    socklen_t n = sizeof a;
    int port = 0;
    if (bind(fd, (struct sockaddr *)&a, sizeof a) == 0 && getsockname(fd, (struct sockaddr *)&a, &n) == 0) port = ntohs(a.sin_port);
    close(fd);
    return port;
}

static bool answers(int port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t)port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    bool ok = connect(fd, (struct sockaddr *)&a, sizeof a) == 0;
    close(fd);
    return ok;
}

// Takes one user away. The last one ends it. The lock is held.
static void leave(Tunnel *t) {
    if (--t->users) return;
    for (Tunnel **at = &tunnels; *at; at = &(*at)->next) if (*at == t) { *at = t->next; break; }
    end_program(&t->ssh);
    free(t->key);
    free(t->why);
    free(t);
}

static bool leaving(Session *s) {
    pthread_mutex_lock(&s->lock);
    bool yes = s->closing || s->cancelled;
    pthread_mutex_unlock(&s->lock);
    return yes;
}

static void fail(Result *r, const char *why) {
    result_fail(r, BQL_LOST, why);
    free(r->code);
    r->code = copy_text("ssh");
}

// What ssh said, as something a person can use.
static void explain(char *out, size_t cap, const char *said, const Asking *a) {
    if (asking_refused(a)) snprintf(out, cap, "SSH was not signed in.");
    else if (asking_unanswered(a)) snprintf(out, cap, "SSH wants a password or a code. Open this connection in the BloodQL window and type it there.");
    else if (strstr(said, "IDENTIFICATION HAS CHANGED")) snprintf(out, cap, "The SSH server shows another key than before. Somebody may be in between, or the server was set up again. If it was, run ssh-keygen -R with its name in a terminal and connect once more.");
    else snprintf(out, cap, "SSH could not connect. %s", *said ? said : "It did not answer in time, or ssh is not installed.");
}

// The server is `user@host`, `user@host:port` or a name from ~/.ssh/config, and its key an optional file.
Tunnel *tunnel_open(Session *s, const char *host, const char *port, Result *r) {
    const char *ssh = s->ssh, *key = s->ssh_key;
    char name[1024];
    snprintf(name, sizeof name, "%s|%s|%s|%s", ssh, key, host, port);
    pthread_mutex_lock(&lock);
    for (Tunnel *t = tunnels; t; ) {
        // Once collected its number is free for another program, so it is forgotten at once.
        if (t->state == OPEN && !strcmp(t->key, name) && t->ssh.pid > 0 && waitpid(t->ssh.pid, NULL, WNOHANG) != 0) t->ssh.pid = -1;
        if (strcmp(t->key, name) || t->state > OPEN || (t->state == OPEN && t->ssh.pid < 0)) { t = t->next; continue; }
        t->users++;
        // Two sessions that start together make one tunnel, and the person is asked once.
        while (t->state == OPENING) pthread_cond_wait(&changed, &lock);
        if (t->state == OPEN) { pthread_mutex_unlock(&lock); return t; }
        bool again = t->state == GIVEN_UP;
        if (!again) fail(r, t->why);
        leave(t);
        if (!again) { pthread_mutex_unlock(&lock); return NULL; }
        t = tunnels;
    }
    char where[600], forward[700], ssh_port[8] = "";
    snprintf(where, sizeof where, "%s", ssh);
    char *colon = strrchr(where, ':');
    if (colon && strspn(colon + 1, "0123456789") == strlen(colon + 1) && colon[1] && strlen(colon + 1) < sizeof ssh_port) {
        strcpy(ssh_port, colon + 1);
        *colon = 0;
    }
    // Something starting with a dash would be read by ssh as an option.
    if (where[0] == '-' || host[0] == '-' || !where[0]) {
        pthread_mutex_unlock(&lock);
        result_fail(r, BQL_LOST, "The SSH server is not written as user@host.");
        return NULL;
    }
    Tunnel *t = calloc(1, sizeof *t);
    if (!t) abort();
    t->key = copy_text(name);
    t->ssh = (Program){ -1, -1, -1, -1 };
    t->users = 1;
    t->next = tunnels;
    tunnels = t;
    pthread_mutex_unlock(&lock);

    char way[900], secret[300] = "";
    snprintf(way, sizeof way, "%s|%s", ssh, key);
    if (*s->secret) snprintf(secret, sizeof secret, "%.280s#ssh", s->secret);
    Asking *ask = asking_open(ssh, way, secret);
    int local = free_port();
    snprintf(forward, sizeof forward, "127.0.0.1:%d:%s:%s", local, host, port);
    const char *args[24];
    int n = 0;
    args[n++] = "ssh";
    args[n++] = "-N";
    args[n++] = "-T";
    args[n++] = "-o"; args[n++] = "ExitOnForwardFailure=yes";
    args[n++] = "-o"; args[n++] = "ConnectTimeout=10";
    args[n++] = "-o"; args[n++] = "ServerAliveInterval=15";
    if (*key) { args[n++] = "-i"; args[n++] = key; }
    if (*ssh_port) { args[n++] = "-p"; args[n++] = ssh_port; }
    args[n++] = "-L"; args[n++] = forward;
    // Never let a host that begins with a dash become an option.
    args[n++] = "--";
    args[n++] = where;
    args[n] = NULL;
    Program run = start_tool(args, asking_env(ask), NULL, -1);
    char said[1500] = "";
    size_t len = 0;
    bool ready = false, gone = run.pid < 0, left = false;
    // The time a person needs to answer does not count.
    for (int tries = 0; !gone && !ready && !left && tries < 600; tries++) {
        struct pollfd p = { .fd = run.errors, .events = POLLIN };
        if (poll(&p, 1, 25) > 0) {
            ssize_t got = read(run.errors, said + len, sizeof said - 1 - len);
            if (got <= 0) gone = true;
            else { len += (size_t)got; said[len] = 0; if (len > sizeof said - 200) len = 0; }
        }
        if (asking_step(ask)) tries = 0;
        left = leaving(s);
        ready = !gone && answers(local);
    }
    char why[1700];
    explain(why, sizeof why, said, ask);
    if (ready) asking_worked(ask);
    asking_close(ask);
    // Nothing reads what ssh says from here on, and a full pipe must not stop it.
    if (ready) fcntl(run.errors, F_SETFL, O_NONBLOCK);
    pthread_mutex_lock(&lock);
    t->ssh = run;
    t->port = local;
    t->state = ready ? OPEN : left ? GIVEN_UP : FAILED;
    if (!ready) t->why = copy_text(why);
    pthread_cond_broadcast(&changed);
    if (!ready) { leave(t); fail(r, why); t = NULL; }
    pthread_mutex_unlock(&lock);
    return t;
}

int tunnel_port(const Tunnel *t) { return t->port; }

void tunnel_close(Tunnel *t) {
    if (!t) return;
    pthread_mutex_lock(&lock);
    leave(t);
    pthread_mutex_unlock(&lock);
}
