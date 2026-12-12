/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#ifndef NTZSH_CMD_BUILTINS_H
#define NTZSH_CMD_BUILTINS_H

#include <windows.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct Shell Shell;

/* Formatting helpers */
void cmd_format_commas(unsigned long long val, char *out, size_t max_len);
void cmd_print_volume_header(const char *root_path);

/* Built-in cmd.exe functions */
int cmd_ver(Shell *self, int argc, char **argv);
int cmd_vol(Shell *self, int argc, char **argv);
int cmd_cls(Shell *self, int argc, char **argv);
int cmd_pause(Shell *self, int argc, char **argv);
int cmd_choice(Shell *self, int argc, char **argv);
int cmd_attrib(Shell *self, int argc, char **argv);
int cmd_tasklist(Shell *self, int argc, char **argv);
int cmd_taskkill(Shell *self, int argc, char **argv);

int cmd_dir(Shell *self, int argc, char **argv);

int cmd_copy(Shell *self, int argc, char **argv);
int cmd_move(Shell *self, int argc, char **argv);
int cmd_del(Shell *self, int argc, char **argv);
int cmd_ren(Shell *self, int argc, char **argv);
int cmd_type(Shell *self, int argc, char **argv);

int cmd_md(Shell *self, int argc, char **argv);
int cmd_rd(Shell *self, int argc, char **argv);

bool is_cmd_builtin_name(const char *name);
int dispatch_cmd_builtin(Shell *self, int argc, char **argv);

#endif /* NTZSH_CMD_BUILTINS_H */
