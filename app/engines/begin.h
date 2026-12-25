#pragma once
#include "engine.h"

// Opens the connection of a session. The password comes from the command of the person when there is one, and what they
// want in every session runs before anything else does.
bool session_open(Session *s, Result *r);

// What belongs to this connection under `mark`, such as `#proxy`. It is what was typed, what was saved since this program
// started, or what the keyring has. Empty when there is nothing. The caller ends it with `secret_wipe`.
char *secret_of(Session *s, const char *typed, const char *mark);
void secret_wipe(char *text);

// The password that a command prints, which the caller frees, or null with the reason in `r`. The same command is asked
// once for all sessions, unless `again` says that what it gave before no longer works. `kept` says it was from before.
char *command_password(Session *s, const char *command, bool again, bool *kept, Result *r);
