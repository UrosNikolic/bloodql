// SSH tunnels through the system's own ssh, so keys, agents, jump hosts and ~/.ssh/config all work.
// Sessions of one connection share a tunnel.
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
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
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

static void end(struct Tunnel *t) {
    end_program(&t->ssh);
    free(t->key);
    free(t);
}

// `ssh` is `user@host`, `user@host:port` or a name from ~/.ssh/config, and `key` an optional file.
Tunnel *tunnel_open(const char *ssh, const char *key, const char *host, const char *port, Result *r) {
    char name[1024];
    snprintf(name, sizeof name, "%s|%s|%s|%s", ssh, key, host, port);
    pthread_mutex_lock(&lock);
    for (Tunnel *t = tunnels; t; t = t->next) {
        if (strcmp(t->key, name) != 0 || t->ssh.pid < 0) continue;
        // Once collected its number is free for another program, so it is forgotten at once.
        if (waitpid(t->ssh.pid, NULL, WNOHANG) != 0) t->ssh.pid = -1;
        else {
            t->users++;
            pthread_mutex_unlock(&lock);
            return t;
        }
    }
    // Held while connecting, so two sessions that start together make one tunnel.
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
    int local = free_port();
    snprintf(forward, sizeof forward, "127.0.0.1:%d:%s:%s", local, host, port);
    const char *args[24];
    int n = 0;
    args[n++] = "ssh";
    args[n++] = "-N";
    args[n++] = "-T";
    args[n++] = "-o"; args[n++] = "BatchMode=yes";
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
    Tunnel *t = calloc(1, sizeof *t);
    if (!t) abort();
    t->key = copy_text(name);
    t->port = local;
    t->ssh = start_program(args);
    char said[1500] = "";
    size_t len = 0;
    bool ready = false, gone = t->ssh.pid < 0;
    for (int tries = 0; !gone && !ready && tries < 600; tries++) {
        struct pollfd p = { .fd = t->ssh.errors, .events = POLLIN };
        if (poll(&p, 1, 25) > 0) {
            ssize_t got = read(t->ssh.errors, said + len, sizeof said - 1 - len);
            if (got <= 0) gone = true;
            else { len += (size_t)got; said[len] = 0; if (len > sizeof said - 200) len = 0; }
        }
        ready = !gone && answers(local);
    }
    if (!ready) {
        end(t);
        pthread_mutex_unlock(&lock);
        char text[1700];
        snprintf(text, sizeof text, "SSH could not connect. %s", len ? said : "It did not answer in time, or ssh is not installed.");
        result_fail(r, BQL_LOST, text);
        free(r->code);
        r->code = copy_text("ssh");
        return NULL;
    }
    // Nothing reads what ssh says from here on, and a full pipe must not stop it.
    fcntl(t->ssh.errors, F_SETFL, O_NONBLOCK);
    t->users = 1;
    t->next = tunnels;
    tunnels = t;
    pthread_mutex_unlock(&lock);
    return t;
}

int tunnel_port(const Tunnel *t) { return t->port; }

void tunnel_close(Tunnel *t) {
    if (!t) return;
    pthread_mutex_lock(&lock);
    if (--t->users == 0) {
        for (Tunnel **at = &tunnels; *at; at = &(*at)->next) {
            if (*at == t) { *at = t->next; break; }
        }
        end(t);
    }
    pthread_mutex_unlock(&lock);
}
