// Signing in to Trino on a page in the browser, where a company has its own sign-in.
#pragma once
#include "service.h"

// Which server and user a token belongs to, so that it never goes anywhere else.
typedef struct { char text[900]; } Place;
void browser_place(Place *out, Session *s, const Address *a);

// What an earlier sign-in gave, or null.
char *browser_known(Session *s, const Place *place);
// Has a person sign in, or waits for the one that already does. `page` is where, and `asks` is where the server tells once
// it is done. `stale` is the token that was refused, or null. The caller frees what comes back, and null is a failure.
char *browser_sign_in(Session *s, Service *v, const Place *place, const char *page, const char *asks, const char *stale, Result *r);
