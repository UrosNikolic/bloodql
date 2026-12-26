// The ways to a server that is not reached directly. SSH goes through the system's own ssh, so keys, agents, jump hosts and
// ~/.ssh/config all work.
// Sessions of one connection share a tunnel.
#include "asking.h"
#include "begin.h"
#include "engine.h"
#include "process.h"
#include "relay.h"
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
    // A proxy has no program.
    Relay *relay;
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
    if (t->relay) relay_close(t->relay); else end_program(&t->ssh);
    secret_wipe(t->key);
    free(t->why);
    free(t);
}

bool ssh_leaving(Session *s) {
    pthread_mutex_lock(&s->lock);
    bool yes = s->closing || s->cancelled;
    pthread_mutex_unlock(&s->lock);
    return yes;
}

static void fail(Session *s, Result *r, const char *why) {
    result_fail(r, BQL_LOST, why);
    free(r->code);
    r->code = copy_text(*s->ssh ? "ssh" : "proxy");
}

bool tunnel_wanted(const Session *s) { return *s->ssh || s->proxy || s->proxy_command; }

// The last line with something in it, which is where most programs say what went wrong.
static const char *last_said(char *said) {
    size_t end = strlen(said);
    while (end && (unsigned char)said[end - 1] <= ' ') end--;
    said[end] = 0;
    while (end && said[end - 1] != '\n') end--;
    return said + end;
}

// Runs the program of a person that makes a tunnel, and waits until something answers on the port that it was told.
static Program run_command(Session *s, const char *command, const char *host, const char *port, int local, bool *ready, bool *left, char *why, size_t room) {
    char line[4000], number[8];
    size_t n = 0;
    snprintf(number, sizeof number, "%d", local);
    const struct { const char *word, *text; } words[] = { { "{port}", number }, { "{host}", host }, { "{server_port}", port } };
    for (const char *p = command; *p && n + 1 < sizeof line; ) {
        size_t k = 0;
        while (k < 3 && strncmp(p, words[k].word, strlen(words[k].word))) k++;
        if (k == 3) { line[n++] = *p++; continue; }
        // What a server is called can come from a link, so the shell only ever sees it as a name.
        if (strspn(words[k].text, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.:_-") < strlen(words[k].text)) {
            snprintf(why, room, "The host has letters in it that cannot go into a command.");
            return (Program){ -1, -1, -1, -1, true };
        }
        n += (size_t)snprintf(line + n, sizeof line - n, "%s", words[k].text);
        if (n >= sizeof line) n = sizeof line - 1;
        p += strlen(words[k].word);
    }
    line[n] = 0;
    Program run = start_line(line);
    char said[1500] = "";
    size_t len = 0;
    bool gone = run.pid < 0, talks = !gone;
    // Some of them open a browser first, where the person signs in.
    for (int tries = 0; !gone && !*ready && !*left && tries < 4800; tries++) {
        struct pollfd p = { .fd = talks ? run.errors : -1, .events = POLLIN };
        if (poll(&p, 1, 25) > 0) {
            ssize_t got = read(run.errors, said + len, sizeof said - 1 - len);
            if (got <= 0) talks = false;
            else { len += (size_t)got; said[len] = 0; if (len > sizeof said - 200) { memmove(said, said + 700, len - 699); len -= 700; } }
        }
        *left = ssh_leaving(s);
        *ready = answers(local);
        siginfo_t over = { 0 };
        // Looks without collecting it, so its number stays its own until it is ended.
        gone = !*ready && waitid(P_PID, (id_t)run.pid, &over, WEXITED | WNOHANG | WNOWAIT) == 0 && over.si_pid == run.pid;
    }
    if (!*ready) {
        const char *last = last_said(said);
        snprintf(why, room, "The proxy command %s. %s", gone ? "ended before the tunnel was there" : "made no tunnel within two minutes", *last ? last : gone ? "It says nothing about why." : "It has to listen on the port that {port} stands for.");
    }
    return run;
}

// What ssh said, as something a person can use.
void ssh_explain(char *out, size_t cap, const char *said, const Asking *a) {
    if (asking_refused(a)) snprintf(out, cap, "SSH was not signed in.");
    else if (asking_unanswered(a)) snprintf(out, cap, "SSH wants a password or a code. Open this connection in the BloodQL window and type it there.");
    else if (strstr(said, "IDENTIFICATION HAS CHANGED")) snprintf(out, cap, "The SSH server shows another key than before. Somebody may be in between, or the server was set up again. If it was, run ssh-keygen -R with its name in a terminal and connect once more.");
    else {
        // With a jump server every ssh on the way adds that it was closed by UNKNOWN, which helps nobody.
        char kept[1024] = { 0 };
        size_t len = 0;
        for (const char *line = said; *line;) {
            size_t n = strcspn(line, "\n");
            if (strncmp(line, "Connection closed by UNKNOWN", 28) && len + n + 2 < sizeof kept) {
                if (len) kept[len++] = '\n';
                memcpy(kept + len, line, n);
                len += n;
            }
            line += n;
            if (*line) line++;
        }
        kept[len] = 0;
        snprintf(out, cap, "SSH could not connect. %s", len ? kept : *said ? "A server on the way closed the connection." : "It did not answer in time, or ssh is not installed.");
    }
}

bool ssh_place(const char *ssh, char *where, size_t room, char *port, size_t port_room) {
    snprintf(where, room, "%s", ssh);
    *port = 0;
    char *colon = strrchr(where, ':');
    if (colon && strspn(colon + 1, "0123456789") == strlen(colon + 1) && colon[1] && strlen(colon + 1) < port_room) {
        strcpy(port, colon + 1);
        *colon = 0;
    }
    // Something starting with a dash would be read by ssh as an option.
    return where[0] && where[0] != '-';
}

bool ssh_more(const Session *s, SshMore *more, char *why, size_t cap) {
    *more = (SshMore){ 0 };
    size_t n = 0;
    // ssh puts these into a command of its own, so only what a server can be called gets there.
    bool good = true, begins = true;
    for (const char *p = s->ssh_jump ? s->ssh_jump : ""; *p && good; p++) {
        if (*p == ' ') continue;
        good = n + 1 < sizeof more->jump && strchr("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.:_-@[],", *p) && !(begins && strchr("-,@:", *p));
        begins = *p == ',' || *p == '@';
        if (good) more->jump[n++] = *p;
    }
    if (!good || (n && begins)) { snprintf(why, cap, "The jump servers of SSH are not written as user@host, with commas between."); return false; }
    if (!s->ssh_agent) return true;
    const char *from = s->ssh_agent;
    // ssh reads quotes, and signs of its own, in a path.
    if (*from != '/' || strpbrk(from, "\"\\%$\n") || strlen(from) > 200) { snprintf(why, cap, "The agent socket of SSH has to be a whole path, without quotes, %% or $."); return false; }
    snprintf(more->agent, sizeof more->agent, "IdentityAgent=\"%s\"", from);
    return true;
}

// The server is `user@host`, `user@host:port` or a name from ~/.ssh/config, and its key an optional file.
Tunnel *tunnel_open(Session *s, const char *host, const char *port, Result *r) {
    const char *ssh = s->ssh, *key = s->ssh_key, *command = *ssh ? NULL : s->proxy_command, *proxy = *ssh || command ? NULL : s->proxy;
    char name[7600];
    // Another password is another way, or a wrong one would seem right while somebody is connected with the right one.
    char *password = proxy ? secret_of(s, s->proxy_password, "#proxy") : copy_text("");
    if (proxy && *host == '/') {
        result_fail(r, BQL_LOST, "A socket on another computer can only be reached through SSH, not through a proxy.");
        secret_wipe(password);
        return NULL;
    }
    snprintf(name, sizeof name, "%s|%s|%.600s|%.300s|%s|%s|%s|%s|%.300s", ssh, key, s->ssh_jump ? s->ssh_jump : "", s->ssh_agent ? s->ssh_agent : "", host, port, proxy ? proxy : "", command ? command : "", password);
    pthread_mutex_lock(&lock);
    for (Tunnel *t = tunnels; t; ) {
        // Once collected its number is free for another program, so it is forgotten at once.
        if (t->state == OPEN && !strcmp(t->key, name) && t->ssh.pid > 0 && waitpid(t->ssh.pid, NULL, WNOHANG) != 0) {
            if (t->ssh.group) kill(-t->ssh.pid, SIGTERM);
            t->ssh.pid = -1;
        }
        if (strcmp(t->key, name) || t->state > OPEN || (t->state == OPEN && !t->relay && t->ssh.pid < 0)) { t = t->next; continue; }
        t->users++;
        // Two sessions that start together make one tunnel, and the person is asked once.
        while (t->state == OPENING) pthread_cond_wait(&changed, &lock);
        if (t->state == OPEN) { pthread_mutex_unlock(&lock); secret_wipe(password); return t; }
        bool again = t->state == GIVEN_UP;
        if (!again) fail(s, r, t->why);
        leave(t);
        if (!again) { pthread_mutex_unlock(&lock); secret_wipe(password); return NULL; }
        t = tunnels;
    }
    char where[600], forward[700], ssh_port[8], wrong[200];
    SshMore more = { 0 };
    bool named = ssh_place(ssh, where, sizeof where, ssh_port, sizeof ssh_port);
    if (!proxy && !command && (!named || host[0] == '-')) {
        pthread_mutex_unlock(&lock);
        secret_wipe(password);
        result_fail(r, BQL_LOST, "The SSH server is not written as user@host.");
        return NULL;
    }
    if (!proxy && !command && !ssh_more(s, &more, wrong, sizeof wrong)) {
        pthread_mutex_unlock(&lock);
        secret_wipe(password);
        fail(s, r, wrong);
        return NULL;
    }
    Tunnel *t = calloc(1, sizeof *t);
    if (!t) abort();
    t->key = copy_text(name);
    t->ssh = (Program){ -1, -1, -1, -1, false };
    t->users = 1;
    t->next = tunnels;
    tunnels = t;
    pthread_mutex_unlock(&lock);

    if (!proxy) { secret_wipe(password); password = NULL; }
    if (proxy || command) {
        char why[1700] = "";
        bool ready = false, left = false;
        int at = 0;
        Relay *relay = NULL;
        Program run = { -1, -1, -1, -1, false };
        if (proxy) {
            relay = relay_open(proxy, password, host, port, &at, why, sizeof why);
            ready = relay != NULL;
            left = ssh_leaving(s);
            secret_wipe(password);
        } else {
            at = free_port();
            run = run_command(s, command, host, port, at, &ready, &left, why, sizeof why);
            if (ready) hush_program(&run);
        }
        pthread_mutex_lock(&lock);
        t->ssh = run;
        t->relay = relay;
        t->port = at;
        t->state = ready ? OPEN : left ? GIVEN_UP : FAILED;
        if (!ready) t->why = copy_text(why);
        pthread_cond_broadcast(&changed);
        if (!ready) { leave(t); fail(s, r, why); t = NULL; }
        pthread_mutex_unlock(&lock);
        return t;
    }
    char way[900], secret[300] = "";
    snprintf(way, sizeof way, "%s|%s", ssh, key);
    if (*s->secret) snprintf(secret, sizeof secret, "%.280s#ssh", s->secret);
    Asking *ask = asking_open(s->window, ssh, way, secret, s->ssh_agent, *more.jump);
    int local = free_port();
    // A socket on the far side has a path and no port. The parts of an IPv6 address would be taken for the port.
    if (*host == '/') snprintf(forward, sizeof forward, "127.0.0.1:%d:%s", local, host);
    else if (strchr(host, ':') && *host != '[') snprintf(forward, sizeof forward, "127.0.0.1:%d:[%s]:%s", local, host, port);
    else snprintf(forward, sizeof forward, "127.0.0.1:%d:%s:%s", local, host, port);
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
    if (*more.jump) { args[n++] = "-J"; args[n++] = more.jump; }
    if (*more.agent) { args[n++] = "-o"; args[n++] = more.agent; }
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
        left = ssh_leaving(s);
        ready = !gone && answers(local);
    }
    char why[1700];
    ssh_explain(why, sizeof why, said, ask);
    if (ready) asking_worked(ask);
    asking_close(ask);
    // What ssh says from here on must not fill its pipe, since it would stop then.
    if (ready) hush_program(&run);
    pthread_mutex_lock(&lock);
    t->ssh = run;
    t->port = local;
    t->state = ready ? OPEN : left ? GIVEN_UP : FAILED;
    if (!ready) t->why = copy_text(why);
    pthread_cond_broadcast(&changed);
    if (!ready) { leave(t); fail(s, r, why); t = NULL; }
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

void tunnel_dead(Tunnel *t) {
    if (!t) return;
    pthread_mutex_lock(&lock);
    if (t->state == OPEN) {
        t->state = FAILED;
        // Others who use it wait for nothing as well. Its own user collects it.
        if (!t->relay && t->ssh.pid > 0) kill(t->ssh.group ? -t->ssh.pid : t->ssh.pid, SIGKILL);
    }
    pthread_mutex_unlock(&lock);
}
