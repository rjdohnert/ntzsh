/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#ifndef NTZSH_BATCH_PARSER_H
#define NTZSH_BATCH_PARSER_H

#include <stdbool.h>

typedef struct Shell Shell;

/* Evaluate a cmd.exe batch 'if' command */
bool batch_eval_if_condition(Shell *self, const char *condition, const char **then_branch, const char **else_branch);

/* Execute batch 'set /a' and 'set /p' */
int batch_builtin_set(Shell *self, int argc, char **argv);

#endif /* NTZSH_BATCH_PARSER_H */
