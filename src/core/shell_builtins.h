/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#ifndef NTZSH_SHELL_BUILTINS_H
#define NTZSH_SHELL_BUILTINS_H

struct Shell;

int builtin_cd(struct Shell *self, int argc, char **argv);
int builtin_pushd(struct Shell *self, int argc, char **argv);
int builtin_popd(struct Shell *self, int argc, char **argv);
int builtin_dirs(struct Shell *self, int argc, char **argv);
int builtin_bindkey(struct Shell *self, int argc, char **argv);
int builtin_pwd(struct Shell *self, int argc, char **argv);
int builtin_echo(struct Shell *self, int argc, char **argv);
int builtin_print(struct Shell *self, int argc, char **argv);
int builtin_cat(struct Shell *self, int argc, char **argv);
int builtin_export(struct Shell *self, int argc, char **argv);
int builtin_unset(struct Shell *self, int argc, char **argv);
int builtin_alias(struct Shell *self, int argc, char **argv);
int builtin_unalias(struct Shell *self, int argc, char **argv);
int builtin_which(struct Shell *self, int argc, char **argv);
int builtin_history(struct Shell *self, int argc, char **argv);
int builtin_source(struct Shell *self, int argc, char **argv);
int builtin_setopt(struct Shell *self, int argc, char **argv);
int builtin_unsetopt(struct Shell *self, int argc, char **argv);
int builtin_emulate(struct Shell *self, int argc, char **argv);
int builtin_psox(struct Shell *self, int argc, char **argv);
int builtin_registry(struct Shell *self, int argc, char **argv);
int builtin_clear(struct Shell *self, int argc, char **argv);
int builtin_trap(struct Shell *self, int argc, char **argv);
int builtin_read(struct Shell *self, int argc, char **argv);
int builtin_getopts(struct Shell *self, int argc, char **argv);
int builtin_wt(struct Shell *self, int argc, char **argv);
int builtin_compdef(struct Shell *self, int argc, char **argv);
int builtin_shift(struct Shell *self, int argc, char **argv);
int builtin_readonly(struct Shell *self, int argc, char **argv);
int builtin_umask(struct Shell *self, int argc, char **argv);
int builtin_times(struct Shell *self, int argc, char **argv);
int builtin_hash(struct Shell *self, int argc, char **argv);
int builtin_set(struct Shell *self, int argc, char **argv);
int builtin_type(struct Shell *self, int argc, char **argv);
int builtin_fc(struct Shell *self, int argc, char **argv);
int builtin_newgrp(struct Shell *self, int argc, char **argv);

#endif /* NTZSH_SHELL_BUILTINS_H */
