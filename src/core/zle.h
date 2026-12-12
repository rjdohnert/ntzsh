/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#ifndef NTZSH_ZLE_H
#define NTZSH_ZLE_H

#include <stdbool.h>
#include <stddef.h>

struct Shell;

bool readline_interactive(struct Shell *self, char *buffer, size_t max_len);
bool is_executable_file(const char *name);
void zle_push_line(const char *line);
const char *shell_continuation_needed(const char *buf, int len);

#endif /* NTZSH_ZLE_H */
