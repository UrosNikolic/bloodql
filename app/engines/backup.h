// Backups, made and brought back by the programs that come with each database, or by SQLite itself.
#pragma once
#include "engine.h"

// The one statement of the request says what to do, and its values say how.
void backup_run(Session *s, Request *q, Result *r);

// What a program needs to reach the same server, through the same tunnel.
typedef struct {
    // Like "18" or "8.4", and in words for a person.
    int major, minor;
    char named[64];
    bool maria;
    // Lines such as NAME=value for its environment, one after another with a zero behind each and one more at the end.
    Buf env;
    // What it reads as its third file, which is the options file of MySQL or the service file of PostgreSQL, or empty.
    Buf options;
    // The client key has a passphrase that the program has no way to take.
    bool locked;
} Reach;

// Both are filled by the engine that holds the connection.
void pg_reach(Session *s, Reach *to);
void mysql_reach(Session *s, Reach *to);
