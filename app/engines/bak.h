// Backups of SQL Server, which it writes and reads on its own disk.
#pragma once
#include "engine.h"

void bak_run(Session *s, Request *q, Result *r);
