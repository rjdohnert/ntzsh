/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#ifndef NTZSH_SHELL_UTILS_H
#define NTZSH_SHELL_UTILS_H

#include <stdbool.h>
#include <stddef.h>

void shell_trim_whitespace(char *str);
void shell_strip_surrounding_quotes(char *str);
int shell_levenshtein_distance(const char *left, const char *right);
bool shell_option_matches(const char *name, const char *target);
bool shell_append_quoted_arg(char *dest, size_t dest_size, size_t *length,
                             const char *arg, bool separate);

#endif
