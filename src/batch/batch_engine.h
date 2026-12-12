/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#ifndef NTZSH_BATCH_ENGINE_H
#define NTZSH_BATCH_ENGINE_H

#include <windows.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct Shell Shell;

typedef struct BatchLabel {
    char name[64];
    int line_index;
} BatchLabel;

typedef struct BatchCallFrame {
    int return_line_index;
    int argc;
    char **argv;
    struct BatchCallFrame *prev;
} BatchCallFrame;

typedef struct BatchEnvFrame {
    char *env_block;
    bool delayed_expansion;
    struct BatchEnvFrame *prev;
} BatchEnvFrame;

typedef struct BatchContext {
    char script_path[MAX_PATH];
    char script_dir[MAX_PATH];
    char **lines;
    int line_count;
    int current_line;
    bool echo_on;
    bool delayed_expansion;
    BatchLabel *labels;
    int label_count;
    int label_capacity;
    BatchCallFrame *call_stack;
    BatchEnvFrame *env_stack;
    int script_argc;
    char **script_argv;
    Shell *shell;
} BatchContext;

/* Run a .bat or .cmd script natively with zero external dependencies */
int batch_engine_execute_file(Shell *self, const char *filepath, int argc, char **argv);
int batch_engine_execute_string(Shell *self, const char *content, const char *orig_path, int argc, char **argv);

/* Batch variable expansion (%VAR%, %~dp0, %1, !VAR!) */
void batch_expand_variables(BatchContext *ctx, const char *input, char *output, size_t max_len);

#endif /* NTZSH_BATCH_ENGINE_H */
