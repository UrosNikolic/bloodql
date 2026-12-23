#pragma once
#include <sys/types.h>

// Runs a program found on the PATH, gives it `input`, and keeps what it prints. Returns its exit
// code, or -1 when it could not be started.
int run_program(const char *const *args, const char *input, char **output);

// Starts a program that keeps running. What it reports as errors can be read from `errors`.
pid_t start_program(const char *const *args, int *errors);
