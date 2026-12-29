// What ssh wants to know from a person, such as a password, a passphrase, a one-time code or whether to trust a server.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct Asking Asking;

// A place where ssh can ask, for one attempt to connect. `server` is shown to the person, `name` finds what was typed
// earlier while this program runs, and `secret` is where the keyring has it, or empty. `agent` is the socket of an SSH agent,
// or null for the usual one. With `several` servers on the way nothing typed is kept, since the first one that asks could get
// the password of another.
Asking *asking_open(uint32_t window, const char *server, const char *name, const char *secret, const char *agent, bool several);
// Shows that somebody has to sign in on a page in the browser, until it is closed. `stop` is called, from another thread, when
// the person gives up. Where no window is there to show it, it is unanswered from the start.
Asking *asking_page(uint32_t window, const char *server, const char *url, void (*stop)(void *stops), void *stops);
// The environment for ssh, which belongs to `a`.
char *const *asking_env(Asking *a);
// Takes what ssh asks and gives it the answer once there is one. Never waits. Returns whether a person has to answer now.
bool asking_step(Asking *a);
// Something was asked that nobody could answer here, or that the person did not want to answer.
bool asking_unanswered(const Asking *a);
bool asking_refused(const Asking *a);
// What was typed was right, so it is kept.
void asking_worked(Asking *a);
void asking_close(Asking *a);
