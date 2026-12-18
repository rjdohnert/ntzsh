/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#ifndef NTZSH_SHELL_H
#define NTZSH_SHELL_H

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>

#include "../path/path_utils.h"
#include "../math/math_eval.h"
#include "../io/redir.h"
#include "../ast/ast.h"
#include "../cmd/cmd_builtins.h"
#include "../bsd/bsd_builtins.h"
#include "../batch/batch_engine.h"
#include "../batch/batch_parser.h"
#include "job_control.h"

#define NTZSH_VERSION        "5.9"
#define NTZSH_COPYRIGHT      "ntzsh Copyright (C) 2026, PC/OpenSystems LLC"
#define NTZSH_MAX_INPUT      16384
#define NTZSH_MAX_ARGS       128
#define NTZSH_HISTORY_CAP    1000
#define NTZSH_MAX_CANDIDATES 512

typedef struct IRegistryManager IRegistryManager;
typedef struct RegistryManager RegistryManager;

typedef struct IAliasManager IAliasManager;
typedef struct AliasManager AliasManager;

typedef struct IHistoryManager IHistoryManager;
typedef struct HistoryManager HistoryManager;

struct IRegistryManager {
    void (*destroy)(RegistryManager *self);
    bool (*read_value)(RegistryManager *self, const char *path, const char *val_name);
    bool (*write_value)(RegistryManager *self, const char *path, const char *val_name, const char *type, const char *data);
    bool (*delete_value)(RegistryManager *self, const char *path, const char *val_name);
    bool (*delete_key)(RegistryManager *self, const char *path);
    bool (*list_keys)(RegistryManager *self, const char *path);
};

struct RegistryManager {
    const struct IRegistryManager *vptr;
    HKEY current_root;
};

typedef struct AliasEntry {
    char *name;
    char *replacement;
} AliasEntry;

struct IAliasManager {
    void (*destroy)(AliasManager *self);
    void (*set)(AliasManager *self, const char *name, const char *replacement);
    bool (*unset)(AliasManager *self, const char *name);
    void (*unset_all)(AliasManager *self);
    const char *(*resolve)(AliasManager *self, const char *name);
    void (*print_all)(AliasManager *self, bool prefix);
    bool (*print_one)(AliasManager *self, const char *name, bool prefix);
};

struct AliasManager {
    const struct IAliasManager *vptr;
    AliasEntry *entries;
    size_t count;
    size_t capacity;
};

typedef struct HistoryEntry {
    char *line;
    time_t timestamp;
} HistoryEntry;

struct IHistoryManager {
    void (*destroy)(HistoryManager *self);
    void (*add)(HistoryManager *self, const char *line);
    void (*display)(HistoryManager *self, int limit, bool reverse, bool timestamps);
    bool (*delete_entry)(HistoryManager *self, size_t index);
    void (*clear)(HistoryManager *self);
    void (*load)(HistoryManager *self, const char *path);
};

struct HistoryManager {
    const struct IHistoryManager *vptr;
    HistoryEntry *entries;
    size_t count;
    size_t capacity;
    char filepath[MAX_PATH];
};

typedef struct AssocEntry {
    char *array_name;
    char *key;
    char *value;
    struct AssocEntry *next;
} AssocEntry;

typedef struct ZshArray {
    char *name;
    char **items;
    int count;
    int cap;
    bool unique;
    struct ZshArray *next;
} ZshArray;

typedef struct AutoloadEntry {
    char *name;
    bool ksh_style;
    struct AutoloadEntry *next;
} AutoloadEntry;

typedef struct ZstyleEntry {
    char *pattern;
    char *style;
    char **values;
    int value_count;
    struct ZstyleEntry *next;
} ZstyleEntry;

typedef struct ZleWidget {
    char *name;
    char *func_name;
    struct ZleWidget *next;
} ZleWidget;

typedef struct CompAddItem {
    char *word;
    char *desc;
} CompAddItem;

typedef struct ShellVar {
    char *name;
    char *val;
    bool readonly;
    bool exported;
    struct ShellVar *next;
} ShellVar;

typedef struct IShell IShell;

typedef struct KeyBinding {
    char seq[32];
    char macro[128];
    char action[32];
} KeyBinding;

#define NTZSH_DIRSTACK_CAP 16
#define NTZSH_UNDO_CAP 32

typedef struct CustomCompletion {
    char cmd[64];
    char words[512]; /* space-separated completion words or options */
} CustomCompletion;

typedef struct UndoSnapshot {
    char buf[NTZSH_MAX_INPUT];
    int cursor_pos;
} UndoSnapshot;

typedef struct Shell {
    const struct IShell *vptr;
    RegistryManager *reg_mgr;
    AliasManager *alias_mgr;
    HistoryManager *history_mgr;
    JobManager *job_mgr;
    struct ZshLoadedModule *loaded_modules;
    char cwd[MAX_PATH];
    char oldpwd[MAX_PATH];
    char prompt_format[256];
    char color_user[32];
    char color_host[32];
    char color_cwd[32];
    char color_symbol[32];
    bool prompt_light_bg;
    bool running;
    bool opt_autocd;
    bool opt_correct;
    bool opt_posix;
    bool opt_autopair;
    bool opt_transient;
    bool opt_errexit;
    bool opt_pipefail;
    bool opt_extended_glob;
    bool opt_ksh_arrays;
    bool opt_prompt_subst;
    bool opt_nounset;
    bool opt_noglob;
    bool opt_xtrace;
    bool opt_allexport;
    bool opt_noclobber;
    bool opt_sh_word_split;
    bool suppress_errexit;
    bool is_interactive;
    bool in_trap;
    int umask_val;
    char *argv0;
    ShellVar *shell_vars;
    bool prompt_twoline;
    bool keymap_vi;
    bool vi_insert_mode;
    ULONGLONG last_cmd_duration_ms;
    char dirstack[NTZSH_DIRSTACK_CAP][MAX_PATH];
    int dirstack_count;
    KeyBinding *keybindings;
    int keybinding_count;
    int keybinding_cap;
    UndoSnapshot undo_stack[NTZSH_UNDO_CAP];
    int undo_count;
    int undo_idx;
    int last_exit_code;
    int exit_code;
    int script_argc;
    char **script_argv;
    bool script_argv_owned;
    CallFrame *call_stack;
    UserFunc *func_table;
    bool is_returning;
    int return_code;
    bool is_breaking;
    bool is_continuing;
    char *trap_exit;
    char *trap_int;
    char *trap_term;
    char *trap_hup;
    char *trap_quit;
    char *trap_err;
    char *trap_usr1;
    char *trap_usr2;
    char *trap_alrm;
    char *trap_chld;
    int pipestatus[32];
    int pipestatus_count;
    DWORD start_tick;
    int optind;
    int optpos;
    int current_lineno;
    CustomCompletion *compdefs;
    int compdef_count;
    int compdef_cap;
    AssocEntry *assoc_vars;
    ZshArray *zsh_arrays;
    AutoloadEntry *autoloads;
    ZstyleEntry *zstyles;
    ZleWidget *zle_widgets;
    CompAddItem *compadd_items;
    int compadd_count;
    int compadd_cap;
    char zle_buffer[NTZSH_MAX_INPUT];
    int zle_cursor;
    char zle_last_widget[64];
    char zle_keys[32];
    bool zle_active;
    bool zle_hook_active;
    char *procsub_out_files[16];
    char *procsub_out_cmds[16];
    int procsub_out_count;
} Shell;

struct IShell {
    void (*destroy)(Shell *self);
    void (*init)(Shell *self);
    void (*run)(Shell *self);
    int (*execute_line)(Shell *self, const char *line);
    void (*render_prompt)(Shell *self);
};

Shell *Shell_Create(void);
int shell_execute_argv(Shell *self, int argc, char **argv);
int shell_execute_single_command(Shell *self, char *raw_slice);
int shell_execute_pipeline(Shell *self, char *cmd_slice);
int shell_execute_pipeline_bg(Shell *self, char *cmd_slice, bool is_bg);
void shell_expand_variables(Shell *self, const char *input, char *output, size_t out_len);
const char *shell_continuation_needed(const char *buf, int len);
const char *shell_resolve_alias(Shell *self, const char *name);
int shell_get_float_precision(Shell *self);
int shell_format_prompt(Shell *self, char *dest, size_t dest_size);
bool is_builtin(const char *name);
bool get_git_branch(const char *cwd, char *branch_out, size_t max_len);
bool get_virtualenv_badge(char *badge_out, size_t max_len);
bool get_kube_badge(char *badge_out, size_t max_len);
bool get_aws_badge(char *badge_out, size_t max_len);
const char *shell_var_lookup(void *ctx, const char *name);
void shell_var_set(void *ctx, const char *name, NumberValue val);
void shell_assoc_declare(Shell *self, const char *name);
void shell_assoc_set(Shell *self, const char *name, const char *key, const char *val);
const char *shell_assoc_get(Shell *self, const char *name, const char *key);
bool shell_assoc_is_declared(Shell *self, const char *name);
void shell_assoc_destroy(Shell *self);
bool shell_set_compdef(Shell *self, const char *cmd, const char *words);
bool shell_fork_spawn(Shell *parent, const char *command, bool background, int *out_exit_code, DWORD *out_pid);
int shell_run_fork_child(Shell *shell, const char *pipe_handle_arg);
int builtin_fork(Shell *self, int argc, char **argv);
bool shell_var_is_readonly(Shell *self, const char *name);
bool shell_var_set_readonly(Shell *self, const char *name, const char *val);
bool shell_var_set_scalar(Shell *self, const char *name, const char *val, bool force_export);
const char *shell_var_get_scalar(Shell *self, const char *name, char *buf, size_t buf_sz, bool *out_is_set);
bool shell_var_unset_scalar(Shell *self, const char *name);
void shell_vars_destroy(Shell *self);
ShellVar *shell_vars_snapshot(Shell *self);
void shell_vars_restore(Shell *self, ShellVar *snap);
void shell_vars_print_posix(Shell *self, bool readonly_only);
void shell_check_pending_traps(Shell *self);
void shell_fire_err_trap(Shell *self, int rc);
void shell_traps_enter_subshell(Shell *self, char *saved[10]);
void shell_traps_leave_subshell(Shell *self, char *saved[10]);

#endif /* NTZSH_SHELL_H */
