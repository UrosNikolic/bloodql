#pragma once
#include <stdbool.h>
#include <sys/types.h>

// Runs a program found on the PATH, gives it `input`, and keeps what it prints. Returns its exit
// code, or -1 when it could not be started.
int run_program(const char *const *args, const char *input, char **output);

// A program that keeps running, and a small one beside it that ends it if this app is killed.
typedef struct {
    pid_t pid, guard;
    // What the program reports as errors can be read from `errors`.
    int errors, life;
    // It runs in a group of its own, and all of that is ended with it.
    bool group;
} Program;

// The pid is -1 when it could not be started. Either way it needs `end_program`.
Program start_program(const char *const *args);
// The same with an environment of its own, with `told` for it to read as its third file when that is not null, and with
// `out` to write to unless that is negative.
Program start_tool(const char *const *args, char *const *env, const char *told, int out);
// Runs a line the way a terminal of this person would, so programs in their own folders are found. What it starts in turn
// ends with it.
Program start_line(const char *line);
// From now on nobody wants to know what the program says, and it can go on saying it.
void hush_program(Program *p);
// Waits for a program that has closed its errors, and returns its exit code, or -1 when something else ended it.
int program_code(Program *p);
void end_program(Program *p);

// A program that is talked to over its input and output. It keeps running until its input closes.
typedef struct { pid_t pid; int in, out; } Pipes;

// The pid is -1 when it could not be started. Either way it needs `end_pipes`.
Pipes start_pipes(const char *const *args);
// The same for a program on the PATH, with an environment of its own, and `errors` gives what it reports.
Pipes start_talk(const char *const *args, char *const *env, int *errors);
// Closes its input and gives it a moment to finish what it is doing.
void end_pipes(Pipes *p);
