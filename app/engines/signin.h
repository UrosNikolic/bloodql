// The ways to sign in to SQL Server besides a login of its own.
#pragma once
#include "engine.h"

typedef enum { SIGN_LOGIN, SIGN_TOKEN, SIGN_WINDOWS, SIGN_TICKET } SignIn;
// A login of SQL Server never has a backslash in its name, so `CORP\ana` is an account of Windows. Without a user it is an
// access token of Microsoft Entra, when that is what stands in place of the password, or else the ticket this computer has.
SignIn sign_in_kind(const char *user, const char *password);

typedef struct Proof Proof;
Proof *proof_new(SignIn kind, const char *host, const char *port, const char *user, const char *password);
// The next thing to send, after what the server said to the one before, which is null at first. Otherwise `why` says what is wrong.
bool proof_next(Proof *p, const Buf *said, Buf *out, char *why, size_t room);
void proof_free(Proof *p);

bool ntlm_answer(Buf *out, const Buf *hello, const Buf *said, const char *domain, const char *user, const char *password, const uint8_t ours[8], uint64_t now);
