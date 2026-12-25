#pragma once
#include "engine.h"

// Opens the connection of a session. The password comes from the command of the person when there is one, and what they
// want in every session runs before anything else does.
bool session_open(Session *s, Result *r);

// The password that a command prints, which the caller frees, or null with the reason in `r`. The same command is asked
// once for all sessions, unless `again` says that what it gave before no longer works. `kept` says it was from before.
char *command_password(Session *s, const char *command, bool again, bool *kept, Result *r);
