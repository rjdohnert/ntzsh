/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#ifndef NTZSH_ZSH_OMZ_H
#define NTZSH_ZSH_OMZ_H

#include <stdbool.h>
#include <stddef.h>

struct Shell;

/* Phase 2: 1-based indexed arrays */
void zsh_array_set(struct Shell *self, const char *name, int count, char **items, bool unique);
void zsh_array_append(struct Shell *self, const char *name, int count, char **items);
void zsh_array_set_elem(struct Shell *self, const char *name, int idx1, const char *val);
const char *zsh_array_get_elem(struct Shell *self, const char *name, int idx1);
int zsh_array_len(struct Shell *self, const char *name);
bool zsh_array_exists(struct Shell *self, const char *name);
void zsh_array_join(struct Shell *self, const char *name, const char *sep,
                    int start_idx1, int slice_len, char *out, size_t out_sz);
void zsh_array_set_unique(struct Shell *self, const char *name, bool unique);

/* Phase 3: fpath & autoload */
bool zsh_autoload_is_registered(struct Shell *self, const char *name);
bool zsh_autoload_invoke(struct Shell *self, const char *name, int argc, char **argv, int *out_rc);
int builtin_autoload(struct Shell *self, int argc, char **argv);
int builtin_is_at_least(struct Shell *self, int argc, char **argv);
int builtin_colors(struct Shell *self, int argc, char **argv);

/* Phase 4: zstyle, compadd & compsys */
int builtin_zstyle(struct Shell *self, int argc, char **argv);
int builtin_compadd(struct Shell *self, int argc, char **argv);
int builtin_compinit(struct Shell *self, int argc, char **argv);
int builtin_compctl(struct Shell *self, int argc, char **argv);
int builtin_describe(struct Shell *self, int argc, char **argv);
int builtin_arguments(struct Shell *self, int argc, char **argv);
int builtin_files(struct Shell *self, int argc, char **argv);
int builtin_values(struct Shell *self, int argc, char **argv);
int builtin_wanted(struct Shell *self, int argc, char **argv);
int builtin_alternative(struct Shell *self, int argc, char **argv);
int builtin_message(struct Shell *self, int argc, char **argv);
int builtin_call_program(struct Shell *self, int argc, char **argv);
int builtin_compset(struct Shell *self, int argc, char **argv);
int builtin_compquote(struct Shell *self, int argc, char **argv);
int builtin_tags(struct Shell *self, int argc, char **argv);
int builtin_requested(struct Shell *self, int argc, char **argv);
int builtin_zstat(struct Shell *self, int argc, char **argv);
int builtin_compaudit(struct Shell *self, int argc, char **argv);
int builtin_zpty(struct Shell *self, int argc, char **argv);
int builtin_zparseopts(struct Shell *self, int argc, char **argv);
int builtin_strftime(struct Shell *self, int argc, char **argv);
void zsh_compadd_clear(struct Shell *self);
int zsh_compsys_complete(struct Shell *self, const char *buffer, int cursor_pos, const char *prefix);

/* Phase 5: ZLE widgets & OMZ hooks */
int builtin_zle(struct Shell *self, int argc, char **argv);
int builtin_add_zsh_hook(struct Shell *self, int argc, char **argv);
void zsh_run_hook_array(struct Shell *self, const char *hook_array_name, const char *arg);
bool zsh_zle_invoke_widget(struct Shell *self, const char *widget_name,
                           char *buffer, int *cursor_pos, int *buf_len, size_t max_len);

/* Phase 6: Extended globbing (recursive, exclusion, qualifiers) */
bool zsh_glob_match_pattern(const char *pat, const char *str);
void zsh_expand_globs_argv(struct Shell *self, int *argc, char **argv, char **out_pool);

/* Lifecycle cleanup */
void zsh_omz_destroy(struct Shell *self);

#endif /* NTZSH_ZSH_OMZ_H */
