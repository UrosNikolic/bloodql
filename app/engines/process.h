#pragma once
#include <sys/types.h>

// Runs a program found on the PATH, gives it `input`, and keeps what it prints. Returns its exit
// code, or -1 when it could not be started.
int run_program(const char *const *args, const char *input, char **output);

// A program that keeps running, and a small one beside it that ends it if this app is killed.
typedef struct {
    pid_t pid, guard;
    // What the program reports as errors can be read from `errors`.
    int errors, life;
} Program;

// The pid is -1 when it could not be started. Either way it needs `end_program`.
Program start_program(const char *const *args);
void end_program(Program *p);
