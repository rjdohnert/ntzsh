/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#ifndef NTZSH_SHELL_HELP_H
#define NTZSH_SHELL_HELP_H

struct Shell;

int builtin_help(struct Shell *self, int argc, char **argv);

#endif /* NTZSH_SHELL_HELP_H */
