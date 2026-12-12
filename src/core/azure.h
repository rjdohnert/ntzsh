/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#ifndef NTZSH_AZURE_H
#define NTZSH_AZURE_H

#include "shell.h"
#include <stdbool.h>
#include <stddef.h>

/* Read active Azure subscription badge ("az:<sub_name>") from azureProfile.json or env */
bool get_azure_badge(char *badge_out, size_t max_len);

/* Register default az CLI tab completions */
void azure_register_completions(Shell *self);

/* Builtins */
int builtin_azsub(Shell *self, int argc, char **argv);
int builtin_azimds(Shell *self, int argc, char **argv);
int builtin_azrest(Shell *self, int argc, char **argv);

#endif /* NTZSH_AZURE_H */
