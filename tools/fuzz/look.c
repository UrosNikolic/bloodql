// Hands any bytes to what looks at a file before it is imported, for tools/fuzz.py. FUZZ says how the file is called.
#include "engine.h"
#include "load.h"
#include "read.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
Result *look_at(const Statement *st);
void result_drop(Result *r);
int LLVMFuzzerTestOneInput(const unsigned char *d, size_t n) {
    static char path[100];
    snprintf(path, sizeof path, "/tmp/bloodql-fuzz-%d.%s", getpid(), getenv("FUZZ"));
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0 || write(fd, d, n) != (ssize_t)n) abort();
    close(fd);
    const char *values[8] = { "255", "0", "2", "2", "0", "", "", "p" };
    Statement st = { .sql = path, .params = 8, .values = values, .expected = -1 };
    Result *r = look_at(&st);
    result_drop(r);
    unlink(path);
    return 0;
}
