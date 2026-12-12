/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "zsh_omz.h"
#include "shell.h"
#include "shell_utils.h"
#include "../ast/ast.h"
#include "../path/path_utils.h"

#include <windows.h>
#include <aclapi.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ========================================================================= */
/*                   PHASE 2: 1-BASED INDEXED ARRAYS                         */
/* ========================================================================= */

static ZshArray *find_array(Shell *self, const char *name) {
    if (!self || !name) return NULL;
    for (ZshArray *a = self->zsh_arrays; a; a = a->next) {
        if (strcmp(a->name, name) == 0) return a;
    }
    return NULL;
}

static ZshArray *get_or_create_array(Shell *self, const char *name) {
    ZshArray *a = find_array(self, name);
    if (a) return a;
    a = (ZshArray *)calloc(1, sizeof(ZshArray));
    if (!a) return NULL;
    a->name = _strdup(name);
    a->cap = 16;
    a->items = (char **)calloc((size_t)a->cap, sizeof(char *));
    if (!a->name || !a->items) {
        free(a->name);
        free(a->items);
        free(a);
        return NULL;
    }
    a->next = self->zsh_arrays;
    self->zsh_arrays = a;
    return a;
}

static void array_push_item(ZshArray *a, const char *val) {
    if (!a || !val) return;
    if (a->unique) {
        for (int i = 0; i < a->count; i++) {
            if (strcmp(a->items[i], val) == 0) return;
        }
    }
    if (a->count == a->cap) {
        int new_cap = a->cap ? a->cap * 2 : 16;
        char **grown = (char **)realloc(a->items, (size_t)new_cap * sizeof(char *));
        if (!grown) return;
        a->items = grown;
        a->cap = new_cap;
    }
    a->items[a->count++] = _strdup(val);
}

static void sync_array_to_env(Shell *self, ZshArray *a) {
    if (!a) return;
    char joined[NTZSH_MAX_INPUT] = {0};
    for (int i = 0; i < a->count; i++) {
        if (i > 0) strncat(joined, " ", sizeof(joined) - strlen(joined) - 1);
        strncat(joined, a->items[i], sizeof(joined) - strlen(joined) - 1);
    }
    if (strcmp(a->name, "match") != 0) {
        SetEnvironmentVariableA(a->name, joined);
    }
    if (self && self->call_stack) local_var_set(self, a->name, joined);
}

void zsh_array_set(Shell *self, const char *name, int count, char **items, bool unique) {
    ZshArray *a = get_or_create_array(self, name);
    if (!a) return;
    for (int i = 0; i < a->count; i++) free(a->items[i]);
    a->count = 0;
    if (unique) a->unique = true;
    for (int i = 0; i < count; i++) {
        if (items[i]) array_push_item(a, items[i]);
    }
    sync_array_to_env(self, a);
}

void zsh_array_append(Shell *self, const char *name, int count, char **items) {
    ZshArray *a = get_or_create_array(self, name);
    if (!a) return;
    for (int i = 0; i < count; i++) {
        if (items[i]) array_push_item(a, items[i]);
    }
    sync_array_to_env(self, a);
}

void zsh_array_set_elem(Shell *self, const char *name, int idx1, const char *val) {
    if (idx1 < 1) return;
    ZshArray *a = get_or_create_array(self, name);
    if (!a) return;
    while (a->count < idx1) {
        array_push_item(a, "");
    }
    free(a->items[idx1 - 1]);
    a->items[idx1 - 1] = _strdup(val ? val : "");
    sync_array_to_env(self, a);
}

const char *zsh_array_get_elem(Shell *self, const char *name, int idx1) {
    ZshArray *a = find_array(self, name);
    if (!a) return NULL;
    if (idx1 < 0) idx1 = a->count + 1 + idx1;
    if (idx1 < 1 || idx1 > a->count) return "";
    return a->items[idx1 - 1];
}

int zsh_array_len(Shell *self, const char *name) {
    ZshArray *a = find_array(self, name);
    return a ? a->count : -1;
}

bool zsh_array_exists(Shell *self, const char *name) {
    return find_array(self, name) != NULL;
}

void zsh_array_set_unique(Shell *self, const char *name, bool unique) {
    ZshArray *a = get_or_create_array(self, name);
    if (a) a->unique = unique;
}

void zsh_array_join(Shell *self, const char *name, const char *sep,
                    int start_idx1, int slice_len, char *out, size_t out_sz) {
    if (!out || out_sz == 0) return;
    out[0] = '\0';
    ZshArray *a = find_array(self, name);
    if (!a || a->count == 0) return;
    const char *s = sep ? sep : " ";
    int start = (start_idx1 > 0) ? (start_idx1 - 1) : 0;
    if (start >= a->count) return;
    int end = (slice_len >= 0 && start + slice_len < a->count) ? (start + slice_len) : a->count;
    for (int i = start; i < end; i++) {
        if (i > start) strncat(out, s, out_sz - strlen(out) - 1);
        strncat(out, a->items[i], out_sz - strlen(out) - 1);
    }
}

/* ========================================================================= */
/*                   PHASE 3: FPATH & AUTOLOAD -UZ                           */
/* ========================================================================= */

bool zsh_autoload_is_registered(Shell *self, const char *name) {
    if (!self || !name) return false;
    for (AutoloadEntry *e = self->autoloads; e; e = e->next) {
        if (strcmp(e->name, name) == 0) return true;
    }
    return false;
}

static void register_autoload(Shell *self, const char *name, bool ksh_style) {
    if (!self || !name || !*name) return;
    for (AutoloadEntry *e = self->autoloads; e; e = e->next) {
        if (strcmp(e->name, name) == 0) {
            e->ksh_style = ksh_style;
            return;
        }
    }
    AutoloadEntry *e = (AutoloadEntry *)calloc(1, sizeof(AutoloadEntry));
    if (!e) return;
    e->name = _strdup(name);
    e->ksh_style = ksh_style;
    e->next = self->autoloads;
    self->autoloads = e;
}

int builtin_is_at_least(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) return 1;
    const char *req = argv[1];
    const char *cur = (argc >= 3) ? argv[2] : NTZSH_VERSION;
    int r1 = 0, r2 = 0, r3 = 0, c1 = 0, c2 = 0, c3 = 0;
    sscanf(req, "%d.%d.%d", &r1, &r2, &r3);
    sscanf(cur, "%d.%d.%d", &c1, &c2, &c3);
    if (c1 != r1) return (c1 > r1) ? 0 : 1;
    if (c2 != r2) return (c2 > r2) ? 0 : 1;
    return (c3 >= r3) ? 0 : 1;
}

int builtin_colors(Shell *self, int argc, char **argv) {
    (void)argc; (void)argv;
    if (!self) return 0;
    static const char *names[] = {
        "black", "red", "green", "yellow", "blue", "magenta", "cyan", "white"
    };
    static const char *codes[] = {
        "30", "31", "32", "33", "34", "35", "36", "37"
    };
    shell_assoc_declare(self, "fg");
    shell_assoc_declare(self, "fg_bold");
    shell_assoc_declare(self, "bg");
    for (int i = 0; i < 8; i++) {
        char seq[16];
        snprintf(seq, sizeof(seq), "\x1b[%sm", codes[i]);
        shell_assoc_set(self, "fg", names[i], seq);
        snprintf(seq, sizeof(seq), "\x1b[1;%sm", codes[i]);
        shell_assoc_set(self, "fg_bold", names[i], seq);
        snprintf(seq, sizeof(seq), "\x1b[4%cm", codes[i][1]);
        shell_assoc_set(self, "bg", names[i], seq);
    }
    SetEnvironmentVariableA("reset_color", "\x1b[0m");
    return 0;
}

int builtin_autoload(Shell *self, int argc, char **argv) {
    if (!self) return 1;
    bool ksh_style = false;
    int start = 1;
    while (start < argc && argv[start][0] == '-') {
        if (strchr(argv[start], 'k') != NULL) ksh_style = true;
        start++;
    }
    if (start >= argc) {
        for (AutoloadEntry *e = self->autoloads; e; e = e->next) {
            printf("%s\n", e->name);
        }
        return 0;
    }
    for (int i = start; i < argc; i++) {
        register_autoload(self, argv[i], ksh_style);
    }
    return 0;
}

static bool load_script_file(const char *path, char **out_buf) {
    char win_path[MAX_PATH];
    path_to_win32(path, win_path, sizeof(win_path));
    FILE *fp = fopen(win_path, "rb");
    if (!fp) return false;
    if (fseek(fp, 0, SEEK_END) != 0) { fclose(fp); return false; }
    long sz = ftell(fp);
    if (sz < 0 || sz > 4 * 1024 * 1024) { fclose(fp); return false; }
    rewind(fp);
    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) { fclose(fp); return false; }
    size_t rd = (sz > 0) ? fread(buf, 1, (size_t)sz, fp) : 0;
    buf[rd] = '\0';
    fclose(fp);
    *out_buf = buf;
    return true;
}

bool zsh_autoload_invoke(Shell *self, const char *name, int argc, char **argv, int *out_rc) {
    if (!self || !name || !zsh_autoload_is_registered(self, name)) return false;

    if (strcmp(name, "is-at-least") == 0) {
        *out_rc = builtin_is_at_least(self, argc, argv);
        return true;
    }
    if (strcmp(name, "colors") == 0) {
        *out_rc = builtin_colors(self, argc, argv);
        return true;
    }
    if (strcmp(name, "add-zsh-hook") == 0) {
        *out_rc = builtin_add_zsh_hook(self, argc, argv);
        return true;
    }
    if (strcmp(name, "compinit") == 0) {
        *out_rc = builtin_compinit(self, argc, argv);
        return true;
    }

    char *script = NULL;
    ZshArray *fp_arr = find_array(self, "fpath");
    if (fp_arr) {
        for (int i = 0; i < fp_arr->count && !script; i++) {
            char cand[MAX_PATH];
            snprintf(cand, sizeof(cand), "%s/%s", fp_arr->items[i], name);
            load_script_file(cand, &script);
        }
    }
    if (!script) {
        char fpath_env[NTZSH_MAX_INPUT] = {0};
        if (GetEnvironmentVariableA("FPATH", fpath_env, sizeof(fpath_env)) > 0 ||
            GetEnvironmentVariableA("fpath", fpath_env, sizeof(fpath_env)) > 0) {
            char *savep = NULL;
            char *dir = strtok_s(fpath_env, ":; ", &savep);
            while (dir && !script) {
                char cand[MAX_PATH];
                snprintf(cand, sizeof(cand), "%s/%s", dir, name);
                load_script_file(cand, &script);
                dir = strtok_s(NULL, ":; ", &savep);
            }
        }
    }
    if (!script) return false;

    /* Strip leading #compdef / #autoload lines and define function */
    const char *body = script;
    while (*body == '#') {
        const char *nl = strchr(body, '\n');
        if (!nl) { body += strlen(body); break; }
        body = nl + 1;
    }
    char *argv_node[2] = { _strdup(body), NULL };
    ASTNode *fn_node = ast_create_cmd(argv_node, 1);
    free(argv_node[0]);
    func_table_set(self, name, fn_node);
    free(script);

    if (!call_frame_push(self, argc - 1, argv + 1)) {
        *out_rc = 1;
        return true;
    }
    *out_rc = ast_execute_script(self, fn_node->cmd.argv[0]);
    self->is_returning = false;
    call_frame_pop(self);
    return true;
}

/* ========================================================================= */
/*               PHASE 4: ZSTYLE, COMPADD & COMPSYS CORE                     */
/* ========================================================================= */

bool zsh_glob_match_pattern(const char *pat, const char *str) {
    if (!pat || !str) return false;
    if (*pat == '\0') return *str == '\0';
    if (*pat == '*') {
        while (*pat == '*') pat++;
        if (*pat == '\0') return true;
        while (*str) {
            if (zsh_glob_match_pattern(pat, str)) return true;
            str++;
        }
        return zsh_glob_match_pattern(pat, str);
    }
    if (*pat == '?' && *str) {
        return zsh_glob_match_pattern(pat + 1, str + 1);
    }
    if (*pat == *str && *str) {
        return zsh_glob_match_pattern(pat + 1, str + 1);
    }
    return false;
}

static ZstyleEntry *find_zstyle_match(Shell *self, const char *ctx, const char *style) {
    ZstyleEntry *best = NULL;
    size_t best_len = 0;
    for (ZstyleEntry *e = self->zstyles; e; e = e->next) {
        if (strcmp(e->style, style) == 0 && zsh_glob_match_pattern(e->pattern, ctx)) {
            size_t plen = strlen(e->pattern);
            if (!best || plen >= best_len) {
                best = e;
                best_len = plen;
            }
        }
    }
    return best;
}

int builtin_zstyle(Shell *self, int argc, char **argv) {
    if (!self) return 1;
    if (argc == 1 || (argc == 2 && strcmp(argv[1], "-L") == 0)) {
        for (ZstyleEntry *e = self->zstyles; e; e = e->next) {
            printf("zstyle '%s' %s", e->pattern, e->style);
            for (int i = 0; i < e->value_count; i++) printf(" '%s'", e->values[i]);
            printf("\n");
        }
        return 0;
    }

    if (argv[1][0] == '-') {
        char mode = argv[1][1];
        if ((mode == 's' || mode == 'a' || mode == 'b') && argc >= 5) {
            ZstyleEntry *e = find_zstyle_match(self, argv[2], argv[3]);
            if (!e) return 1;
            if (mode == 'a') {
                zsh_array_set(self, argv[4], e->value_count, e->values, false);
            } else if (mode == 'b') {
                const char *v = (e->value_count > 0 &&
                    (_stricmp(e->values[0], "yes") == 0 || _stricmp(e->values[0], "true") == 0 ||
                     strcmp(e->values[0], "1") == 0 || _stricmp(e->values[0], "on") == 0))
                    ? "yes" : "no";
                SetEnvironmentVariableA(argv[4], v);
                if (self->call_stack) local_var_set(self, argv[4], v);
            } else {
                char joined[NTZSH_MAX_INPUT] = {0};
                for (int i = 0; i < e->value_count; i++) {
                    if (i > 0) strncat(joined, " ", sizeof(joined) - strlen(joined) - 1);
                    strncat(joined, e->values[i], sizeof(joined) - strlen(joined) - 1);
                }
                SetEnvironmentVariableA(argv[4], joined);
                if (self->call_stack) local_var_set(self, argv[4], joined);
            }
            return 0;
        }
        if ((mode == 't' || mode == 'T') && argc >= 4) {
            ZstyleEntry *e = find_zstyle_match(self, argv[2], argv[3]);
            if (!e) return (mode == 'T') ? 0 : 1;
            if (e->value_count > 0 &&
                (_stricmp(e->values[0], "yes") == 0 || _stricmp(e->values[0], "true") == 0 ||
                 strcmp(e->values[0], "1") == 0 || _stricmp(e->values[0], "on") == 0)) {
                return 0;
            }
            return 1;
        }
        return 0;
    }

    if (argc < 3) return 1;
    const char *pat = argv[1];
    const char *style = argv[2];
    for (ZstyleEntry *e = self->zstyles; e; e = e->next) {
        if (strcmp(e->pattern, pat) == 0 && strcmp(e->style, style) == 0) {
            for (int i = 0; i < e->value_count; i++) free(e->values[i]);
            free(e->values);
            e->value_count = argc - 3;
            e->values = e->value_count > 0 ? (char **)calloc((size_t)e->value_count, sizeof(char *)) : NULL;
            for (int i = 0; i < e->value_count; i++) e->values[i] = _strdup(argv[3 + i]);
            return 0;
        }
    }
    ZstyleEntry *e = (ZstyleEntry *)calloc(1, sizeof(ZstyleEntry));
    if (!e) return 1;
    e->pattern = _strdup(pat);
    e->style = _strdup(style);
    e->value_count = argc - 3;
    e->values = e->value_count > 0 ? (char **)calloc((size_t)e->value_count, sizeof(char *)) : NULL;
    for (int i = 0; i < e->value_count; i++) e->values[i] = _strdup(argv[3 + i]);
    e->next = self->zstyles;
    self->zstyles = e;
    return 0;
}

void zsh_compadd_clear(Shell *self) {
    if (!self) return;
    for (int i = 0; i < self->compadd_count; i++) {
        free(self->compadd_items[i].word);
        free(self->compadd_items[i].desc);
    }
    self->compadd_count = 0;
}

static void compadd_push(Shell *self, const char *word, const char *desc) {
    if (!self || !word) return;
    if (self->compadd_count == self->compadd_cap) {
        int new_cap = self->compadd_cap ? self->compadd_cap * 2 : 64;
        CompAddItem *grown = (CompAddItem *)realloc(self->compadd_items, (size_t)new_cap * sizeof(CompAddItem));
        if (!grown) return;
        self->compadd_items = grown;
        self->compadd_cap = new_cap;
    }
    self->compadd_items[self->compadd_count].word = _strdup(word);
    self->compadd_items[self->compadd_count].desc = desc ? _strdup(desc) : NULL;
    self->compadd_count++;
    char nbuf[32];
    snprintf(nbuf, sizeof(nbuf), "%d", self->compadd_count);
    shell_assoc_set(self, "compstate", "nmatches", nbuf);
}

int builtin_compadd(Shell *self, int argc, char **argv) {
    if (!self) return 1;
    const char *prefix = "";
    const char *suffix = "";
    const char *array_name = NULL;
    const char *desc_array = NULL;
    int i = 1;
    while (i < argc && argv[i][0] == '-') {
        if (strcmp(argv[i], "--") == 0) { i++; break; }
        if (strcmp(argv[i], "-P") == 0 && i + 1 < argc) prefix = argv[++i];
        else if (strcmp(argv[i], "-S") == 0 && i + 1 < argc) suffix = argv[++i];
        else if (strcmp(argv[i], "-a") == 0 && i + 1 < argc) array_name = argv[++i];
        else if (strcmp(argv[i], "-d") == 0 && i + 1 < argc) desc_array = argv[++i];
        else if ((strcmp(argv[i], "-J") == 0 || strcmp(argv[i], "-V") == 0 ||
                  strcmp(argv[i], "-X") == 0 || strcmp(argv[i], "-M") == 0) && i + 1 < argc) {
            i++;
        }
        i++;
    }

    if (array_name) {
        ZshArray *a = find_array(self, array_name);
        ZshArray *da = desc_array ? find_array(self, desc_array) : NULL;
        if (a) {
            for (int k = 0; k < a->count; k++) {
                char buf[MAX_PATH];
                snprintf(buf, sizeof(buf), "%s%s%s", prefix, a->items[k], suffix);
                const char *d = (da && k < da->count) ? da->items[k] : NULL;
                compadd_push(self, buf, d);
            }
        }
        return 0;
    }

    ZshArray *da = desc_array ? find_array(self, desc_array) : NULL;
    int d_idx = 0;
    for (; i < argc; i++) {
        char buf[MAX_PATH];
        snprintf(buf, sizeof(buf), "%s%s%s", prefix, argv[i], suffix);
        const char *d = (da && d_idx < da->count) ? da->items[d_idx] : NULL;
        compadd_push(self, buf, d);
        d_idx++;
    }
    return 0;
}

int builtin_compinit(Shell *self, int argc, char **argv) {
    (void)argc; (void)argv;
    if (!self) return 0;
    shell_assoc_declare(self, "compstate");
    shell_assoc_set(self, "compstate", "insert", "menu");
    shell_assoc_set(self, "compstate", "nmatches", "0");
    shell_assoc_set(self, "compstate", "context", "command");
    /* Scan $fpath for #compdef files and register them */
    ZshArray *fp = find_array(self, "fpath");
    if (!fp) return 0;
    for (int i = 0; i < fp->count; i++) {
        char win_dir[MAX_PATH], pat[MAX_PATH];
        path_to_win32(fp->items[i], win_dir, sizeof(win_dir));
        snprintf(pat, sizeof(pat), "%s\\_*", win_dir);
        WIN32_FIND_DATAA fd;
        HANDLE hFind = FindFirstFileA(pat, &fd);
        if (hFind == INVALID_HANDLE_VALUE) continue;
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            char fpath_full[MAX_PATH];
            snprintf(fpath_full, sizeof(fpath_full), "%s\\%s", win_dir, fd.cFileName);
            FILE *f = fopen(fpath_full, "r");
            if (!f) continue;
            char first[256] = {0};
            if (fgets(first, sizeof(first), f) && strncmp(first, "#compdef ", 9) == 0) {
                register_autoload(self, fd.cFileName, false);
                char *savep = NULL;
                char *cmd = strtok_s(first + 9, " \t\r\n", &savep);
                while (cmd) {
                    char fn_spec[512];
                    snprintf(fn_spec, sizeof(fn_spec), ":%s", fd.cFileName);
                    shell_set_compdef(self, cmd, fn_spec);
                    cmd = strtok_s(NULL, " \t\r\n", &savep);
                }
            }
            fclose(f);
        } while (FindNextFileA(hFind, &fd));
        FindClose(hFind);
    }
    return 0;
}

int builtin_describe(Shell *self, int argc, char **argv) {
    if (!self) return 1;
    int idx = 1;
    if (idx < argc && strcmp(argv[idx], "-t") == 0) idx += 2;
    if (idx + 1 >= argc) return 1;
    /* _describe 'desc' arr_name */
    ZshArray *a = find_array(self, argv[idx + 1]);
    if (!a) return 1;
    for (int i = 0; i < a->count; i++) {
        char *colon = strchr(a->items[i], ':');
        if (colon) {
            *colon = '\0';
            compadd_push(self, a->items[i], colon + 1);
            *colon = ':';
        } else {
            compadd_push(self, a->items[i], NULL);
        }
    }
    return 0;
}

int builtin_arguments(Shell *self, int argc, char **argv) {
    if (!self) return 1;
    bool set_context = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-C") == 0) { set_context = true; continue; }
        if (strcmp(argv[i], "-s") == 0 || strcmp(argv[i], "-S") == 0) continue;
    }

    /* Populate $opt_args (assoc) and $line (1-based array) from $words */
    shell_assoc_declare(self, "opt_args");
    ZshArray *warr = find_array(self, "words");
    char *pos_args[NTZSH_MAX_ARGS];
    int pos_cnt = 0;
    if (warr && warr->count > 1) {
        for (int wi = 1; wi < warr->count; wi++) {
            const char *w = warr->items[wi];
            if (!w || !*w) continue;
            if (w[0] == '-' && w[1] != '\0') {
                const char *eq = strchr(w, '=');
                if (eq) {
                    char flag[64] = {0};
                    size_t flen = (size_t)(eq - w);
                    if (flen >= sizeof(flag)) flen = sizeof(flag) - 1;
                    memcpy(flag, w, flen);
                    shell_assoc_set(self, "opt_args", flag, eq + 1);
                } else {
                    const char *next_w = (wi + 1 < warr->count && warr->items[wi + 1][0] != '-')
                                         ? warr->items[wi + 1] : "";
                    shell_assoc_set(self, "opt_args", w, next_w);
                }
            } else if (pos_cnt < NTZSH_MAX_ARGS - 1) {
                pos_args[pos_cnt++] = (char *)w;
            }
        }
    }
    zsh_array_set(self, "line", pos_cnt, pos_args, false);
    if (set_context) {
        char ctx_buf[64];
        snprintf(ctx_buf, sizeof(ctx_buf), "argument-%d", pos_cnt + 1);
        SetEnvironmentVariableA("context", ctx_buf);
        if (self->call_stack) local_var_set(self, "context", ctx_buf);
    }

    for (int i = 1; i < argc; i++) {
        const char *spec = argv[i];
        if (strcmp(spec, "-C") == 0 || strcmp(spec, "-s") == 0 || strcmp(spec, "-S") == 0) {
            continue;
        }
        const char *arrow = strstr(spec, "->");
        if (arrow) {
            const char *st = arrow + 2;
            char state_name[128] = {0};
            size_t slen = 0;
            while (st[slen] && st[slen] != ' ' && st[slen] != '\t' && slen < sizeof(state_name) - 1) {
                state_name[slen] = st[slen];
                slen++;
            }
            state_name[slen] = '\0';
            if (state_name[0]) {
                SetEnvironmentVariableA("state", state_name);
                if (self->call_stack) local_var_set(self, "state", state_name);
            }
        }
        if (spec[0] == '-') {
            const char *lb = strchr(spec, '[');
            const char *rb = lb ? strchr(lb + 1, ']') : NULL;
            const char *col = strchr(spec, ':');
            size_t opt_len = lb ? (size_t)(lb - spec) : (col ? (size_t)(col - spec) : strlen(spec));
            char opt[128] = {0};
            if (opt_len >= sizeof(opt)) opt_len = sizeof(opt) - 1;
            memcpy(opt, spec, opt_len);
            opt[opt_len] = '\0';
            char desc[128] = {0};
            if (lb && rb && rb > lb + 1) {
                size_t dlen = (size_t)(rb - (lb + 1));
                if (dlen >= sizeof(desc)) dlen = sizeof(desc) - 1;
                memcpy(desc, lb + 1, dlen);
                desc[dlen] = '\0';
            }
            compadd_push(self, opt, desc[0] ? desc : NULL);
        }
    }
    return 0;
}

int builtin_files(Shell *self, int argc, char **argv) {
    if (!self) return 1;
    bool dirs_only = false;
    const char *glob_pat = "*";
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-/") == 0) dirs_only = true;
        else if (strcmp(argv[i], "-g") == 0 && i + 1 < argc) glob_pat = argv[++i];
    }
    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(glob_pat, &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
            bool is_dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            if (dirs_only && !is_dir) continue;
            compadd_push(self, fd.cFileName, is_dir ? "directory" : "file");
        } while (FindNextFileA(hFind, &fd));
        FindClose(hFind);
    }
    return 0;
}

int builtin_values(Shell *self, int argc, char **argv) {
    if (!self) return 1;
    int i = 1;
    if (i < argc && strcmp(argv[i], "-s") == 0) i += 2;
    if (i < argc) i++; /* skip description */
    for (; i < argc; i++) {
        const char *spec = argv[i];
        const char *lb = strchr(spec, '[');
        const char *rb = lb ? strchr(lb + 1, ']') : NULL;
        if (lb && rb && rb > lb) {
            char val[128] = {0}, desc[128] = {0};
            size_t vlen = (size_t)(lb - spec);
            if (vlen >= sizeof(val)) vlen = sizeof(val) - 1;
            memcpy(val, spec, vlen);
            size_t dlen = (size_t)(rb - (lb + 1));
            if (dlen >= sizeof(desc)) dlen = sizeof(desc) - 1;
            memcpy(desc, lb + 1, dlen);
            compadd_push(self, val, desc);
        } else {
            compadd_push(self, spec, NULL);
        }
    }
    return 0;
}

int builtin_wanted(Shell *self, int argc, char **argv) {
    if (!self || argc < 4) return 1;
    int i = 1;
    while (i < argc && argv[i][0] == '-') {
        if (strcmp(argv[i], "-V") == 0 || strcmp(argv[i], "-J") == 0 ||
            strcmp(argv[i], "-X") == 0 || strcmp(argv[i], "-x") == 0) {
            i += 2;
        } else {
            i++;
        }
    }
    /* _wanted tag name descr cmd [args...] */
    if (i + 3 >= argc) return 1;
    char cmd_line[NTZSH_MAX_INPUT] = {0};
    for (int j = i + 3; j < argc; j++) {
        if (j > i + 3) strncat(cmd_line, " ", sizeof(cmd_line) - strlen(cmd_line) - 1);
        strncat(cmd_line, argv[j], sizeof(cmd_line) - strlen(cmd_line) - 1);
    }
    return self->vptr->execute_line(self, cmd_line);
}

int builtin_alternative(Shell *self, int argc, char **argv) {
    if (!self) return 1;
    for (int i = 1; i < argc; i++) {
        const char *c1 = strchr(argv[i], ':');
        const char *c2 = c1 ? strchr(c1 + 1, ':') : NULL;
        if (c2 && c2[1]) {
            self->vptr->execute_line(self, c2 + 1);
        }
    }
    return 0;
}

int builtin_message(Shell *self, int argc, char **argv) {
    (void)self; (void)argc; (void)argv;
    return 0;
}

int builtin_call_program(Shell *self, int argc, char **argv) {
    if (!self || argc < 3) return 1;
    char cmd_line[NTZSH_MAX_INPUT] = {0};
    for (int i = 2; i < argc; i++) {
        if (i > 2) strncat(cmd_line, " ", sizeof(cmd_line) - strlen(cmd_line) - 1);
        strncat(cmd_line, argv[i], sizeof(cmd_line) - strlen(cmd_line) - 1);
    }
    return self->vptr->execute_line(self, cmd_line);
}

int builtin_compset(Shell *self, int argc, char **argv) {
    if (!self || argc < 2) return 1;
    if (strcmp(argv[1], "-q") == 0) return 0;

    if (strcmp(argv[1], "-P") == 0 && argc >= 3) {
        const char *pat = argv[2];
        char prefix[NTZSH_MAX_INPUT] = {0};
        char iprefix[NTZSH_MAX_INPUT] = {0};
        GetEnvironmentVariableA("PREFIX", prefix, sizeof(prefix));
        GetEnvironmentVariableA("IPREFIX", iprefix, sizeof(iprefix));
        size_t plen = strlen(prefix);
        for (size_t cut = plen; cut >= 1; cut--) {
            char sub[NTZSH_MAX_INPUT];
            memcpy(sub, prefix, cut);
            sub[cut] = '\0';
            if (zsh_glob_match_pattern(pat, sub)) {
                strncat(iprefix, sub, sizeof(iprefix) - strlen(iprefix) - 1);
                SetEnvironmentVariableA("IPREFIX", iprefix);
                SetEnvironmentVariableA("PREFIX", prefix + cut);
                return 0;
            }
        }
        return 1;
    }

    if (strcmp(argv[1], "-S") == 0 && argc >= 3) {
        const char *pat = argv[2];
        char suffix[NTZSH_MAX_INPUT] = {0};
        char isuffix[NTZSH_MAX_INPUT] = {0};
        GetEnvironmentVariableA("SUFFIX", suffix, sizeof(suffix));
        GetEnvironmentVariableA("ISUFFIX", isuffix, sizeof(isuffix));
        size_t slen = strlen(suffix);
        for (size_t start = 0; start < slen; start++) {
            if (zsh_glob_match_pattern(pat, suffix + start)) {
                char new_isuf[NTZSH_MAX_INPUT];
                snprintf(new_isuf, sizeof(new_isuf), "%s%s", suffix + start, isuffix);
                suffix[start] = '\0';
                SetEnvironmentVariableA("ISUFFIX", new_isuf);
                SetEnvironmentVariableA("SUFFIX", suffix);
                return 0;
            }
        }
        return 1;
    }

    if ((strcmp(argv[1], "-n") == 0 || strcmp(argv[1], "-N") == 0) && argc >= 3) {
        int n = atoi(argv[2]);
        char cur_buf[32] = {0};
        GetEnvironmentVariableA("CURRENT", cur_buf, sizeof(cur_buf));
        int cur = cur_buf[0] ? atoi(cur_buf) : 1;
        int shift = (n > 1) ? (n - 1) : 0;
        if (shift > 0 && zsh_array_exists(self, "words")) {
            int len = zsh_array_len(self, "words");
            if (shift >= len) return 1;
            const char *rem[NTZSH_MAX_ARGS];
            int rcnt = 0;
            for (int k = shift + 1; k <= len && rcnt < NTZSH_MAX_ARGS - 1; k++) {
                rem[rcnt++] = zsh_array_get_elem(self, "words", k);
            }
            zsh_array_set(self, "words", rcnt, (char **)rem, false);
            cur -= shift;
            if (cur < 1) cur = 1;
            snprintf(cur_buf, sizeof(cur_buf), "%d", cur);
            SetEnvironmentVariableA("CURRENT", cur_buf);
        }
        return 0;
    }
    return 1;
}

int builtin_compquote(Shell *self, int argc, char **argv) {
    (void)self;
    for (int i = 1; i < argc; i++) {
        char val[NTZSH_MAX_INPUT] = {0};
        if (GetEnvironmentVariableA(argv[i], val, sizeof(val)) > 0) {
            char quoted[NTZSH_MAX_INPUT] = {0};
            size_t qi = 0;
            for (const char *p = val; *p && qi + 3 < sizeof(quoted); p++) {
                if (*p == ' ' || *p == '\t' || *p == '\'' || *p == '"' || *p == '\\') {
                    quoted[qi++] = '\\';
                }
                quoted[qi++] = *p;
            }
            quoted[qi] = '\0';
            SetEnvironmentVariableA(argv[i], quoted);
        }
    }
    return 0;
}

int builtin_tags(Shell *self, int argc, char **argv) {
    (void)self;
    char tags[NTZSH_MAX_INPUT] = {0};
    for (int i = 1; i < argc; i++) {
        if (i > 1) strncat(tags, " ", sizeof(tags) - strlen(tags) - 1);
        strncat(tags, argv[i], sizeof(tags) - strlen(tags) - 1);
    }
    SetEnvironmentVariableA("NTZSH_COMPSYS_TAGS", tags);
    return 0;
}

int builtin_requested(Shell *self, int argc, char **argv) {
    if (!self) return 1;
    int i = 1;
    while (i < argc && argv[i][0] == '-') {
        if (strcmp(argv[i], "-V") == 0 || strcmp(argv[i], "-J") == 0 ||
            strcmp(argv[i], "-X") == 0 || strcmp(argv[i], "-x") == 0) {
            i += 2;
        } else {
            i++;
        }
    }
    if (i >= argc) return 1;
    const char *tag = argv[i];
    char tags[NTZSH_MAX_INPUT] = {0};
    if (GetEnvironmentVariableA("NTZSH_COMPSYS_TAGS", tags, sizeof(tags)) > 0 && tags[0]) {
        bool found = false;
        char copy[NTZSH_MAX_INPUT];
        strncpy(copy, tags, sizeof(copy) - 1);
        copy[sizeof(copy) - 1] = '\0';
        char *tok = strtok(copy, " ");
        while (tok) {
            if (strcmp(tok, tag) == 0) { found = true; break; }
            tok = strtok(NULL, " ");
        }
        if (!found) return 1;
    }
    if (i + 3 < argc) {
        char cmd_line[NTZSH_MAX_INPUT] = {0};
        for (int j = i + 3; j < argc; j++) {
            if (j > i + 3) strncat(cmd_line, " ", sizeof(cmd_line) - strlen(cmd_line) - 1);
            strncat(cmd_line, argv[j], sizeof(cmd_line) - strlen(cmd_line) - 1);
        }
        return self->vptr->execute_line(self, cmd_line);
    }
    return 0;
}

static unsigned long long filetime_to_unix_secs(FILETIME ft) {
    unsigned long long t100ns = (((unsigned long long)ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    if (t100ns < 116444736000000000ULL) return 0;
    return (t100ns - 116444736000000000ULL) / 10000000ULL;
}

int builtin_zstat(Shell *self, int argc, char **argv) {
    if (!self) return 1;
    const char *hash_name = NULL;
    const char *arr_name = NULL;
    const char *field_only = NULL;
    const char *target = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-H") == 0 && i + 1 < argc) hash_name = argv[++i];
        else if (strcmp(argv[i], "-A") == 0 && i + 1 < argc) arr_name = argv[++i];
        else if (argv[i][0] == '+') field_only = argv[i] + 1;
        else target = argv[i];
    }
    if (!target) {
        fprintf(stderr, "zstat: usage: zstat [-H hash] [-A array] [+field] file\n");
        return 1;
    }

    char win_path[MAX_PATH];
    path_to_win32(target, win_path, sizeof(win_path));
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (!GetFileAttributesExA(win_path, GetFileExInfoStandard, &fad)) {
        fprintf(stderr, "zstat: cannot stat '%s'\n", target);
        return 1;
    }

    unsigned long long fsize = (((unsigned long long)fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
    unsigned long long mtime = filetime_to_unix_secs(fad.ftLastWriteTime);
    unsigned long long atime = filetime_to_unix_secs(fad.ftLastAccessTime);
    unsigned long long ctime = filetime_to_unix_secs(fad.ftCreationTime);
    bool is_dir = (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    bool is_ro = (fad.dwFileAttributes & FILE_ATTRIBUTE_READONLY) != 0;
    unsigned int mode = is_dir ? 040755 : (is_ro ? 0100444 : 0100644);

    char s_size[32], s_mtime[32], s_atime[32], s_ctime[32], s_mode[32];
    snprintf(s_size, sizeof(s_size), "%llu", fsize);
    snprintf(s_mtime, sizeof(s_mtime), "%llu", mtime);
    snprintf(s_atime, sizeof(s_atime), "%llu", atime);
    snprintf(s_ctime, sizeof(s_ctime), "%llu", ctime);
    snprintf(s_mode, sizeof(s_mode), "%u", mode);

    if (hash_name) {
        shell_assoc_declare(self, hash_name);
        shell_assoc_set(self, hash_name, "size", s_size);
        shell_assoc_set(self, hash_name, "mtime", s_mtime);
        shell_assoc_set(self, hash_name, "atime", s_atime);
        shell_assoc_set(self, hash_name, "ctime", s_ctime);
        shell_assoc_set(self, hash_name, "mode", s_mode);
        return 0;
    }
    if (arr_name) {
        char *vals[5] = { s_size, s_mtime, s_atime, s_ctime, s_mode };
        zsh_array_set(self, arr_name, 5, vals, false);
        return 0;
    }
    if (field_only) {
        if (strcmp(field_only, "size") == 0) printf("%s\n", s_size);
        else if (strcmp(field_only, "mtime") == 0) printf("%s\n", s_mtime);
        else if (strcmp(field_only, "atime") == 0) printf("%s\n", s_atime);
        else if (strcmp(field_only, "ctime") == 0) printf("%s\n", s_ctime);
        else if (strcmp(field_only, "mode") == 0) printf("%s\n", s_mode);
        return 0;
    }
    printf("size\t%s\nmode\t%s\nmtime\t%s\n", s_size, s_mode, s_mtime);
    return 0;
}

int builtin_compaudit(Shell *self, int argc, char **argv) {
    (void)argc; (void)argv;
    char dis[16] = {0};
    if (GetEnvironmentVariableA("ZSH_DISABLE_COMPFIX", dis, sizeof(dis)) > 0 &&
        (_stricmp(dis, "true") == 0 || strcmp(dis, "1") == 0)) {
        return 0;
    }
    ZshArray *fp = find_array(self, "fpath");
    if (!fp) return 0;

    BYTE everyone_buf[SECURITY_MAX_SID_SIZE];
    DWORD everyone_sz = sizeof(everyone_buf);
    bool have_everyone = CreateWellKnownSid(WinWorldSid, NULL, everyone_buf, &everyone_sz) != 0;

    int insecure = 0;
    for (int i = 0; i < fp->count; i++) {
        char win_dir[MAX_PATH];
        path_to_win32(fp->items[i], win_dir, sizeof(win_dir));
        PACL dacl = NULL;
        PSECURITY_DESCRIPTOR sd = NULL;
        if (GetNamedSecurityInfoA(win_dir, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                                  NULL, NULL, &dacl, NULL, &sd) == ERROR_SUCCESS) {
            if (dacl && have_everyone) {
                ACL_SIZE_INFORMATION info;
                if (GetAclInformation(dacl, &info, sizeof(info), AclSizeInformation)) {
                    for (DWORD a = 0; a < info.AceCount; a++) {
                        PACE_HEADER hdr = NULL;
                        if (GetAce(dacl, a, (LPVOID *)&hdr) && hdr->AceType == ACCESS_ALLOWED_ACE_TYPE) {
                            ACCESS_ALLOWED_ACE *ace = (ACCESS_ALLOWED_ACE *)hdr;
                            if (EqualSid((PSID)&ace->SidStart, everyone_buf) &&
                                (ace->Mask & (FILE_WRITE_DATA | FILE_APPEND_DATA | GENERIC_WRITE))) {
                                printf("%s\n", fp->items[i]);
                                insecure++;
                                break;
                            }
                        }
                    }
                }
            }
            if (sd) LocalFree(sd);
        }
    }
    return insecure ? 1 : 0;
}

typedef struct ZptySession {
    char name[64];
    HANDLE hProcess;
    HANDLE hStdinWrite;
    HANDLE hStdoutRead;
    struct ZptySession *next;
} ZptySession;

static ZptySession *g_zpty_sessions = NULL;

static ZptySession *find_zpty(const char *name) {
    for (ZptySession *s = g_zpty_sessions; s; s = s->next) {
        if (strcmp(s->name, name) == 0) return s;
    }
    return NULL;
}

int builtin_zpty(Shell *self, int argc, char **argv) {
    if (!self) return 1;
    bool del = false, list = false, write_mode = false, read_mode = false;
    int idx = 1;
    while (idx < argc && argv[idx][0] == '-') {
        if (strcmp(argv[idx], "-d") == 0) del = true;
        else if (strcmp(argv[idx], "-l") == 0) list = true;
        else if (strcmp(argv[idx], "-w") == 0) write_mode = true;
        else if (strcmp(argv[idx], "-r") == 0) read_mode = true;
        idx++;
    }
    if (argc == 1 || list) {
        for (ZptySession *s = g_zpty_sessions; s; s = s->next) {
            printf("%s\n", s->name);
        }
        return 0;
    }
    if (idx >= argc) return 1;
    const char *name = argv[idx++];

    if (del) {
        ZptySession **pp = &g_zpty_sessions;
        while (*pp) {
            if (strcmp((*pp)->name, name) == 0) {
                ZptySession *dead = *pp;
                *pp = dead->next;
                if (dead->hStdinWrite) CloseHandle(dead->hStdinWrite);
                if (dead->hStdoutRead) CloseHandle(dead->hStdoutRead);
                if (dead->hProcess) { TerminateProcess(dead->hProcess, 0); CloseHandle(dead->hProcess); }
                free(dead);
                return 0;
            }
            pp = &(*pp)->next;
        }
        return 1;
    }
    if (write_mode) {
        ZptySession *s = find_zpty(name);
        if (!s || !s->hStdinWrite) return 1;
        for (int i = idx; i < argc; i++) {
            DWORD w = 0;
            WriteFile(s->hStdinWrite, argv[i], (DWORD)strlen(argv[i]), &w, NULL);
            if (i + 1 < argc) WriteFile(s->hStdinWrite, " ", 1, &w, NULL);
        }
        DWORD w = 0;
        WriteFile(s->hStdinWrite, "\n", 1, &w, NULL);
        return 0;
    }
    if (read_mode) {
        ZptySession *s = find_zpty(name);
        if (!s || !s->hStdoutRead) return 1;
        char buf[NTZSH_MAX_INPUT] = {0};
        DWORD avail = 0, rd = 0;
        if (PeekNamedPipe(s->hStdoutRead, NULL, 0, NULL, &avail, NULL) && avail > 0) {
            DWORD to_read = (avail < sizeof(buf) - 1) ? avail : (DWORD)(sizeof(buf) - 1);
            ReadFile(s->hStdoutRead, buf, to_read, &rd, NULL);
            buf[rd] = '\0';
        }
        const char *var = (idx < argc) ? argv[idx] : "REPLY";
        SetEnvironmentVariableA(var, buf);
        if (self->call_stack) local_var_set(self, var, buf);
        return (rd > 0) ? 0 : 1;
    }

    if (idx >= argc || find_zpty(name)) return 1;
    char cmdline[NTZSH_MAX_INPUT] = {0};
    for (int i = idx; i < argc; i++) {
        if (i > idx) strncat(cmdline, " ", sizeof(cmdline) - strlen(cmdline) - 1);
        strncat(cmdline, argv[i], sizeof(cmdline) - strlen(cmdline) - 1);
    }
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    HANDLE hInR = NULL, hInW = NULL, hOutR = NULL, hOutW = NULL;
    if (!CreatePipe(&hInR, &hInW, &sa, 0) || !CreatePipe(&hOutR, &hOutW, &sa, 0)) {
        if (hInR) CloseHandle(hInR);
        if (hInW) CloseHandle(hInW);
        if (hOutR) CloseHandle(hOutR);
        if (hOutW) CloseHandle(hOutW);
        return 1;
    }
    SetHandleInformation(hInW, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(hOutR, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = hInR;
    si.hStdOutput = hOutW;
    si.hStdError = hOutW;
    ZeroMemory(&pi, sizeof(pi));

    if (!CreateProcessA(NULL, cmdline, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) {
        CloseHandle(hInR); CloseHandle(hInW);
        CloseHandle(hOutR); CloseHandle(hOutW);
        return 1;
    }
    CloseHandle(hInR);
    CloseHandle(hOutW);
    CloseHandle(pi.hThread);

    ZptySession *s = (ZptySession *)calloc(1, sizeof(ZptySession));
    if (!s) {
        CloseHandle(hInW); CloseHandle(hOutR);
        TerminateProcess(pi.hProcess, 0); CloseHandle(pi.hProcess);
        return 1;
    }
    strncpy(s->name, name, sizeof(s->name) - 1);
    s->hProcess = pi.hProcess;
    s->hStdinWrite = hInW;
    s->hStdoutRead = hOutR;
    s->next = g_zpty_sessions;
    g_zpty_sessions = s;
    return 0;
}

/* ========================================================================= */
/*                 PHASE 5: ZLE WIDGETS & OMZ HOOKS                          */
/* ========================================================================= */

int builtin_zle(Shell *self, int argc, char **argv) {
    if (!self) return 1;
    if (argc < 2 || strcmp(argv[1], "-l") == 0) {
        for (ZleWidget *w = self->zle_widgets; w; w = w->next) {
            printf("%s (%s)\n", w->name, w->func_name);
        }
        return 0;
    }
    if (strcmp(argv[1], "-N") == 0 && argc >= 3) {
        const char *wname = argv[2];
        const char *fname = (argc >= 4) ? argv[3] : wname;
        for (ZleWidget *w = self->zle_widgets; w; w = w->next) {
            if (strcmp(w->name, wname) == 0) {
                free(w->func_name);
                w->func_name = _strdup(fname);
                return 0;
            }
        }
        ZleWidget *w = (ZleWidget *)calloc(1, sizeof(ZleWidget));
        if (!w) return 1;
        w->name = _strdup(wname);
        w->func_name = _strdup(fname);
        w->next = self->zle_widgets;
        self->zle_widgets = w;
        return 0;
    }
    if (strcmp(argv[1], "reset-prompt") == 0 || strcmp(argv[1], "redisplay") == 0) {
        return 0;
    }
    return 0;
}

bool zsh_zle_invoke_widget(Shell *self, const char *widget_name,
                           char *buffer, int *cursor_pos, int *buf_len, size_t max_len) {
    if (!self || !widget_name) return false;
    ZleWidget *found = NULL;
    for (ZleWidget *w = self->zle_widgets; w; w = w->next) {
        if (strcmp(w->name, widget_name) == 0) { found = w; break; }
    }
    if (!found) return false;

    self->zle_active = true;
    strncpy(self->zle_buffer, buffer, sizeof(self->zle_buffer) - 1);
    self->zle_buffer[sizeof(self->zle_buffer) - 1] = '\0';
    self->zle_cursor = *cursor_pos;

    SetEnvironmentVariableA("BUFFER", buffer);
    SetEnvironmentVariableA("WIDGET", widget_name);
    SetEnvironmentVariableA("LASTWIDGET", self->zle_last_widget);
    char cur_str[16];
    snprintf(cur_str, sizeof(cur_str), "%d", *cursor_pos);
    SetEnvironmentVariableA("CURSOR", cur_str);

    char lbuf[NTZSH_MAX_INPUT] = {0};
    int cp = (*cursor_pos >= 0 && *cursor_pos <= *buf_len) ? *cursor_pos : *buf_len;
    memcpy(lbuf, buffer, (size_t)cp);
    lbuf[cp] = '\0';
    SetEnvironmentVariableA("LBUFFER", lbuf);
    SetEnvironmentVariableA("RBUFFER", buffer + cp);
    const char *km = self->keymap_vi ? (self->vi_insert_mode ? "viins" : "vicmd") : "main";
    SetEnvironmentVariableA("KEYMAP", km);

    self->vptr->execute_line(self, found->func_name);

    char new_buf[NTZSH_MAX_INPUT] = {0};
    if (GetEnvironmentVariableA("BUFFER", new_buf, sizeof(new_buf)) > 0) {
        strncpy(buffer, new_buf, max_len - 1);
        buffer[max_len - 1] = '\0';
        *buf_len = (int)strlen(buffer);
    }
    char new_cur[16] = {0};
    if (GetEnvironmentVariableA("CURSOR", new_cur, sizeof(new_cur)) > 0) {
        int nc = atoi(new_cur);
        if (nc < 0) nc = 0;
        if (nc > *buf_len) nc = *buf_len;
        *cursor_pos = nc;
    } else if (*cursor_pos > *buf_len) {
        *cursor_pos = *buf_len;
    }

    strncpy(self->zle_last_widget, widget_name, sizeof(self->zle_last_widget) - 1);
    self->zle_active = false;
    return true;
}

int builtin_add_zsh_hook(Shell *self, int argc, char **argv) {
    if (!self || argc < 3) return 1;
    bool del = false;
    int idx = 1;
    if (strcmp(argv[idx], "-d") == 0) { del = true; idx++; }
    if (idx + 1 >= argc) return 1;
    char arr_name[64];
    snprintf(arr_name, sizeof(arr_name), "%s_functions", argv[idx]);
    const char *fn = argv[idx + 1];

    ZshArray *a = get_or_create_array(self, arr_name);
    if (!a) return 1;
    if (del) {
        for (int i = 0; i < a->count; i++) {
            if (strcmp(a->items[i], fn) == 0) {
                free(a->items[i]);
                for (int j = i; j < a->count - 1; j++) a->items[j] = a->items[j + 1];
                a->count--;
                break;
            }
        }
    } else {
        for (int i = 0; i < a->count; i++) {
            if (strcmp(a->items[i], fn) == 0) return 0;
        }
        array_push_item(a, fn);
    }
    sync_array_to_env(self, a);
    return 0;
}

void zsh_run_hook_array(Shell *self, const char *hook_array_name, const char *arg) {
    if (!self || !hook_array_name) return;
    ZshArray *a = find_array(self, hook_array_name);
    if (!a) return;
    for (int i = 0; i < a->count; i++) {
        char cmd[NTZSH_MAX_INPUT];
        if (arg && *arg) snprintf(cmd, sizeof(cmd), "%s \"%s\"", a->items[i], arg);
        else snprintf(cmd, sizeof(cmd), "%s", a->items[i]);
        self->vptr->execute_line(self, cmd);
    }
}

/* ========================================================================= */
/*          PHASE 6: EXTENDED GLOBBING (RECURSIVE, ~EXCL, QUALIFIERS)        */
/* ========================================================================= */

typedef struct OmzGlobMatch {
    char name[MAX_PATH];
    FILETIME mtime;
} OmzGlobMatch;

static int omz_glob_cmp_mtime_desc(const void *a, const void *b) {
    const OmzGlobMatch *ga = (const OmzGlobMatch *)a;
    const OmzGlobMatch *gb = (const OmzGlobMatch *)b;
    LONG r = CompareFileTime(&gb->mtime, &ga->mtime);
    if (r != 0) return (int)r;
    return _stricmp(ga->name, gb->name);
}

static void collect_recursive_glob(const char *base_dir, const char *file_pat,
                                   bool only_files, bool only_dirs,
                                   const char *excl_pat,
                                   OmzGlobMatch *matches, int *mcount, int max_matches, int depth) {
    if (depth > 16 || *mcount >= max_matches) return;
    char search_dir[MAX_PATH];
    char win_dir[MAX_PATH];
    if (base_dir && *base_dir) {
        path_to_win32(base_dir, win_dir, sizeof(win_dir));
        snprintf(search_dir, sizeof(search_dir), "%s\\*", win_dir);
    } else {
        strcpy(search_dir, "*");
    }

    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(search_dir, &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;
    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
        bool is_dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        char rel_path[MAX_PATH];
        if (base_dir && *base_dir) snprintf(rel_path, sizeof(rel_path), "%s/%s", base_dir, fd.cFileName);
        else snprintf(rel_path, sizeof(rel_path), "%s", fd.cFileName);

        if (zsh_glob_match_pattern(file_pat, fd.cFileName) &&
            (!excl_pat || !zsh_glob_match_pattern(excl_pat, rel_path)) &&
            (!only_files || !is_dir) && (!only_dirs || is_dir)) {
            if (*mcount < max_matches) {
                strncpy(matches[*mcount].name, rel_path, MAX_PATH - 1);
                matches[*mcount].name[MAX_PATH - 1] = '\0';
                matches[*mcount].mtime = fd.ftLastWriteTime;
                (*mcount)++;
            }
        }
        if (is_dir) {
            collect_recursive_glob(rel_path, file_pat, only_files, only_dirs, excl_pat,
                                   matches, mcount, max_matches, depth + 1);
        }
    } while (FindNextFileA(hFind, &fd) && *mcount < max_matches);
    FindClose(hFind);
}

static int omz_glob_cmp_mtime_asc(const void *a, const void *b) {
    return -omz_glob_cmp_mtime_desc(a, b);
}

static int omz_glob_cmp_name_asc(const void *a, const void *b) {
    const OmzGlobMatch *ma = (const OmzGlobMatch *)a;
    const OmzGlobMatch *mb = (const OmzGlobMatch *)b;
    return _stricmp(ma->name, mb->name);
}

static int omz_glob_cmp_name_desc(const void *a, const void *b) {
    return -omz_glob_cmp_name_asc(a, b);
}

void zsh_expand_globs_argv(Shell *self, int *argc, char **argv, char **out_pool) {
    (void)self;
    char *new_argv[NTZSH_MAX_ARGS];
    int new_argc = 0;
    int pool_idx = 0;
    char *pool = NULL;
    *out_pool = NULL;

    for (int i = 0; i < *argc && new_argc < NTZSH_MAX_ARGS - 1; i++) {
        const char *arg = argv[i];
        if (i == 0 || (!strchr(arg, '*') && !strchr(arg, '?'))) {
            new_argv[new_argc++] = argv[i];
            continue;
        }

        size_t len = strlen(arg);
        bool only_files = false, only_dirs = false, nullglob = false;
        bool sort_mtime = false, sort_mtime_asc = false, sort_name = false, sort_name_desc = false, first_only = false;
        const char *lp = (len >= 4 && arg[len - 1] == ')') ? strrchr(arg, '(') : NULL;
        size_t body_len = len;
        if (lp && (memchr(arg, '*', (size_t)(lp - arg)) || memchr(arg, '?', (size_t)(lp - arg)))) {
            char qual[64] = {0};
            size_t qlen = (size_t)(arg + len - 1 - (lp + 1));
            if (qlen > 0 && qlen < sizeof(qual)) {
                memcpy(qual, lp + 1, qlen);
                only_files = (strchr(qual, '.') != NULL);
                only_dirs = (strchr(qual, '/') != NULL);
                nullglob = (strchr(qual, 'N') != NULL);
                sort_mtime = (strstr(qual, "om") != NULL);
                sort_mtime_asc = (strstr(qual, "Om") != NULL);
                sort_name = (strstr(qual, "on") != NULL);
                sort_name_desc = (strstr(qual, "On") != NULL);
                first_only = (strstr(qual, "[1]") != NULL);
                if (only_files || only_dirs || nullglob || sort_mtime || sort_mtime_asc || sort_name || sort_name_desc || first_only) {
                    body_len = (size_t)(lp - arg);
                }
            }
        }

        char pat[MAX_PATH] = {0};
        if (body_len >= sizeof(pat)) body_len = sizeof(pat) - 1;
        memcpy(pat, arg, body_len);
        pat[body_len] = '\0';

        const char *wild = strpbrk(pat, "*?");
        char *tilde = wild ? strchr((char *)wild, '~') : NULL;
        const char *excl_pat = NULL;
        if (tilde) {
            *tilde = '\0';
            excl_pat = tilde + 1;
        }

        bool has_qual_or_rec = (body_len < len) || (strstr(pat, "**/") != NULL) || (excl_pat != NULL);
        if (!has_qual_or_rec) {
            new_argv[new_argc++] = argv[i];
            continue;
        }

        OmzGlobMatch *matches = (OmzGlobMatch *)calloc(128, sizeof(OmzGlobMatch));
        if (!matches) { new_argv[new_argc++] = argv[i]; continue; }
        int mcount = 0;

        char *rec = strstr(pat, "**/");
        if (rec) {
            *rec = '\0';
            const char *base = (pat[0] != '\0') ? pat : "";
            size_t blen = strlen(base);
            char base_clean[MAX_PATH];
            strncpy(base_clean, base, sizeof(base_clean) - 1);
            base_clean[sizeof(base_clean) - 1] = '\0';
            if (blen > 0 && (base_clean[blen - 1] == '/' || base_clean[blen - 1] == '\\')) {
                base_clean[blen - 1] = '\0';
            }
            const char *fpat = rec + 3;
            if (!*fpat) fpat = "*";
            collect_recursive_glob(base_clean, fpat, only_files, only_dirs, excl_pat,
                                   matches, &mcount, 128, 0);
        } else {
            char win_pat[MAX_PATH];
            path_to_win32(pat, win_pat, sizeof(win_pat));
            char dir_prefix[MAX_PATH] = {0};
            const char *slash = strrchr(pat, '/');
            const char *bslash = strrchr(pat, '\\');
            const char *sep = (slash && bslash) ? ((slash > bslash) ? slash : bslash) : (slash ? slash : bslash);
            if (sep) {
                size_t dlen = (size_t)(sep - pat + 1);
                if (dlen < sizeof(dir_prefix)) memcpy(dir_prefix, pat, dlen);
            }
            WIN32_FIND_DATAA fd;
            HANDLE hFind = FindFirstFileA(win_pat, &fd);
            if (hFind != INVALID_HANDLE_VALUE) {
                do {
                    if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
                    bool is_dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                    if (only_files && is_dir) continue;
                    if (only_dirs && !is_dir) continue;
                    char full_m[MAX_PATH];
                    snprintf(full_m, sizeof(full_m), "%s%s", dir_prefix, fd.cFileName);
                    if (excl_pat && zsh_glob_match_pattern(excl_pat, full_m)) continue;
                    if (mcount < 128) {
                        strncpy(matches[mcount].name, full_m, MAX_PATH - 1);
                        matches[mcount].mtime = fd.ftLastWriteTime;
                        mcount++;
                    }
                } while (FindNextFileA(hFind, &fd));
                FindClose(hFind);
            }
        }

        if (mcount == 0) {
            free(matches);
            if (!nullglob) new_argv[new_argc++] = argv[i];
            continue;
        }
        if (sort_mtime && mcount > 1) {
            qsort(matches, (size_t)mcount, sizeof(OmzGlobMatch), omz_glob_cmp_mtime_desc);
        } else if (sort_mtime_asc && mcount > 1) {
            qsort(matches, (size_t)mcount, sizeof(OmzGlobMatch), omz_glob_cmp_mtime_asc);
        } else if (sort_name && mcount > 1) {
            qsort(matches, (size_t)mcount, sizeof(OmzGlobMatch), omz_glob_cmp_name_asc);
        } else if (sort_name_desc && mcount > 1) {
            qsort(matches, (size_t)mcount, sizeof(OmzGlobMatch), omz_glob_cmp_name_desc);
        }
        if (!pool) {
            pool = (char *)calloc(NTZSH_MAX_ARGS, MAX_PATH);
            *out_pool = pool;
        }
        int take = first_only ? 1 : mcount;
        for (int m = 0; pool && m < take && new_argc < NTZSH_MAX_ARGS - 1 && pool_idx < NTZSH_MAX_ARGS; m++) {
            char *slot = pool + (size_t)pool_idx * MAX_PATH;
            strncpy(slot, matches[m].name, MAX_PATH - 1);
            slot[MAX_PATH - 1] = '\0';
            new_argv[new_argc++] = slot;
            pool_idx++;
        }
        free(matches);
    }

    for (int i = 0; i < new_argc; i++) argv[i] = new_argv[i];
    argv[new_argc] = NULL;
    *argc = new_argc;
}

void zsh_omz_destroy(Shell *self) {
    if (!self) return;
    while (self->zsh_arrays) {
        ZshArray *n = self->zsh_arrays->next;
        free(self->zsh_arrays->name);
        for (int i = 0; i < self->zsh_arrays->count; i++) free(self->zsh_arrays->items[i]);
        free(self->zsh_arrays->items);
        free(self->zsh_arrays);
        self->zsh_arrays = n;
    }
    while (self->autoloads) {
        AutoloadEntry *n = self->autoloads->next;
        free(self->autoloads->name);
        free(self->autoloads);
        self->autoloads = n;
    }
    while (self->zstyles) {
        ZstyleEntry *n = self->zstyles->next;
        free(self->zstyles->pattern);
        free(self->zstyles->style);
        for (int i = 0; i < self->zstyles->value_count; i++) free(self->zstyles->values[i]);
        free(self->zstyles->values);
        free(self->zstyles);
        self->zstyles = n;
    }
    while (self->zle_widgets) {
        ZleWidget *n = self->zle_widgets->next;
        free(self->zle_widgets->name);
        free(self->zle_widgets->func_name);
        free(self->zle_widgets);
        self->zle_widgets = n;
    }
    zsh_compadd_clear(self);
    free(self->compadd_items);
    self->compadd_items = NULL;
    self->compadd_cap = 0;
}

int builtin_strftime(Shell *self, int argc, char **argv) {
    (void)self;
    const char *save_var = NULL;
    int idx = 1;
    if (idx + 1 < argc && strcmp(argv[idx], "-s") == 0) {
        save_var = argv[idx + 1];
        idx += 2;
    }
    if (idx >= argc) {
        fprintf(stderr, "usage: strftime [-s var] format [epoch_seconds]\n");
        return 1;
    }
    const char *fmt = argv[idx++];
    time_t t = (idx < argc) ? (time_t)_strtoi64(argv[idx], NULL, 10) : time(NULL);
    struct tm *tm_info = localtime(&t);
    char out[256] = {0};
    if (!tm_info || strftime(out, sizeof(out), fmt, tm_info) == 0) {
        if (fmt[0] != '\0') return 1;
    }
    if (save_var) {
        SetEnvironmentVariableA(save_var, out);
    } else {
        printf("%s\n", out);
        fflush(stdout);
    }
    return 0;
}

typedef struct ZparseSpec {
    char opt[64];
    bool takes_arg;
    char target_arr[64];
} ZparseSpec;

int builtin_zparseopts(Shell *self, int argc, char **argv) {
    if (!self) return 1;
    bool delete_matched = false;
    bool keep_array = false;
    const char *assoc_name = NULL;
    const char *array_name = NULL;

    int i = 1;
    while (i < argc && argv[i][0] == '-') {
        if (strcmp(argv[i], "--") == 0) { i++; break; }
        if (strcmp(argv[i], "-D") == 0) delete_matched = true;
        else if (strcmp(argv[i], "-E") == 0 || strcmp(argv[i], "-F") == 0 || strcmp(argv[i], "-M") == 0) { /* accepted */ }
        else if (strcmp(argv[i], "-K") == 0) keep_array = true;
        else if (strcmp(argv[i], "-A") == 0 && i + 1 < argc) assoc_name = argv[++i];
        else if (strcmp(argv[i], "-a") == 0 && i + 1 < argc) array_name = argv[++i];
        i++;
    }

    ZparseSpec specs[64];
    int spec_count = 0;
    for (; i < argc && spec_count < 64; i++) {
        const char *s = argv[i];
        ZparseSpec *sp = &specs[spec_count];
        memset(sp, 0, sizeof(*sp));
        const char *eq = strchr(s, '=');
        size_t opt_len = eq ? (size_t)(eq - s) : strlen(s);
        if (eq) {
            snprintf(sp->target_arr, sizeof(sp->target_arr), "%s", eq + 1);
        }
        char raw_opt[64] = {0};
        if (opt_len >= sizeof(raw_opt)) opt_len = sizeof(raw_opt) - 1;
        memcpy(raw_opt, s, opt_len);
        raw_opt[opt_len] = '\0';
        size_t rlen = strlen(raw_opt);
        if (rlen > 0 && raw_opt[rlen - 1] == ':') {
            sp->takes_arg = true;
            raw_opt[--rlen] = '\0';
        }
        if (rlen > 0 && (raw_opt[rlen - 1] == '+' || raw_opt[rlen - 1] == ':')) {
            raw_opt[--rlen] = '\0';
        }
        snprintf(sp->opt, sizeof(sp->opt), "%s", raw_opt);
        if (sp->opt[0]) spec_count++;
    }

    if (assoc_name) shell_assoc_declare(self, assoc_name);
    if (array_name && !keep_array) zsh_array_set(self, array_name, 0, NULL, false);

    int pos_argc = 0;
    char **pos_argv = NULL;
    if (self->call_stack && self->call_stack->argc > 0) {
        pos_argc = self->call_stack->argc;
        pos_argv = self->call_stack->argv;
    } else if (self->script_argc > 1 && self->script_argv) {
        pos_argc = self->script_argc - 1;
        pos_argv = self->script_argv + 1;
    }
    if (!pos_argv || pos_argc <= 0) return 0;

    char *kept[NTZSH_MAX_ARGS];
    int kept_cnt = 0;
    char *matched_arr[NTZSH_MAX_ARGS];
    int matched_cnt = 0;

    for (int a = 0; a < pos_argc; a++) {
        const char *arg = pos_argv[a];
        if (strcmp(arg, "--") == 0) {
            if (delete_matched) {
                for (int r = a; r < pos_argc && kept_cnt < NTZSH_MAX_ARGS - 1; r++) {
                    kept[kept_cnt++] = pos_argv[r];
                }
            }
            break;
        }
        bool matched = false;
        if (arg[0] == '-' && arg[1] != '\0') {
            const char *name = arg + 1;
            for (int s = 0; s < spec_count; s++) {
                size_t olen = strlen(specs[s].opt);
                if (strcmp(name, specs[s].opt) == 0 ||
                    (specs[s].takes_arg && strncmp(name, specs[s].opt, olen) == 0 && name[olen] == '=')) {
                    matched = true;
                    const char *val = "";
                    char flag_key[72];
                    snprintf(flag_key, sizeof(flag_key), "-%s", specs[s].opt);
                    if (specs[s].takes_arg) {
                        if (name[olen] == '=') {
                            val = name + olen + 1;
                        } else if (a + 1 < pos_argc) {
                            val = pos_argv[++a];
                        }
                    }
                    if (assoc_name) {
                        shell_assoc_set(self, assoc_name, flag_key, val);
                    }
                    if (array_name && matched_cnt < NTZSH_MAX_ARGS - 2) {
                        matched_arr[matched_cnt++] = _strdup(flag_key);
                        if (specs[s].takes_arg) matched_arr[matched_cnt++] = _strdup(val);
                    }
                    if (specs[s].target_arr[0]) {
                        char *items[2] = { (char *)flag_key, (char *)val };
                        zsh_array_append(self, specs[s].target_arr, specs[s].takes_arg ? 2 : 1, items);
                    }
                    break;
                }
            }
        }
        if (!matched && delete_matched && kept_cnt < NTZSH_MAX_ARGS - 1) {
            kept[kept_cnt++] = pos_argv[a];
        }
    }

    if (array_name) {
        zsh_array_set(self, array_name, matched_cnt, matched_arr, false);
    }
    for (int m = 0; m < matched_cnt; m++) free(matched_arr[m]);

    if (delete_matched && self->call_stack && self->call_stack->argv) {
        for (int k = 0; k < kept_cnt; k++) {
            self->call_stack->argv[k] = kept[k];
        }
        self->call_stack->argc = kept_cnt;
    }
    return 0;
}
