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
    if (idx1 < 1 || idx1 > 65536) return;
    ZshArray *a = get_or_create_array(self, name);
    if (!a) return;
    if (idx1 > a->cap) {
        int new_cap = a->cap ? a->cap : 16;
        while (new_cap < idx1) {
            if (new_cap > 65536 / 2) {
                new_cap = idx1;
                break;
            }
            new_cap *= 2;
        }
        char **grown = (char **)realloc(a->items, (size_t)new_cap * sizeof(char *));
        if (!grown) return;
        a->items = grown;
        a->cap = new_cap;
    }
    while (a->count < idx1) {
        char *empty = _strdup("");
        if (!empty) return;
        a->items[a->count++] = empty;
    }
    char *dup = _strdup(val ? val : "");
    if (!dup) return;
    free(a->items[idx1 - 1]);
    a->items[idx1 - 1] = dup;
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

static bool is_safe_autoload_name(const char *name) {
    if (!name || !*name) return false;
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) return false;
    for (const char *p = name; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (!(isalnum(c) || c == '_' || c == '-' || c == '.')) return false;
    }
    return true;
}

static void register_autoload(Shell *self, const char *name, bool ksh_style) {
    if (!self || !is_safe_autoload_name(name)) return;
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
    if (!self || !is_safe_autoload_name(name) || !zsh_autoload_is_registered(self, name)) return false;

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
    char *body_copy = _strdup(body);
    char *argv_node[2] = { body_copy, NULL };
    ASTNode *fn_node = body_copy ? ast_create_cmd(argv_node, 1) : NULL;
    if (!fn_node) {
        free(body_copy);
        free(script);
        *out_rc = 1;
        return true;
    }
    func_table_set(self, name, fn_node);
    free(script);

    if (!call_frame_push(self, argc - 1, argv + 1)) {
        free(body_copy);
        *out_rc = 1;
        return true;
    }
    *out_rc = ast_execute_script(self, body_copy);
    free(body_copy);
    self->is_returning = false;
    call_frame_pop(self);
    return true;
}

/* ========================================================================= */
/*               PHASE 4: ZSTYLE, COMPADD & COMPSYS CORE                     */
/* ========================================================================= */

static bool zsh_glob_match_internal(const char *pat, const char *str, bool icase) {
    if (!pat || !str) return false;
    if (strncmp(pat, "(#i)", 4) == 0) {
        return zsh_glob_match_internal(pat + 4, str, true);
    }
    if (pat[0] == '^' && pat[1] != '\0') {
        return !zsh_glob_match_internal(pat + 1, str, icase);
    }
    const char *star_pat = NULL;
    const char *star_str = NULL;
    while (*str) {
        if (*pat == '*') {
            while (*pat == '*') pat++;
            if (*pat == '\0') return true;
            star_pat = pat;
            star_str = str;
        } else if (*pat == '?' || (icase ? (tolower((unsigned char)*pat) == tolower((unsigned char)*str)) : (*pat == *str))) {
            pat++;
            str++;
        } else if (star_pat) {
            pat = star_pat;
            str = ++star_str;
        } else {
            return false;
        }
    }
    while (*pat == '*') pat++;
    return *pat == '\0';
}

bool zsh_glob_match_pattern(const char *pat, const char *str) {
    return zsh_glob_match_internal(pat, str, false);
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
            if (e->value_count > 0 && !e->values) { e->value_count = 0; return 1; }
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
    if (!e->pattern || !e->style || (e->value_count > 0 && !e->values)) {
        free(e->pattern); free(e->style); free(e->values); free(e);
        return 1;
    }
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
    if (shell_assoc_is_declared(self, "compstate")) {
        shell_assoc_set(self, "compstate", "nmatches", "0");
        shell_assoc_set(self, "compstate", "unambiguous", "");
        shell_assoc_set(self, "compstate", "exact", "");
    }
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

    /* Update compstate[unambiguous] (LCP) and compstate[exact] */
    char unamb[NTZSH_MAX_INPUT] = {0};
    if (self->compadd_count == 1) {
        strncpy(unamb, word, sizeof(unamb) - 1);
    } else if (self->compadd_count > 1) {
        const char *prev_u = shell_assoc_get(self, "compstate", "unambiguous");
        if (prev_u) {
            size_t k = 0;
            while (prev_u[k] && word[k] && prev_u[k] == word[k] && k + 1 < sizeof(unamb)) {
                unamb[k] = word[k];
                k++;
            }
            unamb[k] = '\0';
        }
    }
    shell_assoc_set(self, "compstate", "unambiguous", unamb);

    char pfx[NTZSH_MAX_INPUT] = {0};
    if (GetEnvironmentVariableA("PREFIX", pfx, sizeof(pfx)) > 0 && pfx[0] && strcmp(pfx, word) == 0) {
        shell_assoc_set(self, "compstate", "exact", "accept");
    }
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
    shell_assoc_set(self, "compstate", "list", "ambiguous");
    shell_assoc_set(self, "compstate", "nmatches", "0");
    shell_assoc_set(self, "compstate", "context", "command");
    shell_assoc_set(self, "compstate", "exact", "");
    shell_assoc_set(self, "compstate", "to_end", "match");
    shell_assoc_set(self, "compstate", "old_list", "");
    shell_assoc_set(self, "compstate", "restore", "auto");
    shell_assoc_set(self, "compstate", "quoting", "");
    shell_assoc_set(self, "compstate", "quote", "");
    shell_assoc_set(self, "compstate", "unambiguous", "");
    shell_assoc_set(self, "compstate", "pattern_match", "*");
    shell_assoc_set(self, "compstate", "vared", "");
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

int builtin_compctl(Shell *self, int argc, char **argv) {
    if (!self) return 1;
    if (argc < 2 || strcmp(argv[1], "-L") == 0) {
        const char *filter = (argc >= 3) ? argv[2] : NULL;
        for (int i = 0; i < self->compdef_count; i++) {
            if (!filter || strcmp(self->compdefs[i].cmd, filter) == 0) {
                printf("compctl -s '%s' %s\n", self->compdefs[i].words, self->compdefs[i].cmd);
            }
        }
        return 0;
    }

    char words_spec[512] = {0};
    int cmd_start = argc;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-k") == 0 && i + 1 < argc) {
            ZshArray *arr = find_array(self, argv[++i]);
            if (arr) {
                for (int k = 0; k < arr->count; k++) {
                    if (words_spec[0]) strncat(words_spec, " ", sizeof(words_spec) - strlen(words_spec) - 1);
                    strncat(words_spec, arr->items[k], sizeof(words_spec) - strlen(words_spec) - 1);
                }
            }
        } else if (strcmp(a, "-s") == 0 && i + 1 < argc) {
            if (words_spec[0]) strncat(words_spec, " ", sizeof(words_spec) - strlen(words_spec) - 1);
            strncat(words_spec, argv[++i], sizeof(words_spec) - strlen(words_spec) - 1);
        } else if (strcmp(a, "-K") == 0 && i + 1 < argc) {
            snprintf(words_spec, sizeof(words_spec), ":%s", argv[++i]);
        } else if (strcmp(a, "-g") == 0 && i + 1 < argc) {
            snprintf(words_spec, sizeof(words_spec), ":_files -g %s", argv[++i]);
        } else if (strcmp(a, "-f") == 0) {
            snprintf(words_spec, sizeof(words_spec), ":_files");
        } else if (strcmp(a, "-/") == 0) {
            snprintf(words_spec, sizeof(words_spec), ":_files -/");
        } else if (strcmp(a, "-c") == 0 || strcmp(a, "-v") == 0 || strcmp(a, "-e") == 0 ||
                   strcmp(a, "-u") == 0 || strcmp(a, "-T") == 0) {
            /* Accepted legacy compctl flags */
        } else if (strcmp(a, "--") == 0) {
            cmd_start = i + 1;
            break;
        } else if (a[0] != '-') {
            cmd_start = i;
            break;
        }
    }

    for (int i = cmd_start; i < argc; i++) {
        shell_set_compdef(self, argv[i], words_spec);
    }
    return 0;
}

int builtin_describe(Shell *self, int argc, char **argv) {
    if (!self) return 1;
    int idx = 1;
    while (idx < argc && argv[idx][0] == '-') {
        if ((strcmp(argv[idx], "-t") == 0 || strcmp(argv[idx], "-V") == 0 ||
             strcmp(argv[idx], "-J") == 0 || strcmp(argv[idx], "-o") == 0) && idx + 1 < argc) {
            idx += 2;
        } else {
            idx++;
        }
    }
    if (idx + 1 >= argc) return 1;
    /* _describe 'desc' arr_name [desc2 arr2 ...] */
    int matched_any = 0;
    while (idx + 1 < argc) {
        ZshArray *a = find_array(self, argv[idx + 1]);
        if (a) {
            matched_any = 1;
            for (int i = 0; i < a->count; i++) {
                const char *item = a->items[i];
                if (!item) continue;
                /* Split on first unescaped ':' */
                const char *colon = NULL;
                for (const char *p = item; *p; p++) {
                    if (*p == '\\' && *(p + 1) == ':') { p++; continue; }
                    if (*p == ':') { colon = p; break; }
                }
                char key[256];
                size_t ki = 0;
                const char *end_k = colon ? colon : (item + strlen(item));
                for (const char *p = item; p < end_k && ki + 1 < sizeof(key); p++) {
                    if (*p == '\\' && *(p + 1) == ':') p++;
                    key[ki++] = *p;
                }
                key[ki] = '\0';
                compadd_push(self, key, (colon && colon[1]) ? (colon + 1) : NULL);
            }
        }
        idx += 2;
        if (idx < argc && strcmp(argv[idx], "--") == 0) idx++;
    }
    return matched_any ? 0 : 1;
}

static void arguments_exec_action(Shell *self, const char *action, bool set_ctx, bool *state_triggered) {
    if (!action || !*action) return;
    while (*action == ' ' || *action == '\t') action++;
    if (strncmp(action, "->", 2) == 0) {
        const char *st = action + 2;
        while (*st == ' ' || *st == '\t') st++;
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
            if (set_ctx) {
                SetEnvironmentVariableA("context", state_name);
                if (self->call_stack) local_var_set(self, "context", state_name);
            }
            if (state_triggered) *state_triggered = true;
        }
    } else if (action[0] == '(' && action[1] == '(') {
        /* ((w1\:d1 w2\:d2)) */
        char buf[NTZSH_MAX_INPUT];
        strncpy(buf, action + 2, sizeof(buf) - 1);
        buf[sizeof(buf) - 1] = '\0';
        size_t bl = strlen(buf);
        if (bl >= 2 && buf[bl - 1] == ')' && buf[bl - 2] == ')') buf[bl - 2] = '\0';
        char *sp = NULL;
        char *tok = strtok_s(buf, " \t", &sp);
        while (tok) {
            char *c = strstr(tok, "\\:");
            if (c) {
                *c = '\0';
                compadd_push(self, tok, c + 2);
            } else {
                compadd_push(self, tok, NULL);
            }
            tok = strtok_s(NULL, " \t", &sp);
        }
    } else if (action[0] == '(') {
        /* (word1 word2 ...) */
        char buf[NTZSH_MAX_INPUT];
        strncpy(buf, action + 1, sizeof(buf) - 1);
        buf[sizeof(buf) - 1] = '\0';
        char *rp = strrchr(buf, ')');
        if (rp) *rp = '\0';
        char *sp = NULL;
        char *tok = strtok_s(buf, " \t", &sp);
        while (tok) {
            compadd_push(self, tok, NULL);
            tok = strtok_s(NULL, " \t", &sp);
        }
    } else if (action[0] != ' ') {
        /* Function or command action e.g. _files */
        char buf[NTZSH_MAX_INPUT];
        strncpy(buf, action, sizeof(buf) - 1);
        buf[sizeof(buf) - 1] = '\0';
        char *a_argv[32];
        int a_argc = 0;
        char *sp = NULL;
        char *tok = strtok_s(buf, " \t", &sp);
        while (tok && a_argc < 31) {
            a_argv[a_argc++] = tok;
            tok = strtok_s(NULL, " \t", &sp);
        }
        if (a_argc > 0) shell_execute_argv(self, a_argc, a_argv);
    }
}

int builtin_arguments(Shell *self, int argc, char **argv) {
    if (!self) return 1;
    bool set_context = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-C") == 0) { set_context = true; continue; }
        if (strcmp(argv[i], "-s") == 0 || strcmp(argv[i], "-S") == 0) continue;
    }

    char cur_buf[32] = {0};
    GetEnvironmentVariableA("CURRENT", cur_buf, sizeof(cur_buf));
    int current_idx = cur_buf[0] ? atoi(cur_buf) : 0;

    /* Populate $opt_args (assoc) and $line (1-based array) from $words */
    shell_assoc_declare(self, "opt_args");
    ZshArray *warr = find_array(self, "words");
    char *pos_args[NTZSH_MAX_ARGS];
    int pos_cnt = 0;
    const char *prev_word = "";
    const char *cur_word = "";
    if (warr && warr->count > 0) {
        if (current_idx <= 0) current_idx = warr->count;
        if (current_idx >= 2 && current_idx - 1 <= warr->count) {
            prev_word = warr->items[current_idx - 2];
        }
        if (current_idx >= 1 && current_idx <= warr->count) {
            cur_word = warr->items[current_idx - 1];
        }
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

    int active_pos = (cur_word && cur_word[0] == '-') ? 0 : (pos_cnt > 0 ? pos_cnt : 1);
    if (set_context && active_pos > 0) {
        char ctx_buf[64];
        snprintf(ctx_buf, sizeof(ctx_buf), "argument-%d", active_pos);
        SetEnvironmentVariableA("context", ctx_buf);
        if (self->call_stack) local_var_set(self, "context", ctx_buf);
    }

    bool state_triggered = false;
    bool opt_arg_matched = false;

    for (int i = 1; i < argc; i++) {
        const char *spec = argv[i];
        if (strcmp(spec, "-C") == 0 || strcmp(spec, "-s") == 0 || strcmp(spec, "-S") == 0 || strcmp(spec, "--") == 0) {
            continue;
        }
        /* Parse and enforce leading exclusion list: (-a -b) */
        bool excluded = false;
        if (spec[0] == '(') {
            const char *rp = strchr(spec, ')');
            if (rp) {
                if (warr && warr->count > 1 && rp > spec + 1) {
                    char excl_buf[256] = {0};
                    size_t elen = (size_t)(rp - (spec + 1));
                    if (elen >= sizeof(excl_buf)) elen = sizeof(excl_buf) - 1;
                    memcpy(excl_buf, spec + 1, elen);
                    char *sp = NULL;
                    char *ex = strtok_s(excl_buf, " \t", &sp);
                    while (ex && !excluded) {
                        for (int wi = 1; wi < warr->count && wi != current_idx; wi++) {
                            if (warr->items[wi] && strcmp(warr->items[wi], ex) == 0) {
                                excluded = true;
                                break;
                            }
                        }
                        ex = strtok_s(NULL, " \t", &sp);
                    }
                }
                spec = rp + 1;
            }
        }
        if (excluded) continue;
        if (spec[0] == '*') {
            spec++;
            if (spec[0] == ':' && spec[1] == ':') spec += 2;
        }

        if (spec[0] == '-') {
            const char *lb = strchr(spec, '[');
            const char *rb = lb ? strchr(lb + 1, ']') : NULL;
            const char *col = strchr(spec, ':');
            size_t opt_len = lb ? (size_t)(lb - spec) : (col ? (size_t)(col - spec) : strlen(spec));
            if (opt_len > 0 && (spec[opt_len - 1] == '+' || spec[opt_len - 1] == '=' || spec[opt_len - 1] == '-')) {
                opt_len--;
            }
            char opt[128] = {0};
            if (opt_len >= sizeof(opt)) opt_len = sizeof(opt) - 1;
            memcpy(opt, spec, opt_len);
            opt[opt_len] = '\0';

            /* Check if previous word is this option expecting an argument */
            if (prev_word && opt[0] && strcmp(prev_word, opt) == 0 && col) {
                const char *col2 = strchr(col + 1, ':');
                if (col2 && col2[1]) {
                    opt_arg_matched = true;
                    arguments_exec_action(self, col2 + 1, set_context, &state_triggered);
                }
            }

            char desc[128] = {0};
            if (lb && rb && rb > lb + 1) {
                size_t dlen = (size_t)(rb - (lb + 1));
                if (dlen >= sizeof(desc)) dlen = sizeof(desc) - 1;
                memcpy(desc, lb + 1, dlen);
                desc[dlen] = '\0';
            }
            compadd_push(self, opt, desc[0] ? desc : NULL);
        } else if (!opt_arg_matched && (isdigit((unsigned char)spec[0]) || spec[0] == ':')) {
            /* Positional spec: N:desc:action or :desc:action */
            int spec_pos = isdigit((unsigned char)spec[0]) ? atoi(spec) : active_pos;
            const char *col1 = strchr(spec, ':');
            const char *col2 = col1 ? strchr(col1 + 1, ':') : NULL;
            if (col2 && col2[1] && spec_pos == active_pos) {
                arguments_exec_action(self, col2 + 1, set_context, &state_triggered);
            }
        } else if (!opt_arg_matched && strstr(spec, "->")) {
            /* Fallback wildcard *:desc:->state or standalone ->state */
            const char *col1 = strchr(spec, ':');
            const char *col2 = col1 ? strchr(col1 + 1, ':') : NULL;
            const char *act = (col2 && col2[1]) ? (col2 + 1) : strstr(spec, "->");
            arguments_exec_action(self, act, set_context, &state_triggered);
        }
    }
    return state_triggered ? 300 : 0;
}

int zsh_compsys_complete(Shell *self, const char *buffer, int cursor_pos, const char *prefix) {
    if (!self || !buffer) return 0;
    zsh_compadd_clear(self);
    if (!shell_assoc_is_declared(self, "compstate")) {
        builtin_compinit(self, 0, NULL);
    }

    char buf_copy[NTZSH_MAX_INPUT] = {0};
    int clen = (cursor_pos >= 0 && cursor_pos < (int)sizeof(buf_copy)) ? cursor_pos : (int)sizeof(buf_copy) - 1;
    memcpy(buf_copy, buffer, (size_t)clen);
    buf_copy[clen] = '\0';

    bool trailing_ws = (clen > 0 && (buf_copy[clen - 1] == ' ' || buf_copy[clen - 1] == '\t'));
    char *words[NTZSH_MAX_ARGS];
    int wcnt = 0;
    char *sp = NULL;
    char *tok = strtok_s(buf_copy, " \t", &sp);
    while (tok && wcnt < NTZSH_MAX_ARGS - 2) {
        words[wcnt++] = tok;
        tok = strtok_s(NULL, " \t", &sp);
    }
    if (trailing_ws && wcnt < NTZSH_MAX_ARGS - 1) {
        words[wcnt++] = "";
    }
    if (wcnt <= 0) return 0;

    zsh_array_set(self, "words", wcnt, words, false);
    char cur_s[16];
    snprintf(cur_s, sizeof(cur_s), "%d", wcnt);
    SetEnvironmentVariableA("CURRENT", cur_s);
    SetEnvironmentVariableA("PREFIX", prefix ? prefix : "");
    SetEnvironmentVariableA("SUFFIX", "");
    SetEnvironmentVariableA("IPREFIX", "");
    SetEnvironmentVariableA("ISUFFIX", "");

    bool prev_correct = self->opt_correct;
    self->opt_correct = false;

    const char *cmd = words[0];
    const char *spec = NULL;
    for (int i = 0; i < self->compdef_count; i++) {
        if (strcmp(self->compdefs[i].cmd, cmd) == 0) {
            spec = self->compdefs[i].words;
            break;
        }
    }

    if (spec && spec[0]) {
        if (spec[0] == ':') {
            char *fn_argv[1] = { (char *)(spec + 1) };
            shell_execute_argv(self, 1, fn_argv);
        } else {
            char spec_copy[512];
            strncpy(spec_copy, spec, sizeof(spec_copy) - 1);
            spec_copy[sizeof(spec_copy) - 1] = '\0';
            char *wsp = NULL;
            char *w = strtok_s(spec_copy, " \t", &wsp);
            while (w) {
                if (!prefix || !*prefix || _strnicmp(w, prefix, strlen(prefix)) == 0) {
                    compadd_push(self, w, NULL);
                }
                w = strtok_s(NULL, " \t", &wsp);
            }
        }
    } else if (func_table_get(self, "_main_complete") || zsh_autoload_is_registered(self, "_main_complete")) {
        self->vptr->execute_line(self, "_main_complete");
    }

    self->opt_correct = prev_correct;
    return self->compadd_count;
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
    return shell_execute_argv(self, argc - (i + 3), argv + (i + 3));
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
    return shell_execute_argv(self, argc - 2, argv + 2);
}

int builtin_compset(Shell *self, int argc, char **argv) {
    if (!self || argc < 2) return 1;
    if (strcmp(argv[1], "-q") == 0) return 0;

    if (strcmp(argv[1], "-P") == 0 && argc >= 3) {
        const char *pat = argv[2];
        char *prefix = (char *)calloc(1, NTZSH_MAX_INPUT);
        char *iprefix = (char *)calloc(1, NTZSH_MAX_INPUT);
        char *sub = (char *)calloc(1, NTZSH_MAX_INPUT);
        if (!prefix || !iprefix || !sub) {
            free(prefix); free(iprefix); free(sub);
            return 1;
        }
        GetEnvironmentVariableA("PREFIX", prefix, NTZSH_MAX_INPUT);
        GetEnvironmentVariableA("IPREFIX", iprefix, NTZSH_MAX_INPUT);
        size_t plen = strlen(prefix);
        if (isdigit((unsigned char)pat[0]) && pat[1] == '\0') {
            size_t cut = (size_t)atoi(pat);
            if (cut > 0 && cut <= plen) {
                size_t ip_len = strlen(iprefix);
                size_t copy_len = cut;
                if (copy_len >= NTZSH_MAX_INPUT - ip_len) copy_len = NTZSH_MAX_INPUT - ip_len - 1;
                if (copy_len > 0) strncat(iprefix, prefix, copy_len);
                SetEnvironmentVariableA("IPREFIX", iprefix);
                SetEnvironmentVariableA("PREFIX", prefix + cut);
                free(prefix); free(iprefix); free(sub);
                return 0;
            }
            free(prefix); free(iprefix); free(sub);
            return 1;
        }
        for (size_t cut = plen; cut >= 1; cut--) {
            memcpy(sub, prefix, cut);
            sub[cut] = '\0';
            if (zsh_glob_match_pattern(pat, sub)) {
                strncat(iprefix, sub, NTZSH_MAX_INPUT - strlen(iprefix) - 1);
                SetEnvironmentVariableA("IPREFIX", iprefix);
                SetEnvironmentVariableA("PREFIX", prefix + cut);
                free(prefix); free(iprefix); free(sub);
                return 0;
            }
        }
        free(prefix); free(iprefix); free(sub);
        return 1;
    }

    if (strcmp(argv[1], "-S") == 0 && argc >= 3) {
        const char *pat = argv[2];
        char *suffix = (char *)calloc(1, NTZSH_MAX_INPUT);
        char *isuffix = (char *)calloc(1, NTZSH_MAX_INPUT);
        char *new_isuf = (char *)calloc(1, NTZSH_MAX_INPUT);
        if (!suffix || !isuffix || !new_isuf) {
            free(suffix); free(isuffix); free(new_isuf);
            return 1;
        }
        GetEnvironmentVariableA("SUFFIX", suffix, NTZSH_MAX_INPUT);
        GetEnvironmentVariableA("ISUFFIX", isuffix, NTZSH_MAX_INPUT);
        size_t slen = strlen(suffix);
        if (isdigit((unsigned char)pat[0]) && pat[1] == '\0') {
            size_t cut = (size_t)atoi(pat);
            if (cut > 0 && cut <= slen) {
                size_t start = slen - cut;
                snprintf(new_isuf, NTZSH_MAX_INPUT, "%s%s", suffix + start, isuffix);
                suffix[start] = '\0';
                SetEnvironmentVariableA("ISUFFIX", new_isuf);
                SetEnvironmentVariableA("SUFFIX", suffix);
                free(suffix); free(isuffix); free(new_isuf);
                return 0;
            }
            free(suffix); free(isuffix); free(new_isuf);
            return 1;
        }
        for (size_t start = 0; start < slen; start++) {
            if (zsh_glob_match_pattern(pat, suffix + start)) {
                snprintf(new_isuf, NTZSH_MAX_INPUT, "%s%s", suffix + start, isuffix);
                suffix[start] = '\0';
                SetEnvironmentVariableA("ISUFFIX", new_isuf);
                SetEnvironmentVariableA("SUFFIX", suffix);
                free(suffix); free(isuffix); free(new_isuf);
                return 0;
            }
        }
        free(suffix); free(isuffix); free(new_isuf);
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
            char *rem[NTZSH_MAX_ARGS];
            int rcnt = 0;
            for (int k = shift + 1; k <= len && rcnt < NTZSH_MAX_ARGS - 1; k++) {
                const char *elem = zsh_array_get_elem(self, "words", k);
                rem[rcnt++] = elem ? _strdup(elem) : _strdup("");
            }
            zsh_array_set(self, "words", rcnt, rem, false);
            for (int k = 0; k < rcnt; k++) free(rem[k]);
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
    ZstyleEntry *order = self ? find_zstyle_match(self, ":completion:*", "tag-order") : NULL;
    char tags[NTZSH_MAX_INPUT] = {0};
    if (order && order->value_count > 0) {
        for (int v = 0; v < order->value_count; v++) {
            for (int i = 1; i < argc; i++) {
                if (strcmp(order->values[v], argv[i]) == 0) {
                    if (tags[0]) strncat(tags, " ", sizeof(tags) - strlen(tags) - 1);
                    strncat(tags, argv[i], sizeof(tags) - strlen(tags) - 1);
                }
            }
        }
    }
    for (int i = 1; i < argc; i++) {
        if (!strstr(tags, argv[i])) {
            if (tags[0]) strncat(tags, " ", sizeof(tags) - strlen(tags) - 1);
            strncat(tags, argv[i], sizeof(tags) - strlen(tags) - 1);
        }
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
        char *sp = NULL;
        char *tok = strtok_s(copy, " ", &sp);
        while (tok) {
            if (strcmp(tok, tag) == 0) { found = true; break; }
            tok = strtok_s(NULL, " ", &sp);
        }
        if (!found) return 1;
    }
    if (i + 3 < argc) {
        return shell_execute_argv(self, argc - (i + 3), argv + (i + 3));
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
    size_t clen = 0;
    for (int i = idx; i < argc; i++) {
        if (i > idx && clen + 1 < sizeof(cmdline)) cmdline[clen++] = ' ';
        const char *a = argv[i];
        bool q = (*a == '\0' || strchr(a, ' ') || strchr(a, '\t') || strchr(a, '"'));
        if (q && clen + 1 < sizeof(cmdline)) cmdline[clen++] = '"';
        for (const char *p = a; *p && clen + 2 < sizeof(cmdline); p++) {
            if (*p == '"') cmdline[clen++] = '\\';
            cmdline[clen++] = *p;
        }
        if (q && clen + 1 < sizeof(cmdline)) cmdline[clen++] = '"';
    }
    cmdline[clen] = '\0';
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
    if (strcmp(argv[1], "-M") == 0 && argc >= 3) {
        SetEnvironmentVariableA("POSTDISPLAY", argv[2]);
        return 0;
    }
    if (strcmp(argv[1], "-R") == 0 || strcmp(argv[1], "-I") == 0 ||
        strcmp(argv[1], "reset-prompt") == 0 || strcmp(argv[1], "redisplay") == 0) {
        return 0;
    }

    const char *wname = argv[1];
    for (ZleWidget *w = self->zle_widgets; w; w = w->next) {
        if (strcmp(w->name, wname) == 0 && strcmp(w->func_name, wname) != 0) {
            return self->vptr->execute_line(self, w->func_name);
        }
    }

    if (!self->zle_active) return 0;

    char buf[NTZSH_MAX_INPUT] = {0};
    SetLastError(0);
    DWORD blen_res = GetEnvironmentVariableA("BUFFER", buf, sizeof(buf));
    if (blen_res == 0 && GetLastError() == ERROR_ENVVAR_NOT_FOUND) {
        strncpy(buf, self->zle_buffer, sizeof(buf) - 1);
    }
    char cur_s[16] = {0};
    int cur = (GetEnvironmentVariableA("CURSOR", cur_s, sizeof(cur_s)) > 0) ? atoi(cur_s) : self->zle_cursor;
    int blen = (int)strlen(buf);
    if (cur < 0) cur = 0;
    if (cur > blen) cur = blen;

    if (strcmp(wname, "self-insert") == 0) {
        char keys[64] = {0};
        if (GetEnvironmentVariableA("KEYS", keys, sizeof(keys)) > 0 && keys[0]) {
            size_t klen = strlen(keys);
            if ((size_t)blen + klen < sizeof(buf) - 1) {
                memmove(buf + cur + klen, buf + cur, (size_t)(blen - cur + 1));
                memcpy(buf + cur, keys, klen);
                cur += (int)klen;
            }
        }
    } else if (strcmp(wname, "backward-delete-char") == 0) {
        if (cur > 0) {
            memmove(buf + cur - 1, buf + cur, (size_t)(blen - cur + 1));
            cur--;
        }
    } else if (strcmp(wname, "delete-char") == 0) {
        if (cur < blen) {
            memmove(buf + cur, buf + cur + 1, (size_t)(blen - cur));
        }
    } else if (strcmp(wname, "beginning-of-line") == 0) {
        cur = 0;
    } else if (strcmp(wname, "end-of-line") == 0) {
        cur = blen;
    } else if (strcmp(wname, "forward-char") == 0) {
        if (cur < blen) cur++;
    } else if (strcmp(wname, "backward-char") == 0) {
        if (cur > 0) cur--;
    } else if (strcmp(wname, "kill-line") == 0) {
        buf[cur] = '\0';
    } else if (strcmp(wname, "backward-kill-line") == 0) {
        memmove(buf, buf + cur, (size_t)(blen - cur + 1));
        cur = 0;
    } else if (strcmp(wname, "clear-screen") == 0) {
        printf("\x1b[2J\x1b[H");
        fflush(stdout);
        return 0;
    }

    SetEnvironmentVariableA("BUFFER", buf);
    snprintf(cur_s, sizeof(cur_s), "%d", cur);
    SetEnvironmentVariableA("CURSOR", cur_s);
    char lbuf[NTZSH_MAX_INPUT] = {0};
    memcpy(lbuf, buf, (size_t)cur);
    lbuf[cur] = '\0';
    SetEnvironmentVariableA("LBUFFER", lbuf);
    SetEnvironmentVariableA("RBUFFER", buf + cur);
    strncpy(self->zle_buffer, buf, sizeof(self->zle_buffer) - 1);
    self->zle_buffer[sizeof(self->zle_buffer) - 1] = '\0';
    self->zle_cursor = cur;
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
    SetEnvironmentVariableA("PREBUFFER", "");
    SetEnvironmentVariableA("NUMERIC", "");
    SetEnvironmentVariableA("MARK", "0");
    SetEnvironmentVariableA("REGION_ACTIVE", "0");
    SetEnvironmentVariableA("WIDGET", widget_name);
    SetEnvironmentVariableA("LASTWIDGET", self->zle_last_widget);
    char cur_str[16];
    snprintf(cur_str, sizeof(cur_str), "%d", *cursor_pos);
    SetEnvironmentVariableA("CURSOR", cur_str);

    char lbuf[NTZSH_MAX_INPUT] = {0};
    int cp = (*cursor_pos >= 0 && *cursor_pos <= *buf_len) ? *cursor_pos : *buf_len;
    if (cp < 0) cp = 0;
    if (cp >= (int)sizeof(lbuf)) cp = (int)sizeof(lbuf) - 1;
    memcpy(lbuf, buffer, (size_t)cp);
    lbuf[cp] = '\0';
    SetEnvironmentVariableA("LBUFFER", lbuf);
    SetEnvironmentVariableA("RBUFFER", buffer + cp);
    const char *km = self->keymap_vi ? (self->vi_insert_mode ? "viins" : "vicmd") : "main";
    SetEnvironmentVariableA("KEYMAP", km);

    bool prev_correct = self->opt_correct;
    self->opt_correct = false;
    self->vptr->execute_line(self, found->func_name);
    self->opt_correct = prev_correct;

    char *new_buf = (char *)calloc(1, NTZSH_MAX_INPUT);
    char *new_lbuf = (char *)calloc(1, NTZSH_MAX_INPUT);
    char *new_rbuf = (char *)calloc(1, NTZSH_MAX_INPUT);
    if (new_buf && new_lbuf && new_rbuf) {
        SetLastError(0);
        DWORD bres = GetEnvironmentVariableA("BUFFER", new_buf, NTZSH_MAX_INPUT);
        bool buf_changed = (bres > 0 || GetLastError() != ERROR_ENVVAR_NOT_FOUND) && (strcmp(new_buf, buffer) != 0);
        if (buf_changed) {
            strncpy(buffer, new_buf, max_len - 1);
            buffer[max_len - 1] = '\0';
            *buf_len = (int)strlen(buffer);
        } else {
            GetEnvironmentVariableA("LBUFFER", new_lbuf, NTZSH_MAX_INPUT);
            GetEnvironmentVariableA("RBUFFER", new_rbuf, NTZSH_MAX_INPUT);
            if (strcmp(new_lbuf, lbuf) != 0 || strcmp(new_rbuf, buffer + cp) != 0) {
                snprintf(buffer, max_len, "%s%s", new_lbuf, new_rbuf);
                *buf_len = (int)strlen(buffer);
                *cursor_pos = (int)strlen(new_lbuf);
                if (*cursor_pos > *buf_len) *cursor_pos = *buf_len;
            }
        }
    }
    free(new_buf);
    free(new_lbuf);
    free(new_rbuf);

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
    self->zle_last_widget[sizeof(self->zle_last_widget) - 1] = '\0';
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
        if (arg && *arg) {
            char *hook_argv[2] = { a->items[i], (char *)arg };
            shell_execute_argv(self, 2, hook_argv);
        } else {
            char *hook_argv[1] = { a->items[i] };
            shell_execute_argv(self, 1, hook_argv);
        }
    }
}

/* ========================================================================= */
/*          PHASE 6: EXTENDED GLOBBING (RECURSIVE, ~EXCL, QUALIFIERS)        */
/* ========================================================================= */

typedef struct OmzGlobMatch {
    char name[MAX_PATH];
    FILETIME mtime;
    unsigned long long size;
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

static int omz_glob_cmp_size_asc(const void *a, const void *b) {
    const OmzGlobMatch *ma = (const OmzGlobMatch *)a;
    const OmzGlobMatch *mb = (const OmzGlobMatch *)b;
    if (ma->size < mb->size) return -1;
    if (ma->size > mb->size) return 1;
    return _stricmp(ma->name, mb->name);
}

static int omz_glob_cmp_size_desc(const void *a, const void *b) {
    return -omz_glob_cmp_size_asc(a, b);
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
        bool only_files = false, only_dirs = false, only_links = false, nullglob = false;
        bool sort_mtime = false, sort_mtime_asc = false, sort_name = false, sort_name_desc = false;
        bool sort_size = false, sort_size_asc = false, first_only = false;
        const char *lp = (len >= 4 && arg[len - 1] == ')') ? strrchr(arg, '(') : NULL;
        size_t body_len = len;
        if (lp && (memchr(arg, '*', (size_t)(lp - arg)) || memchr(arg, '?', (size_t)(lp - arg)))) {
            char qual[64] = {0};
            size_t qlen = (size_t)(arg + len - 1 - (lp + 1));
            if (qlen > 0 && qlen < sizeof(qual)) {
                memcpy(qual, lp + 1, qlen);
                const char *qp = qual;
                bool neg = false;
                bool recognized = false;
                while (*qp) {
                    if (*qp == '^') { neg = !neg; qp++; recognized = true; continue; }
                    if (*qp == '.') { if (neg) only_dirs = true; else only_files = true; recognized = true; }
                    else if (*qp == '/') { if (neg) only_files = true; else only_dirs = true; recognized = true; }
                    else if (*qp == '@') { if (!neg) only_links = true; recognized = true; }
                    else if (*qp == 'N') { nullglob = true; recognized = true; }
                    else if (*qp == 'o' && qp[1] == 'm') { sort_mtime = true; qp++; recognized = true; }
                    else if (*qp == 'O' && qp[1] == 'm') { sort_mtime_asc = true; qp++; recognized = true; }
                    else if (*qp == 'o' && qp[1] == 'n') { sort_name = true; qp++; recognized = true; }
                    else if (*qp == 'O' && qp[1] == 'n') { sort_name_desc = true; qp++; recognized = true; }
                    else if (*qp == 'o' && qp[1] == 'L') { sort_size_asc = true; qp++; recognized = true; }
                    else if (*qp == 'O' && qp[1] == 'L') { sort_size = true; qp++; recognized = true; }
                    else if (*qp == '[' && qp[1] == '1' && qp[2] == ']') { first_only = true; qp += 2; recognized = true; }
                    qp++;
                }
                if (recognized) {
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
            char base_clean[MAX_PATH];
            strncpy(base_clean, base, sizeof(base_clean) - 1);
            base_clean[sizeof(base_clean) - 1] = '\0';
            size_t clen = strlen(base_clean);
            if (clen > 0 && (base_clean[clen - 1] == '/' || base_clean[clen - 1] == '\\')) {
                base_clean[clen - 1] = '\0';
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
                    bool is_link = (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
                    if (only_files && is_dir) continue;
                    if (only_dirs && !is_dir) continue;
                    if (only_links && !is_link) continue;
                    char full_m[MAX_PATH];
                    snprintf(full_m, sizeof(full_m), "%s%s", dir_prefix, fd.cFileName);
                    if (excl_pat && zsh_glob_match_pattern(excl_pat, full_m)) continue;
                    if (mcount < 128) {
                        strncpy(matches[mcount].name, full_m, MAX_PATH - 1);
                        matches[mcount].mtime = fd.ftLastWriteTime;
                        matches[mcount].size = (((unsigned long long)fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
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
        } else if (sort_size && mcount > 1) {
            qsort(matches, (size_t)mcount, sizeof(OmzGlobMatch), omz_glob_cmp_size_desc);
        } else if (sort_size_asc && mcount > 1) {
            qsort(matches, (size_t)mcount, sizeof(OmzGlobMatch), omz_glob_cmp_size_asc);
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
    while (g_zpty_sessions) {
        ZptySession *n = g_zpty_sessions->next;
        if (g_zpty_sessions->hStdinWrite) CloseHandle(g_zpty_sessions->hStdinWrite);
        if (g_zpty_sessions->hStdoutRead) CloseHandle(g_zpty_sessions->hStdoutRead);
        if (g_zpty_sessions->hProcess) {
            TerminateProcess(g_zpty_sessions->hProcess, 0);
            CloseHandle(g_zpty_sessions->hProcess);
        }
        free(g_zpty_sessions);
        g_zpty_sessions = n;
    }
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
    char expanded_fmt[256] = {0};
    size_t ef = 0;
    for (const char *p = fmt; *p; p++) {
        if (*p == '%') {
            if (p[1] == 's') {
                int n = snprintf(expanded_fmt + ef, sizeof(expanded_fmt) - ef, "%lld", (long long)t);
                if (n < 0 || ef + (size_t)n >= sizeof(expanded_fmt)) {
                    fprintf(stderr, "strftime: format too long\n");
                    return 1;
                }
                ef += (size_t)n;
                p++;
                continue;
            }
            if (ef + 2 >= sizeof(expanded_fmt)) {
                fprintf(stderr, "strftime: format too long\n");
                return 1;
            }
            expanded_fmt[ef++] = *p++;
            if (*p == '#') {
                if (ef + 2 >= sizeof(expanded_fmt)) {
                    fprintf(stderr, "strftime: format too long\n");
                    return 1;
                }
                expanded_fmt[ef++] = *p++;
            }
            if (!*p || !strchr("aAbBcCdDeFgGhHIjmMnprRStTuUVwWxXyYzZ%", *p)) {
                fprintf(stderr, "strftime: invalid format specifier\n");
                return 1;
            }
            expanded_fmt[ef++] = *p;
        } else {
            if (ef + 1 >= sizeof(expanded_fmt)) {
                fprintf(stderr, "strftime: format too long\n");
                return 1;
            }
            expanded_fmt[ef++] = *p;
        }
    }
    expanded_fmt[ef] = '\0';
    struct tm *tm_info = localtime(&t);
    char out[256] = {0};
    if (!tm_info || strftime(out, sizeof(out), expanded_fmt, tm_info) == 0) {
        if (expanded_fmt[0] != '\0') return 1;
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

    if (delete_matched && self->call_stack && self->call_stack->argv && pos_argv == self->call_stack->argv) {
        for (int i = 0; i < self->call_stack->argc; i++) {
            bool is_kept = false;
            for (int k = 0; k < kept_cnt; k++) {
                if (self->call_stack->argv[i] == kept[k]) {
                    is_kept = true;
                    break;
                }
            }
            if (!is_kept) free(self->call_stack->argv[i]);
        }
        for (int k = 0; k < kept_cnt; k++) {
            self->call_stack->argv[k] = kept[k];
        }
        self->call_stack->argc = kept_cnt;
    }
    return 0;
}
