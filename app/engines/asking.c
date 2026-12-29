// ssh starts this same program to ask something (SSH_ASKPASS). That one hands the question over through a socket which only
// this person can reach, and the window shows it. So nothing is ever typed into a terminal, and no password is in an argument.
#include "asking.h"
#include "engine.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

extern char **environ;
int64_t bql_program(uint8_t *out, size_t cap);
bool keyring_save(const char *id, const char *password);

enum { MOST_ASKED = 4000, MOST_ANSWERED = 4000 };

struct Asking {
    struct Asking *next;
    uint64_t id;
    // The window whose connection asks.
    uint32_t window;
    char *server, *name, *secret;
    char folder[80], path[96];
    int door, line;
    char **env;
    // What is being asked now, and what came back for it.
    char prompt[MOST_ASKED + 1];
    char *answer;
    bool open, answered, again, unanswered, refused;
    // The one that was tried without asking, and what a person typed last.
    bool tried;
    char *typed;
    char last[MOST_ASKED + 1];
    // More than one server may ask, so what was typed belongs to none for sure.
    bool several;
    // It waits for a page in the browser, whose address is what is asked. `stop` ends the waiting when the person gives up.
    bool page;
    void (*stop)(void *stops);
    void *stops;
};

typedef struct Known { struct Known *next; char *name, *text; } Known;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static Asking *all;
static Known *known;
static uint64_t next_id = 1;
// Only a window can show a question.
static bool window;

static void wipe(char *text) {
    if (!text) return;
    for (volatile char *p = text; *p; p++) *p = 0;
    free(text);
}

static void fill(struct sockaddr_un *a, const char *path) {
    memset(a, 0, sizeof *a);
    a->sun_family = AF_UNIX;
    snprintf(a->sun_path, sizeof a->sun_path, "%s", path);
}

static bool send_all(int fd, const char *data, size_t len) {
    while (len) {
        ssize_t n = write(fd, data, len);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        data += n;
        len -= (size_t)n;
    }
    return true;
}

// Reads until the other side is done. Returns how much there was.
static size_t read_all(int fd, char *out, size_t cap) {
    size_t len = 0;
    while (len < cap) {
        ssize_t n = read(fd, out + len, cap - len);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        len += (size_t)n;
    }
    out[len] = 0;
    return len;
}

// This program was started by ssh. It asks, prints the answer and ends before anything else begins.
__attribute__((constructor)) static void pass_on(int argc, char **argv, char **env) {
    (void)env;
    const char *path = getenv("BLOODQL_ASKS");
    if (!path || !*path) return;
    static char answer[MOST_ANSWERED + 2];
    struct sockaddr_un a;
    fill(&a, path);
    const char *prompt = argc > 1 ? argv[1] : "";
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0 || connect(fd, (struct sockaddr *)&a, sizeof a) != 0 || !send_all(fd, prompt, strnlen(prompt, MOST_ASKED))) _exit(1);
    shutdown(fd, SHUT_WR);
    size_t n = read_all(fd, answer, MOST_ANSWERED + 1);
    // The first letter says whether there is an answer, since an empty one is allowed.
    if (n < 1 || answer[0] != '1') _exit(1);
    answer[n] = '\n';
    _exit(send_all(1, answer + 1, n) ? 0 : 1);
}

Asking *asking_open(uint32_t window, const char *server, const char *name, const char *secret, const char *agent, bool several) {
    Asking *a = calloc(1, sizeof *a);
    if (!a) abort();
    a->window = window;
    a->several = several;
    a->door = a->line = -1;
    a->server = copy_text(server);
    a->name = copy_text(name);
    a->secret = copy_text(secret);
    const char *base = getenv("XDG_RUNTIME_DIR");
    // The path of a socket may only have about a hundred letters.
    if (!base || !*base || strlen(base) > 60) base = getenv("TMPDIR");
    if (!base || !*base || strlen(base) > 60) base = "/tmp";
    snprintf(a->folder, sizeof a->folder, "%s/bloodql-XXXXXX", base);
    if (!mkdtemp(a->folder)) a->folder[0] = 0;
    else {
        snprintf(a->path, sizeof a->path, "%s/ask", a->folder);
        struct sockaddr_un at;
        fill(&at, a->path);
        a->door = socket(AF_UNIX, SOCK_STREAM, 0);
        if (a->door >= 0) {
            fcntl(a->door, F_SETFD, FD_CLOEXEC);
            fcntl(a->door, F_SETFL, O_NONBLOCK);
            if (bind(a->door, (struct sockaddr *)&at, sizeof at) != 0 || listen(a->door, 4) != 0) { close(a->door); a->door = -1; }
        }
    }
    size_t n = 0;
    while (environ[n]) n++;
    a->env = calloc(n + 7, sizeof *a->env);
    if (!a->env) abort();
    size_t k = 0;
    bool display = false;
    for (size_t i = 0; i < n; i++) {
        if (!strncmp(environ[i], "SSH_ASKPASS", 11) || !strncmp(environ[i], "BLOODQL_ASKS=", 13)) continue;
        if (agent && !strncmp(environ[i], "SSH_AUTH_SOCK=", 14)) continue;
        if (!strncmp(environ[i], "DISPLAY=", 8)) display = true;
        a->env[k++] = copy_text(environ[i]);
    }
    char text[4200], own[4096];
    // An ssh that this one starts for a server on the way only learns of the agent from here.
    if (agent) { snprintf(text, sizeof text, "SSH_AUTH_SOCK=%s", agent); a->env[k++] = copy_text(text); }
    int64_t wide = bql_program((uint8_t *)own, sizeof own - 1);
    if (a->door >= 0 && wide > 0 && wide < (int64_t)sizeof own) {
        own[wide] = 0;
        snprintf(text, sizeof text, "SSH_ASKPASS=%s", own);
        a->env[k++] = copy_text(text);
        a->env[k++] = copy_text("SSH_ASKPASS_REQUIRE=force");
        snprintf(text, sizeof text, "BLOODQL_ASKS=%s", a->path);
        a->env[k++] = copy_text(text);
        // Older versions only ask this way when there is a display, whatever its name.
        if (!display) a->env[k++] = copy_text("DISPLAY=:0");
    }
    pthread_mutex_lock(&lock);
    a->id = next_id++;
    a->next = all;
    all = a;
    pthread_mutex_unlock(&lock);
    return a;
}

Asking *asking_page(uint32_t for_window, const char *server, const char *url, void (*stop)(void *stops), void *stops) {
    Asking *a = calloc(1, sizeof *a);
    if (!a) abort();
    a->window = for_window;
    a->door = a->line = -1;
    a->server = copy_text(server);
    a->page = true;
    a->stop = stop;
    a->stops = stops;
    snprintf(a->prompt, sizeof a->prompt, "%s", url);
    pthread_mutex_lock(&lock);
    a->id = next_id++;
    a->open = window;
    a->unanswered = !window;
    a->next = all;
    all = a;
    pthread_mutex_unlock(&lock);
    if (a->open) session_wake();
    return a;
}

char *const *asking_env(Asking *a) { return a->env; }

static bool has(const char *text, const char *word) {
    size_t n = strlen(word);
    for (; *text; text++) if (!strncasecmp(text, word, n)) return true;
    return false;
}

// Something that stays the same and may be kept. A code from a phone does not, nor does a yes.
static bool lasts(const char *prompt) {
    return (has(prompt, "password") || has(prompt, "passphrase")) && !has(prompt, "one-time") && !has(prompt, "one time") && !has(prompt, "otp") && !has(prompt, "verification") && !has(prompt, "new password");
}

static bool is_choice(const char *prompt) { return has(prompt, "(yes/no"); }

// What was typed earlier for the same server, or null. The caller frees it.
static char *remembered(const Asking *a) {
    for (Known *k = known; k; k = k->next) if (!strcmp(k->name, a->name)) return copy_text(k->text);
    return NULL;
}

static void reply(Asking *a, const char *text) {
    if (a->line < 0) return;
    if (text) { send_all(a->line, "1", 1); send_all(a->line, text, strlen(text)); }
    else send_all(a->line, "0", 1);
    close(a->line);
    a->line = -1;
}

bool asking_step(Asking *a) {
    if (a->door < 0) return false;
    if (a->line < 0) {
        int fd = accept(a->door, NULL, NULL);
        if (fd < 0) return false;
        fcntl(fd, F_SETFD, FD_CLOEXEC);
        fcntl(fd, F_SETFL, 0);
        struct timeval t = { 2, 0 };
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t);
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &t, sizeof t);
        char prompt[MOST_ASKED + 1];
        read_all(fd, prompt, MOST_ASKED);
        a->line = fd;
        if (lasts(prompt) && !a->tried && !a->several) {
            a->tried = true;
            pthread_mutex_lock(&lock);
            char *kept = remembered(a);
            pthread_mutex_unlock(&lock);
            if (!kept && *a->secret) kept = keyring_read(a->secret);
            if (kept) {
                snprintf(a->last, sizeof a->last, "%s", prompt);
                reply(a, kept);
                wipe(kept);
                return false;
            }
        }
        pthread_mutex_lock(&lock);
        bool shown = window;
        snprintf(a->prompt, sizeof a->prompt, "%s", prompt);
        a->again = !strcmp(a->last, prompt);
        snprintf(a->last, sizeof a->last, "%s", prompt);
        a->open = shown;
        a->answered = false;
        pthread_mutex_unlock(&lock);
        if (!shown) { a->unanswered = true; reply(a, NULL); return false; }
        session_wake();
        return true;
    }
    // ssh went away while the person was still thinking.
    struct pollfd p = { .fd = a->line, .events = 0 };
    bool gone = poll(&p, 1, 0) > 0 && (p.revents & (POLLHUP | POLLERR));
    pthread_mutex_lock(&lock);
    bool ready = a->answered;
    char *text = a->answer;
    if (ready || gone) { a->open = a->answered = false; a->answer = NULL; }
    pthread_mutex_unlock(&lock);
    if (!ready && !gone) return true;
    if (gone && !ready) { close(a->line); a->line = -1; session_wake(); return false; }
    if (!text) a->refused = true;
    else if (lasts(a->prompt)) { wipe(a->typed); a->typed = copy_text(text); }
    reply(a, text);
    wipe(text);
    return false;
}

bool asking_unanswered(const Asking *a) { return a->unanswered; }
bool asking_refused(const Asking *a) {
    pthread_mutex_lock(&lock);
    bool yes = a->refused;
    pthread_mutex_unlock(&lock);
    return yes;
}

static void *keep(void *arg) {
    char **both = arg;
    keyring_save(both[0], both[1]);
    free(both[0]);
    wipe(both[1]);
    free(both);
    return NULL;
}

void asking_worked(Asking *a) {
    if (!a->typed || a->several) return;
    pthread_mutex_lock(&lock);
    Known *k = known;
    while (k && strcmp(k->name, a->name)) k = k->next;
    if (!k) {
        k = calloc(1, sizeof *k);
        if (!k) abort();
        k->name = copy_text(a->name);
        k->next = known;
        known = k;
    } else wipe(k->text);
    k->text = copy_text(a->typed);
    pthread_mutex_unlock(&lock);
    if (!*a->secret) return;
    // The keyring may want to be unlocked first, and the database should not wait for that.
    char **both = calloc(2, sizeof *both);
    if (!both) abort();
    both[0] = copy_text(a->secret);
    both[1] = copy_text(a->typed);
    pthread_t thread;
    if (pthread_create(&thread, NULL, keep, both) == 0) pthread_detach(thread); else keep(both);
}

void asking_close(Asking *a) {
    if (!a) return;
    pthread_mutex_lock(&lock);
    for (Asking **at = &all; *at; at = &(*at)->next) if (*at == a) { *at = a->next; break; }
    bool open = a->open;
    pthread_mutex_unlock(&lock);
    if (a->line >= 0) close(a->line);
    if (a->door >= 0) close(a->door);
    if (a->path[0]) unlink(a->path);
    if (a->folder[0]) rmdir(a->folder);
    for (size_t i = 0; a->env && a->env[i]; i++) free(a->env[i]);
    free(a->env);
    free(a->server);
    free(a->name);
    free(a->secret);
    wipe(a->answer);
    wipe(a->typed);
    free(a);
    if (open) session_wake();
}

// A window is there from now on that shows what is asked.
void bql_shows_questions(void) {
    pthread_mutex_lock(&lock);
    window = true;
    pthread_mutex_unlock(&lock);
}

// The question of this window that waits longest, as its number, what kind it is (secret, code, choice or page), whether the last answer was
// wrong, the server and then the question itself, each on a line. Returns how long that is, and 0 when nothing waits.
int64_t bql_question(uint8_t *out, size_t cap) {
    uint32_t mine = window_at_work();
    char text[MOST_ASKED + 1200];
    int n = 0;
    pthread_mutex_lock(&lock);
    Asking *first = NULL;
    for (Asking *a = all; a; a = a->next) if (a->window == mine && a->open && !a->answered && (!first || a->id < first->id)) first = a;
    if (first) {
        const char *kind = first->page ? "page" : is_choice(first->prompt) ? "choice" : lasts(first->prompt) ? "secret" : "code";
        n = snprintf(text, sizeof text, "%llu\n%s\n%s\n%.900s\n%s", (unsigned long long)first->id, kind, first->again ? "again" : "", first->server, first->prompt);
    }
    pthread_mutex_unlock(&lock);
    if (n < 0) return 0;
    size_t len = (size_t)n < sizeof text ? (size_t)n : sizeof text - 1;
    if (len <= cap) memcpy(out, text, len);
    return (int64_t)len;
}

// What the person says to it. With `ok` 0 they do not want to.
void bql_answer(uint64_t id, uint32_t ok, const uint8_t *text, size_t len) {
    pthread_mutex_lock(&lock);
    for (Asking *a = all; a; a = a->next) {
        if (a->id != id || !a->open || a->answered) continue;
        if (a->page) {
            // Only giving up is an answer to a page.
            if (ok) continue;
            a->refused = true;
            a->open = false;
            a->stop(a->stops);
            continue;
        }
        if (len > MOST_ANSWERED) len = MOST_ANSWERED;
        a->answer = NULL;
        if (ok) {
            a->answer = calloc(1, len + 1);
            if (!a->answer) abort();
            if (len) memcpy(a->answer, text, len);
        }
        a->answered = true;
    }
    pthread_mutex_unlock(&lock);
}
