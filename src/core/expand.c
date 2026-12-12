/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "shell.h"
#include "zsh_omz.h"
#include "shell_utils.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <ctype.h>
#include <time.h>

static void apply_zsh_modifier(char mod, char *buf, size_t maxlen) {
    (void)maxlen;
    char m = (char)tolower((unsigned char)mod);
    if (m == 't') {
        /* Tail: basename */
        char *p1 = strrchr(buf, '/');
        char *p2 = strrchr(buf, '\\');
        char *p = (p1 > p2) ? p1 : p2;
        if (p) {
            memmove(buf, p + 1, strlen(p + 1) + 1);
        }
    } else if (m == 'h') {
        /* Head: dirname */
        char *p1 = strrchr(buf, '/');
        char *p2 = strrchr(buf, '\\');
        char *p = (p1 > p2) ? p1 : p2;
        if (p) {
            if (p == buf) {
                *(p + 1) = '\0';
            } else {
                *p = '\0';
            }
        } else {
            strcpy(buf, ".");
        }
    } else if (m == 'r') {
        /* Root: remove extension */
        char *dot = strrchr(buf, '.');
        char *p1 = strrchr(buf, '/');
        char *p2 = strrchr(buf, '\\');
        char *slash = (p1 > p2) ? p1 : p2;
        if (dot && (!slash || dot > slash)) {
            *dot = '\0';
        }
    } else if (m == 'e') {
        /* Extension */
        char *dot = strrchr(buf, '.');
        char *p1 = strrchr(buf, '/');
        char *p2 = strrchr(buf, '\\');
        char *slash = (p1 > p2) ? p1 : p2;
        if (dot && (!slash || dot > slash)) {
            memmove(buf, dot + 1, strlen(dot + 1) + 1);
        } else {
            buf[0] = '\0';
        }
    } else if (m == 'u') {
        /* Uppercase */
        for (char *p = buf; *p; p++) *p = (char)toupper((unsigned char)*p);
    } else if (m == 'l') {
        /* Lowercase */
        for (char *p = buf; *p; p++) *p = (char)tolower((unsigned char)*p);
    }
}

static void shell_expand_variables_internal(Shell *self, const char *input, char *output, size_t out_len, int depth);

void shell_assoc_declare(Shell *self, const char *name) {
    if (!self || !name || !*name) return;
    if (shell_assoc_is_declared(self, name)) return;
    AssocEntry *e = (AssocEntry *)calloc(1, sizeof(AssocEntry));
    if (!e) return;
    e->array_name = _strdup(name);
    e->key = NULL;
    e->value = NULL;
    e->next = self->assoc_vars;
    self->assoc_vars = e;
}

bool shell_assoc_is_declared(Shell *self, const char *name) {
    if (!self || !name) return false;
    for (AssocEntry *e = self->assoc_vars; e; e = e->next) {
        if (strcmp(e->array_name, name) == 0) return true;
    }
    return false;
}

void shell_assoc_set(Shell *self, const char *name, const char *key, const char *val) {
    if (!self || !name || !key) return;
    shell_assoc_declare(self, name);
    for (AssocEntry *e = self->assoc_vars; e; e = e->next) {
        if (strcmp(e->array_name, name) == 0 && e->key && strcmp(e->key, key) == 0) {
            free(e->value);
            e->value = _strdup(val ? val : "");
            return;
        }
    }
    AssocEntry *e = (AssocEntry *)calloc(1, sizeof(AssocEntry));
    if (!e) return;
    e->array_name = _strdup(name);
    e->key = _strdup(key);
    e->value = _strdup(val ? val : "");
    e->next = self->assoc_vars;
    self->assoc_vars = e;
}

const char *shell_assoc_get(Shell *self, const char *name, const char *key) {
    if (!self || !name || !key) return NULL;
    for (AssocEntry *e = self->assoc_vars; e; e = e->next) {
        if (strcmp(e->array_name, name) == 0 && e->key && strcmp(e->key, key) == 0) {
            return e->value;
        }
    }
    return NULL;
}

static void shell_assoc_collect(Shell *self, const char *name, bool keys, bool both, char *out, size_t out_sz) {
    if (!out || out_sz == 0) return;
    out[0] = '\0';
    if (!self || !name) return;
    for (AssocEntry *e = self->assoc_vars; e; e = e->next) {
        if (strcmp(e->array_name, name) == 0 && e->key) {
            if (both) {
                if (out[0]) strncat(out, " ", out_sz - strlen(out) - 1);
                strncat(out, e->key, out_sz - strlen(out) - 1);
                strncat(out, " ", out_sz - strlen(out) - 1);
                strncat(out, e->value ? e->value : "", out_sz - strlen(out) - 1);
            } else {
                const char *item = keys ? e->key : (e->value ? e->value : "");
                if (out[0]) strncat(out, " ", out_sz - strlen(out) - 1);
                strncat(out, item, out_sz - strlen(out) - 1);
            }
        }
    }
}

void shell_assoc_destroy(Shell *self) {
    if (!self) return;
    AssocEntry *cur = self->assoc_vars;
    while (cur) {
        AssocEntry *nxt = cur->next;
        free(cur->array_name);
        free(cur->key);
        free(cur->value);
        free(cur);
        cur = nxt;
    }
    self->assoc_vars = NULL;
}

void shell_expand_variables(Shell *self, const char *input, char *output, size_t out_len) {
    shell_expand_variables_internal(self, input, output, out_len, 0);
}

static void shell_expand_variables_internal(Shell *self, const char *input, char *output, size_t out_len, int depth) {
    if (!input || !output || out_len == 0) return;
    if (!self) {
        strncpy(output, input, out_len - 1);
        output[out_len - 1] = '\0';
        return;
    }
    if (depth > 32) {
        strncpy(output, input, out_len - 1);
        output[out_len - 1] = '\0';
        return;
    }
    const char *src = input;
    char *dst = output;
    char *end = output + out_len - 1;
    bool in_single = false;

    while (*src && dst < end) {
        /* ANSI-C quoting: $'...' */
        if (!in_single && src[0] == '$' && src[1] == '\'') {
            src += 2;
            while (*src && *src != '\'' && dst < end) {
                if (*src == '\\' && src[1]) {
                    src++;
                    if (*src == 'n') { *dst++ = '\n'; src++; }
                    else if (*src == 't') { *dst++ = '\t'; src++; }
                    else if (*src == 'r') { *dst++ = '\r'; src++; }
                    else if (*src == '\\') { *dst++ = '\\'; src++; }
                    else if (*src == '\'') { *dst++ = '\''; src++; }
                    else if (*src == 'x' && isxdigit((unsigned char)src[1])) {
                        char hx[3] = { src[1], isxdigit((unsigned char)src[2]) ? src[2] : '\0', '\0' };
                        *dst++ = (char)strtol(hx, NULL, 16);
                        src += hx[1] ? 3 : 2;
                    } else {
                        *dst++ = *src++;
                    }
                } else {
                    *dst++ = *src++;
                }
            }
            if (*src == '\'') src++;
            continue;
        }

        if (*src == '\'') {
            in_single = !in_single;
            *dst++ = *src++;
            continue;
        }

        /* Tilde expansion (skip standalone =~ operator) */
        if (!in_single && *src == '~' &&
            (src == input || *(src - 1) == ' ' || *(src - 1) == '\t' ||
             (*(src - 1) == '=' && (src == input + 1 || (*(src - 2) != ' ' && *(src - 2) != '\t')))) &&
            (*(src + 1) == '/' || *(src + 1) == '\\' || *(src + 1) == ' ' || *(src + 1) == '\t' || *(src + 1) == '\0')) {
            char home[MAX_PATH];
            if (GetEnvironmentVariableA("USERPROFILE", home, sizeof(home)) == 0 &&
                GetEnvironmentVariableA("HOME", home, sizeof(home)) == 0) {
                strcpy(home, ".");
            }
            const char *h = home;
            while (*h && dst < end) *dst++ = *h++;
            src++;
            continue;
        }

        /* Arithmetic expansion: $(( ... )) */
        if (!in_single && src[0] == '$' && src[1] == '(' && src[2] == '(') {
            src += 3;
            char expr[NTZSH_MAX_INPUT];
            char *ep = expr;
            int depth_parens = 1;
            while (*src && depth_parens > 0 && ep < expr + sizeof(expr) - 2) {
                if (src[0] == '(' && src[1] == '(') { depth_parens++; *ep++ = *src++; *ep++ = *src++; }
                else if (src[0] == ')' && src[1] == ')') {
                    depth_parens--;
                    if (depth_parens == 0) { src += 2; break; }
                    *ep++ = *src++; *ep++ = *src++;
                } else {
                    *ep++ = *src++;
                }
            }
            *ep = '\0';

            /* Expand variables inside arithmetic expression first */
            char exp_expr[NTZSH_MAX_INPUT];
            shell_expand_variables_internal(self, expr, exp_expr, sizeof(exp_expr), depth + 1);

            bool err = false;
            NumberValue res = math_eval(exp_expr, shell_var_lookup, shell_var_set, self, &err);
            if (self->opt_posix) {
                /* In POSIX/PSOX mode, enforce integer arithmetic */
                double dv = math_to_double(res);
                res.type = NUM_INT;
                res.ival = (long long)dv;
            }

            char num_str[64];
            math_format_number(res, shell_get_float_precision(self), num_str, sizeof(num_str));
            const char *np = num_str;
            while (*np && dst < end) *dst++ = *np++;
            continue;
        }

        /* Process substitution: <( cmd ) and >( cmd ) */
        if (!in_single && (src[0] == '<' || src[0] == '>') && src[1] == '(' &&
            (src == input || *(src - 1) == ' ' || *(src - 1) == '\t')) {
            bool is_out_sub = (src[0] == '>');
            src += 2;
            char subcmd[NTZSH_MAX_INPUT];
            size_t si = 0;
            int pdepth = 1;
            bool sub_sq = false, sub_dq = false;
            while (*src && pdepth > 0 && si < sizeof(subcmd) - 1) {
                if (*src == '\\' && !sub_sq && src[1]) {
                    subcmd[si++] = *src++;
                    if (si < sizeof(subcmd) - 1) subcmd[si++] = *src++;
                    continue;
                }
                if (*src == '\'' && !sub_dq) sub_sq = !sub_sq;
                else if (*src == '"' && !sub_sq) sub_dq = !sub_dq;
                else if (!sub_sq && !sub_dq) {
                    if (*src == '(') pdepth++;
                    else if (*src == ')') {
                        pdepth--;
                        if (pdepth == 0) { src++; break; }
                    }
                }
                subcmd[si++] = *src++;
            }
            subcmd[si] = '\0';

            char temp_dir[MAX_PATH], temp_file[MAX_PATH];
            if (GetTempPathA(sizeof(temp_dir), temp_dir) > 0 &&
                GetTempFileNameA(temp_dir, "nzp", 0, temp_file) > 0) {
                if (is_out_sub) {
                    if (self && self->procsub_out_count < 16) {
                        self->procsub_out_files[self->procsub_out_count] = _strdup(temp_file);
                        self->procsub_out_cmds[self->procsub_out_count] = _strdup(subcmd);
                        self->procsub_out_count++;
                    }
                } else {
                    char redir_cmd[NTZSH_MAX_INPUT];
                    snprintf(redir_cmd, sizeof(redir_cmd), "%s > \"%s\"", subcmd, temp_file);
                    self->vptr->execute_line(self, redir_cmd);
                }
                const char *tp = temp_file;
                while (*tp && dst < end) *dst++ = *tp++;
            }
            continue;
        }

        /* Command substitution: $( ... ) with nested paren & quote support */
        if (!in_single && src[0] == '$' && src[1] == '(' && src[2] != '(') {
            src += 2;
            char subcmd[NTZSH_MAX_INPUT];
            size_t si = 0;
            int pdepth = 1;
            bool sub_sq = false, sub_dq = false;
            while (*src && pdepth > 0 && si < sizeof(subcmd) - 1) {
                if (*src == '\\' && !sub_sq && src[1]) {
                    subcmd[si++] = *src++;
                    if (si < sizeof(subcmd) - 1) subcmd[si++] = *src++;
                    continue;
                }
                if (*src == '\'' && !sub_dq) sub_sq = !sub_sq;
                else if (*src == '"' && !sub_sq) sub_dq = !sub_dq;
                else if (!sub_sq && !sub_dq) {
                    if (*src == '(') pdepth++;
                    else if (*src == ')') {
                        pdepth--;
                        if (pdepth == 0) { src++; break; }
                    }
                }
                subcmd[si++] = *src++;
            }
            subcmd[si] = '\0';

            /* Zsh $(<file) file-slurp shorthand */
            const char *sc = subcmd;
            while (*sc == ' ' || *sc == '\t') sc++;
            if (*sc == '<') {
                sc++;
                while (*sc == ' ' || *sc == '\t') sc++;
                char fname_exp[MAX_PATH], win_path[MAX_PATH];
                shell_expand_variables_internal(self, sc, fname_exp, sizeof(fname_exp), depth + 1);
                shell_trim_whitespace(fname_exp);
                shell_strip_surrounding_quotes(fname_exp);
                path_to_win32(fname_exp, win_path, sizeof(win_path));
                FILE *sf = fopen(win_path, "rb");
                if (sf) {
                    char *fbuf = (char *)malloc(NTZSH_MAX_INPUT);
                    if (fbuf) {
                        size_t rd = fread(fbuf, 1, NTZSH_MAX_INPUT - 1, sf);
                        while (rd > 0 && (fbuf[rd - 1] == '\n' || fbuf[rd - 1] == '\r')) rd--;
                        fbuf[rd] = '\0';
                        for (size_t k = 0; k < rd && dst < end; k++) {
                            *dst++ = (fbuf[k] == '\r') ? ' ' : fbuf[k];
                        }
                        free(fbuf);
                    }
                    fclose(sf);
                }
                continue;
            }

            char temp_dir[MAX_PATH], temp_file[MAX_PATH];
            if (GetTempPathA(sizeof(temp_dir), temp_dir) > 0 &&
                GetTempFileNameA(temp_dir, "nzc", 0, temp_file) > 0) {
                char redir_cmd[NTZSH_MAX_INPUT];
                snprintf(redir_cmd, sizeof(redir_cmd), "%s > \"%s\"", subcmd, temp_file);
                self->vptr->execute_line(self, redir_cmd);
                FILE *cf = fopen(temp_file, "rb");
                if (cf) {
                    char *cap = (char *)malloc(NTZSH_MAX_INPUT);
                    if (cap) {
                        size_t rd = fread(cap, 1, NTZSH_MAX_INPUT - 1, cf);
                        while (rd > 0 && (cap[rd - 1] == '\n' || cap[rd - 1] == '\r')) rd--;
                        cap[rd] = '\0';
                        for (size_t k = 0; k < rd && dst < end; k++) {
                            *dst++ = (cap[k] == '\n' || cap[k] == '\r') ? ' ' : cap[k];
                        }
                        free(cap);
                    }
                    fclose(cf);
                }
                DeleteFileA(temp_file);
            }
            continue;
        }

        /* Normal variable expansion */
        if (!in_single && *src == '$' && *(src + 1)) {
            src++;
            if (*src == '?') {
                src++;
                char num_buf[16];
                snprintf(num_buf, sizeof(num_buf), "%d", self->last_exit_code);
                const char *n = num_buf;
                while (*n && dst < end) *dst++ = *n++;
                continue;
            } else if (*src == '$') {
                src++;
                char num_buf[16];
                snprintf(num_buf, sizeof(num_buf), "%lu", GetCurrentProcessId());
                const char *n = num_buf;
                while (*n && dst < end) *dst++ = *n++;
                continue;
            } else if (*src == '!') {
                src++;
                char num_buf[16];
                snprintf(num_buf, sizeof(num_buf), "%lu", (self && self->job_mgr) ? self->job_mgr->last_bg_pid : 0);
                const char *n = num_buf;
                while (*n && dst < end) *dst++ = *n++;
                continue;
            } else if (*src == '#') {
                src++;
                int cnt = self->call_stack ? self->call_stack->argc : self->script_argc;
                char num_buf[16];
                snprintf(num_buf, sizeof(num_buf), "%d", cnt);
                const char *n = num_buf;
                while (*n && dst < end) *dst++ = *n++;
                continue;
            } else if (*src == '*' || *src == '@') {
                src++;
                int cnt = self->call_stack ? self->call_stack->argc : self->script_argc;
                char **v = self->call_stack ? self->call_stack->argv : self->script_argv;
                for (int a = 0; a < cnt; a++) {
                    const char *parg = v[a];
                    while (*parg && dst < end) *dst++ = *parg++;
                    if (a < cnt - 1 && dst < end) *dst++ = ' ';
                }
                continue;
            } else if (isdigit((unsigned char)*src)) {
                int pos = *src - '0';
                src++;
                int cnt = self->call_stack ? self->call_stack->argc : self->script_argc;
                char **v = self->call_stack ? self->call_stack->argv : self->script_argv;
                if (pos > 0 && pos <= cnt) {
                    const char *parg = v[pos - 1];
                    while (*parg && dst < end) *dst++ = *parg++;
                }
                continue;
            }

            char var_expr[512];
            size_t i = 0;
            bool is_braced = false;
            bool check_set = false;
            bool is_bang = false;
            bool has_nest_val = false;
            char nest_val[NTZSH_MAX_INPUT] = {0};
            char nested_rewritten[512] = {0};
            if (*src == '{') {
                is_braced = true;
                src++;
                int bdepth = 1;
                while (*src && bdepth > 0) {
                    if (*src == '{') bdepth++;
                    else if (*src == '}') {
                        bdepth--;
                        if (bdepth == 0) { src++; break; }
                    }
                    if (i < sizeof(var_expr) - 1) var_expr[i++] = *src++;
                    else src++;
                }
            } else {
                if (*src == '+' && (isalpha((unsigned char)*(src + 1)) || *(src + 1) == '_')) {
                    check_set = true;
                    src++;
                }
                while (*src && ((*src >= 'A' && *src <= 'Z') || (*src >= 'a' && *src <= 'z') || 
                               (*src >= '0' && *src <= '9') || *src == '_')) {
                    if (i < sizeof(var_expr) - 1) var_expr[i++] = *src++;
                    else src++;
                }
                if (*src == '[') {
                    const char *close_sq = strchr(src + 1, ']');
                    if (close_sq && !memchr(src + 1, ' ', (size_t)(close_sq - (src + 1)))) {
                        while (*src && src <= close_sq && i < sizeof(var_expr) - 1) {
                            var_expr[i++] = *src++;
                        }
                    }
                }
            }
            var_expr[i] = '\0';

            char unbraced_mods[32] = {0};
            if (!is_braced) {
                size_t mi = 0;
                while (*src == ':' && (isalpha((unsigned char)*(src + 1)))) {
                    char mod_char = (char)tolower((unsigned char)*(src + 1));
                    if (mod_char == 't' || mod_char == 'h' || mod_char == 'r' || mod_char == 'e' || mod_char == 'u' || mod_char == 'l') {
                        if (mi < sizeof(unbraced_mods) - 1) unbraced_mods[mi++] = mod_char;
                        src += 2;
                    } else {
                        break;
                    }
                }
            }

            char var_name[128] = {0};
            char op = '\0';
            char op_extra = '\0';
            const char *pattern_arg = NULL;
            char zsh_flags[32] = {0};

            if (is_braced) {
                const char *expr_p = var_expr;
                if (expr_p[0] == '(') {
                    const char *close_f = strchr(expr_p + 1, ')');
                    if (close_f && (size_t)(close_f - (expr_p + 1)) < sizeof(zsh_flags)) {
                        size_t flen = (size_t)(close_f - (expr_p + 1));
                        memcpy(zsh_flags, expr_p + 1, flen);
                        zsh_flags[flen] = '\0';
                        expr_p = close_f + 1;
                    }
                }
                if (expr_p[0] == '+' && (isalpha((unsigned char)expr_p[1]) || expr_p[1] == '_')) {
                    check_set = true;
                    expr_p++;
                } else if (expr_p[0] == '!' && expr_p[1] != '\0') {
                    is_bang = true;
                    expr_p++;
                }
                if (expr_p[0] == '$' && expr_p[1] == '{') {
                    const char *np = expr_p + 2;
                    int ndepth = 1;
                    while (*np && ndepth > 0) {
                        if (*np == '{') ndepth++;
                        else if (*np == '}') ndepth--;
                        np++;
                    }
                    size_t inner_len = (size_t)(np - expr_p);
                    char inner_expr[512];
                    if (inner_len < sizeof(inner_expr)) {
                        memcpy(inner_expr, expr_p, inner_len);
                        inner_expr[inner_len] = '\0';
                        shell_expand_variables_internal(self, inner_expr, nest_val, sizeof(nest_val), depth + 1);
                        has_nest_val = true;
                        snprintf(nested_rewritten, sizeof(nested_rewritten), "__NTZSH_NEST_VAL%s", np);
                        expr_p = nested_rewritten;
                    }
                }
                char *colon = strchr(expr_p, ':');
                char *hash = strchr(expr_p, '#');
                char *pct = strchr(expr_p, '%');
                char *slash = strchr(expr_p, '/');
                char *caret = strchr(expr_p, '^');
                char *comma_op = NULL;
                if (!strchr(expr_p, '[')) comma_op = strchr(expr_p, ',');

                if (colon) {
                    size_t nlen = colon - expr_p;
                    if (nlen < sizeof(var_name)) {
                        strncpy(var_name, expr_p, nlen);
                        var_name[nlen] = '\0';
                    }
                    if (colon[1] == '-' || colon[1] == '=' || colon[1] == '?' || colon[1] == '+') {
                        op = ':';
                        op_extra = colon[1];
                        pattern_arg = colon + 2;
                    } else if (isdigit((unsigned char)colon[1]) || colon[1] == '-' || colon[1] == ' ') {
                        op = 'S';
                        pattern_arg = colon + 1;
                    } else if (colon[1] == 't' || colon[1] == 'h' || colon[1] == 'r' || colon[1] == 'e' || colon[1] == 'u' || colon[1] == 'l' ||
                               colon[1] == 'T' || colon[1] == 'H' || colon[1] == 'R' || colon[1] == 'E' || colon[1] == 'U' || colon[1] == 'L') {
                        op = 'M';
                        pattern_arg = colon + 1;
                    }
                } else if (hash) {
                    if (hash == expr_p) {
                        op = 'L';
                        strncpy(var_name, expr_p + 1, sizeof(var_name) - 1);
                    } else {
                        size_t nlen = hash - expr_p;
                        if (nlen < sizeof(var_name)) {
                            strncpy(var_name, expr_p, nlen);
                            var_name[nlen] = '\0';
                        }
                        op = '#';
                        if (hash[1] == '#') { op_extra = '#'; pattern_arg = hash + 2; }
                        else { pattern_arg = hash + 1; }
                    }
                } else if (pct) {
                    size_t nlen = pct - expr_p;
                    if (nlen < sizeof(var_name)) {
                        strncpy(var_name, expr_p, nlen);
                        var_name[nlen] = '\0';
                    }
                    op = '%';
                    if (pct[1] == '%') { op_extra = '%'; pattern_arg = pct + 2; }
                    else { pattern_arg = pct + 1; }
                } else if (slash) {
                    size_t nlen = slash - expr_p;
                    if (nlen < sizeof(var_name)) {
                        strncpy(var_name, expr_p, nlen);
                        var_name[nlen] = '\0';
                    }
                    op = '/';
                    if (slash[1] == '/') { op_extra = '/'; pattern_arg = slash + 2; }
                    else { pattern_arg = slash + 1; }
                } else if (caret) {
                    size_t nlen = caret - expr_p;
                    if (nlen < sizeof(var_name)) {
                        strncpy(var_name, expr_p, nlen);
                        var_name[nlen] = '\0';
                    }
                    op = '^';
                    if (caret[1] == '^') op_extra = '^';
                } else if (comma_op) {
                    size_t nlen = comma_op - expr_p;
                    if (nlen < sizeof(var_name)) {
                        strncpy(var_name, expr_p, nlen);
                        var_name[nlen] = '\0';
                    }
                    op = ',';
                    if (comma_op[1] == ',') op_extra = ',';
                } else {
                    strncpy(var_name, expr_p, sizeof(var_name) - 1);
                }
            } else {
                strncpy(var_name, var_expr, sizeof(var_name) - 1);
            }

            bool has_index = false;
            int array_idx = 0;
            int slice_end = -1;
            bool is_count = false;
            char sub_search = '\0';
            char sub_pat[128] = {0};
            char assoc_key[128] = {0};
            bool has_assoc_key = false;
            char *bracket = strchr(var_name, '[');
            if (bracket) {
                *bracket = '\0';
                char *close_b = strchr(bracket + 1, ']');
                if (close_b) *close_b = '\0';
                if (shell_assoc_is_declared(self, var_name) ||
                    _stricmp(var_name, "commands") == 0 ||
                    _stricmp(var_name, "functions") == 0 ||
                    _stricmp(var_name, "aliases") == 0 ||
                    _stricmp(var_name, "options") == 0 ||
                    _stricmp(var_name, "widgets") == 0 ||
                    _stricmp(var_name, "userdirs") == 0 ||
                    _stricmp(var_name, "nameddirs") == 0 ||
                    _stricmp(var_name, "jobstates") == 0) {
                    strncpy(assoc_key, bracket + 1, sizeof(assoc_key) - 1);
                    assoc_key[sizeof(assoc_key) - 1] = '\0';
                    has_assoc_key = true;
                } else if (bracket[1] == '(' && (bracket[2] == 'i' || bracket[2] == 'r') && bracket[3] == ')') {
                    sub_search = bracket[2];
                    strncpy(sub_pat, bracket + 4, sizeof(sub_pat) - 1);
                    sub_pat[sizeof(sub_pat) - 1] = '\0';
                } else {
                    char *comma = strchr(bracket + 1, ',');
                    if (comma) {
                        *comma = '\0';
                        array_idx = atoi(bracket + 1);
                        slice_end = atoi(comma + 1);
                        has_index = true;
                    } else if (strcmp(bracket + 1, "@") == 0 || strcmp(bracket + 1, "*") == 0) {
                        is_count = true;
                    } else {
                        array_idx = atoi(bracket + 1);
                        has_index = true;
                    }
                }
            }

            char env_buf[NTZSH_MAX_INPUT];
            const char *val = NULL;
            bool var_is_set = false;

            /* Check nested value, associative array, virtual zsh/parameter tables, 1-based zsh array, or local scope first, then environment */
            if (has_nest_val && strcmp(var_name, "__NTZSH_NEST_VAL") == 0) {
                val = nest_val;
                var_is_set = (nest_val[0] != '\0');
            } else if (is_bang && is_count && shell_assoc_is_declared(self, var_name)) {
                shell_assoc_collect(self, var_name, true, false, env_buf, sizeof(env_buf));
                val = env_buf;
                var_is_set = (env_buf[0] != '\0');
                bracket = NULL;
            } else if (is_bang && is_count && zsh_array_exists(self, var_name)) {
                int alen = zsh_array_len(self, var_name);
                env_buf[0] = '\0';
                for (int ai = 0; ai < alen; ai++) {
                    char ibuf[16];
                    snprintf(ibuf, sizeof(ibuf), "%s%d", (ai > 0) ? " " : "", self->opt_ksh_arrays ? ai : (ai + 1));
                    strncat(env_buf, ibuf, sizeof(env_buf) - strlen(env_buf) - 1);
                }
                val = env_buf;
                var_is_set = (alen > 0);
                bracket = NULL;
            } else if (has_assoc_key) {
                if (_stricmp(var_name, "commands") == 0) {
                    if (is_builtin(assoc_key) || is_cmd_builtin_name(assoc_key) || is_bsd_builtin_name(assoc_key)) {
                        snprintf(env_buf, sizeof(env_buf), "%s", assoc_key);
                        val = env_buf;
                        var_is_set = true;
                    } else if (SearchPathA(NULL, assoc_key, ".exe", sizeof(env_buf), env_buf, NULL) > 0 ||
                               SearchPathA(NULL, assoc_key, NULL, sizeof(env_buf), env_buf, NULL) > 0) {
                        val = env_buf;
                        var_is_set = true;
                    } else {
                        val = "";
                    }
                } else if (_stricmp(var_name, "functions") == 0) {
                    bool found_fn = false;
                    for (UserFunc *uf = self->func_table; uf; uf = uf->next) {
                        if (strcmp(uf->name, assoc_key) == 0) { found_fn = true; break; }
                    }
                    if (!found_fn) {
                        for (AutoloadEntry *al = self->autoloads; al; al = al->next) {
                            if (strcmp(al->name, assoc_key) == 0) { found_fn = true; break; }
                        }
                    }
                    val = found_fn ? assoc_key : "";
                    var_is_set = found_fn;
                } else if (_stricmp(var_name, "aliases") == 0) {
                    const char *aval = self->alias_mgr->vptr->resolve(self->alias_mgr, assoc_key);
                    val = aval ? aval : "";
                    var_is_set = (aval != NULL);
                } else if (_stricmp(var_name, "widgets") == 0) {
                    const char *wfn = NULL;
                    for (ZleWidget *w = self->zle_widgets; w; w = w->next) {
                        if (strcmp(w->name, assoc_key) == 0) { wfn = w->func_name; break; }
                    }
                    val = wfn ? wfn : "";
                    var_is_set = (wfn != NULL);
                } else if (_stricmp(var_name, "options") == 0) {
                    if (strcmp(assoc_key, "autocd") == 0) { val = self->opt_autocd ? "on" : "off"; var_is_set = true; }
                    else if (strcmp(assoc_key, "autopair") == 0) { val = self->opt_autopair ? "on" : "off"; var_is_set = true; }
                    else if (strcmp(assoc_key, "correct") == 0) { val = self->opt_correct ? "on" : "off"; var_is_set = true; }
                    else if (strcmp(assoc_key, "errexit") == 0) { val = self->opt_errexit ? "on" : "off"; var_is_set = true; }
                    else if (strcmp(assoc_key, "pipefail") == 0) { val = self->opt_pipefail ? "on" : "off"; var_is_set = true; }
                    else if (strcmp(assoc_key, "extended_glob") == 0 || strcmp(assoc_key, "extendedglob") == 0) { val = self->opt_extended_glob ? "on" : "off"; var_is_set = true; }
                    else if (strcmp(assoc_key, "prompt_subst") == 0 || strcmp(assoc_key, "promptsubst") == 0) { val = self->opt_prompt_subst ? "on" : "off"; var_is_set = true; }
                    else { val = ""; }
                } else if (_stricmp(var_name, "userdirs") == 0 || _stricmp(var_name, "nameddirs") == 0) {
                    char uname_buf[128] = {0};
                    DWORD ulen = sizeof(uname_buf);
                    GetUserNameA(uname_buf, &ulen);
                    if (_stricmp(assoc_key, uname_buf) == 0 || _stricmp(assoc_key, "HOME") == 0 || strcmp(assoc_key, "~") == 0) {
                        if (GetEnvironmentVariableA("HOME", env_buf, sizeof(env_buf)) > 0 ||
                            GetEnvironmentVariableA("USERPROFILE", env_buf, sizeof(env_buf)) > 0) {
                            val = env_buf;
                            var_is_set = true;
                        } else {
                            val = "";
                        }
                    } else {
                        val = shell_assoc_get(self, var_name, assoc_key);
                        var_is_set = (val != NULL);
                        if (!val) val = "";
                    }
                } else if (_stricmp(var_name, "jobstates") == 0) {
                    int jid = atoi(assoc_key);
                    val = "";
                    if (self->job_mgr && jid > 0) {
                        for (int ji = 0; ji < self->job_mgr->count; ji++) {
                            if (self->job_mgr->jobs[ji].id == jid) {
                                const char *st = (self->job_mgr->jobs[ji].state == JOB_RUNNING) ? "running" :
                                                 (self->job_mgr->jobs[ji].state == JOB_STOPPED) ? "suspended" : "done";
                                snprintf(env_buf, sizeof(env_buf), "%s:%s:%lu=%s",
                                         st, self->job_mgr->jobs[ji].is_current ? "+" : "",
                                         (unsigned long)self->job_mgr->jobs[ji].pid, st);
                                val = env_buf;
                                var_is_set = true;
                                break;
                            }
                        }
                    }
                } else {
                    val = shell_assoc_get(self, var_name, assoc_key);
                    var_is_set = (val != NULL);
                    if (!val) val = "";
                }
            } else if (shell_assoc_is_declared(self, var_name)) {
                bool want_keys = (strchr(zsh_flags, 'k') != NULL);
                bool want_vals = (strchr(zsh_flags, 'v') != NULL);
                shell_assoc_collect(self, var_name, want_keys, (want_keys && want_vals), env_buf, sizeof(env_buf));
                val = env_buf;
                var_is_set = (env_buf[0] != '\0');
            } else if (zsh_array_exists(self, var_name)) {
                if (sub_search != '\0') {
                    int alen = zsh_array_len(self, var_name);
                    int match_idx = alen + 1;
                    const char *match_val = "";
                    for (int ai = 1; ai <= alen; ai++) {
                        const char *elem = zsh_array_get_elem(self, var_name, ai);
                        if (elem && zsh_glob_match_pattern(sub_pat, elem)) {
                            match_idx = ai;
                            match_val = elem;
                            break;
                        }
                    }
                    if (sub_search == 'i') {
                        snprintf(env_buf, sizeof(env_buf), "%d", match_idx);
                        val = env_buf;
                    } else {
                        val = match_val;
                    }
                    bracket = NULL;
                } else if (op == 'L') {
                    snprintf(env_buf, sizeof(env_buf), "%d", zsh_array_len(self, var_name));
                    val = env_buf;
                    op = '\0';
                } else if (has_index && slice_end < 0) {
                    int actual_idx = (self->opt_ksh_arrays && array_idx >= 0) ? (array_idx + 1) : array_idx;
                    val = zsh_array_get_elem(self, var_name, actual_idx);
                    bracket = NULL;
                } else {
                    zsh_array_join(self, var_name, " ", has_index ? array_idx : 1,
                                   (slice_end >= 0) ? slice_end : -1, env_buf, sizeof(env_buf));
                    val = env_buf;
                    if (is_count) {
                        snprintf(env_buf, sizeof(env_buf), "%d", zsh_array_len(self, var_name));
                        val = env_buf;
                    }
                    bracket = NULL;
                }
            } else {
            const char *resolved_name = local_var_resolve_nameref(self, var_name);
            const char *lval = local_var_get(self, resolved_name);
            if (lval) {
                val = lval;
            } else if (_stricmp(resolved_name, "PWD") == 0) {
                val = self->cwd;
            } else if (_stricmp(resolved_name, "OLDPWD") == 0) {
                val = self->oldpwd;
            } else if (_stricmp(resolved_name, "RANDOM") == 0) {
                snprintf(env_buf, sizeof(env_buf), "%d", rand() % 32768);
                val = env_buf;
            } else if (_stricmp(resolved_name, "SECONDS") == 0) {
                DWORD now = GetTickCount();
                DWORD el = self ? (now - self->start_tick) / 1000 : 0;
                snprintf(env_buf, sizeof(env_buf), "%lu", el);
                val = env_buf;
            } else if (_stricmp(resolved_name, "LINENO") == 0) {
                snprintf(env_buf, sizeof(env_buf), "%d", (self && self->current_lineno > 0) ? self->current_lineno : 1);
                val = env_buf;
            } else if (_stricmp(resolved_name, "EPOCHSECONDS") == 0) {
                time_t t = time(NULL);
                snprintf(env_buf, sizeof(env_buf), "%lld", (long long)t);
                val = env_buf;
            } else if (_stricmp(resolved_name, "EPOCHREALTIME") == 0) {
                FILETIME ft;
                GetSystemTimeAsFileTime(&ft);
                unsigned long long t100ns = (((unsigned long long)ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
                unsigned long long unix_us = (t100ns - 116444736000000000ULL) / 10;
                time_t secs = unix_us / 1000000;
                unsigned int us = (unsigned int)(unix_us % 1000000);
                snprintf(env_buf, sizeof(env_buf), "%lld.%06u", (long long)secs, us);
                val = env_buf;
            } else if (_stricmp(resolved_name, "pipestatus") == 0 || _stricmp(resolved_name, "PIPESTATUS") == 0) {
                if (has_index) {
                    int pidx = (_stricmp(resolved_name, "pipestatus") == 0) ? ((array_idx > 0) ? array_idx - 1 : 0) : array_idx;
                    int ec = (pidx >= 0 && pidx < self->pipestatus_count) ? self->pipestatus[pidx] : 0;
                    snprintf(env_buf, sizeof(env_buf), "%d", ec);
                    val = env_buf;
                } else {
                    char pipe_buf[128] = {0};
                    int cnt = (self->pipestatus_count > 0) ? self->pipestatus_count : 1;
                    for (int pi = 0; pi < cnt; pi++) {
                        char num[16];
                        snprintf(num, sizeof(num), "%d", self->pipestatus[pi]);
                        strncat(pipe_buf, num, sizeof(pipe_buf) - strlen(pipe_buf) - 1);
                        if (pi < cnt - 1) strncat(pipe_buf, " ", sizeof(pipe_buf) - strlen(pipe_buf) - 1);
                    }
                    strncpy(env_buf, pipe_buf, sizeof(env_buf) - 1);
                    val = env_buf;
                }
            } else if (_stricmp(resolved_name, "dirstack") == 0) {
                if (has_index && array_idx >= 1 && array_idx <= self->dirstack_count) {
                    val = self->dirstack[array_idx - 1];
                    var_is_set = true;
                } else {
                    env_buf[0] = '\0';
                    for (int di = 0; di < self->dirstack_count; di++) {
                        if (di > 0) strncat(env_buf, " ", sizeof(env_buf) - strlen(env_buf) - 1);
                        strncat(env_buf, self->dirstack[di], sizeof(env_buf) - strlen(env_buf) - 1);
                    }
                    val = env_buf;
                    var_is_set = (self->dirstack_count > 0);
                }
                bracket = NULL;
            } else if (_stricmp(resolved_name, "functions") == 0) {
                env_buf[0] = '\0';
                for (UserFunc *uf = self->func_table; uf; uf = uf->next) {
                    if (env_buf[0]) strncat(env_buf, " ", sizeof(env_buf) - strlen(env_buf) - 1);
                    strncat(env_buf, uf->name, sizeof(env_buf) - strlen(env_buf) - 1);
                }
                val = env_buf;
            } else if (_stricmp(resolved_name, "aliases") == 0) {
                env_buf[0] = '\0';
                for (size_t ai = 0; ai < self->alias_mgr->count; ai++) {
                    if (env_buf[0]) strncat(env_buf, " ", sizeof(env_buf) - strlen(env_buf) - 1);
                    strncat(env_buf, self->alias_mgr->entries[ai].name, sizeof(env_buf) - strlen(env_buf) - 1);
                }
                val = env_buf;
            } else if (_stricmp(resolved_name, "options") == 0) {
                snprintf(env_buf, sizeof(env_buf), "autocd=%s autopair=%s correct=%s errexit=%s pipefail=%s extended_glob=%s",
                         self->opt_autocd ? "on" : "off",
                         self->opt_autopair ? "on" : "off",
                         self->opt_correct ? "on" : "off",
                         self->opt_errexit ? "on" : "off",
                         self->opt_pipefail ? "on" : "off",
                         self->opt_extended_glob ? "on" : "off");
                val = env_buf;
            } else {
                DWORD len = GetEnvironmentVariableA(resolved_name, env_buf, sizeof(env_buf));
                if (len > 0 && len < sizeof(env_buf)) {
                    val = env_buf;
                }
            }
            if (is_bang && !is_count && val && *val) {
                const char *indir_name = local_var_resolve_nameref(self, val);
                const char *il = local_var_get(self, indir_name);
                if (il) {
                    val = il;
                } else if (GetEnvironmentVariableA(indir_name, env_buf, sizeof(env_buf)) > 0) {
                    val = env_buf;
                } else {
                    val = "";
                }
            }
            }

            char result_buf[NTZSH_MAX_INPUT] = {0};

            /* Array indexing and slicing for general variables */
            if (bracket && val && _stricmp(var_name, "pipestatus") != 0 && _stricmp(var_name, "PIPESTATUS") != 0) {
                char val_copy[NTZSH_MAX_INPUT];
                strncpy(val_copy, val, sizeof(val_copy) - 1);
                val_copy[sizeof(val_copy) - 1] = '\0';
                char *words[256];
                int wcnt = 0;
                char *wp = val_copy;
                while (*wp && wcnt < 256) {
                    while (*wp == ' ' || *wp == '\t') wp++;
                    if (!*wp) break;
                    words[wcnt++] = wp;
                    while (*wp && *wp != ' ' && *wp != '\t') wp++;
                    if (*wp) *wp++ = '\0';
                }
                if (slice_end > 0) {
                    int s = (array_idx > 0) ? array_idx - 1 : 0;
                    int e = (slice_end <= wcnt) ? slice_end : wcnt;
                    result_buf[0] = '\0';
                    for (int w = s; w < e && w < wcnt; w++) {
                        strncat(result_buf, words[w], sizeof(result_buf) - strlen(result_buf) - 1);
                        if (w < e - 1) strncat(result_buf, " ", sizeof(result_buf) - strlen(result_buf) - 1);
                    }
                    val = result_buf;
                } else if (has_index) {
                    int act_idx = -1;
                    if (array_idx > 0) act_idx = array_idx - 1;
                    else if (array_idx < 0) act_idx = wcnt + array_idx;
                    if (act_idx >= 0 && act_idx < wcnt) {
                        strncpy(result_buf, words[act_idx], sizeof(result_buf) - 1);
                        result_buf[sizeof(result_buf) - 1] = '\0';
                        val = result_buf;
                    } else {
                        val = "";
                    }
                }
            }

            /* Handle POSIX Parameter Expansion Modifiers */
            if (op == 'L') {
                if (is_count) {
                    int cnt = 0;
                    const char *cp = val ? val : "";
                    while (*cp) {
                        while (*cp == ' ' || *cp == '\t') cp++;
                        if (*cp) {
                            cnt++;
                            while (*cp && *cp != ' ' && *cp != '\t') cp++;
                        }
                    }
                    snprintf(result_buf, sizeof(result_buf), "%d", cnt);
                    val = result_buf;
                } else {
                    snprintf(result_buf, sizeof(result_buf), "%zu", val ? strlen(val) : 0);
                    val = result_buf;
                }
            } else if (op == ':') {
                if (op_extra == '-') {
                    if (!val || *val == '\0') val = pattern_arg;
                } else if (op_extra == '=') {
                    if (!val || *val == '\0') {
                        val = pattern_arg;
                        SetEnvironmentVariableA(var_name, pattern_arg);
                        if (self->call_stack) local_var_set(self, var_name, pattern_arg);
                    }
                } else if (op_extra == '+') {
                    if (val && *val != '\0') val = pattern_arg;
                    else val = "";
                } else if (op_extra == '?') {
                    if (!val || *val == '\0') {
                        fprintf(stderr, "ntzsh: %s: %s\n", var_name, pattern_arg ? pattern_arg : "parameter null or not set");
                        self->last_exit_code = 1;
                        val = "";
                    }
                }
            } else if (op == 'S' && val) {
                int offset = 0;
                int length = (int)strlen(val);
                char *colon2 = strchr(pattern_arg, ':');
                if (colon2) {
                    offset = atoi(pattern_arg);
                    length = atoi(colon2 + 1);
                } else {
                    offset = atoi(pattern_arg);
                }
                int vlen = (int)strlen(val);
                if (offset < 0) offset = vlen + offset;
                if (offset < 0) offset = 0;
                if (offset < vlen) {
                    const char *pstart = val + offset;
                    int max_take = vlen - offset;
                    if (length > max_take) length = max_take;
                    if (length < 0) length = 0;
                    if (length >= (int)sizeof(result_buf)) length = (int)sizeof(result_buf) - 1;
                    strncpy(result_buf, pstart, length);
                    result_buf[length] = '\0';
                    val = result_buf;
                } else {
                    val = "";
                }
            } else if (op == '#' && val && pattern_arg) {
                size_t plen = strlen(pattern_arg);
                if (strncmp(val, pattern_arg, plen) == 0) {
                    val += plen;
                }
            } else if (op == '%' && val && pattern_arg) {
                size_t vlen = strlen(val);
                size_t plen = strlen(pattern_arg);
                if (vlen >= plen && strcmp(val + vlen - plen, pattern_arg) == 0) {
                    size_t rem_len = vlen - plen;
                    if (rem_len >= sizeof(result_buf)) rem_len = sizeof(result_buf) - 1;
                    strncpy(result_buf, val, rem_len);
                    result_buf[rem_len] = '\0';
                    val = result_buf;
                }
            } else if (op == '/' && val && pattern_arg) {
                const char *slash2 = strchr(pattern_arg, '/');
                char find_str[128] = {0};
                const char *replace_str = "";
                if (slash2) {
                    size_t flen = slash2 - pattern_arg;
                    if (flen >= sizeof(find_str)) flen = sizeof(find_str) - 1;
                    strncpy(find_str, pattern_arg, flen);
                    find_str[flen] = '\0';
                    replace_str = slash2 + 1;
                } else {
                    strncpy(find_str, pattern_arg, sizeof(find_str) - 1);
                    find_str[sizeof(find_str) - 1] = '\0';
                }

                if (find_str[0] != '\0') {
                    char *out_p = result_buf;
                    char *out_end = result_buf + sizeof(result_buf) - 1;
                    const char *vp = val;
                    size_t flen = strlen(find_str);
                    size_t rlen = strlen(replace_str);
                    bool replace_all = (op_extra == '/');

                    while (*vp && out_p < out_end) {
                        if (strncmp(vp, find_str, flen) == 0) {
                            for (size_t k = 0; k < rlen && out_p < out_end; k++) *out_p++ = replace_str[k];
                            vp += flen;
                            if (!replace_all) {
                                while (*vp && out_p < out_end) *out_p++ = *vp++;
                                break;
                            }
                        } else {
                            *out_p++ = *vp++;
                        }
                    }
                    *out_p = '\0';
                    val = result_buf;
                }
            }

            if ((op == '^' || op == ',') && val) {
                strncpy(result_buf, val, sizeof(result_buf) - 1);
                result_buf[sizeof(result_buf) - 1] = '\0';
                if (op == '^') {
                    if (op_extra == '^') {
                        for (char *q = result_buf; *q; q++) *q = (char)toupper((unsigned char)*q);
                    } else if (result_buf[0]) {
                        result_buf[0] = (char)toupper((unsigned char)result_buf[0]);
                    }
                } else {
                    if (op_extra == ',') {
                        for (char *q = result_buf; *q; q++) *q = (char)tolower((unsigned char)*q);
                    } else if (result_buf[0]) {
                        result_buf[0] = (char)tolower((unsigned char)result_buf[0]);
                    }
                }
                val = result_buf;
            }
            if (op == 'M' && val && pattern_arg) {
                strncpy(result_buf, val, sizeof(result_buf) - 1);
                const char *mp = pattern_arg;
                while (*mp) {
                    if (*mp == ':') { mp++; continue; }
                    apply_zsh_modifier(*mp, result_buf, sizeof(result_buf));
                    mp++;
                }
                val = result_buf;
            }
            if (unbraced_mods[0] != '\0' && val) {
                strncpy(result_buf, val, sizeof(result_buf) - 1);
                for (size_t mi = 0; unbraced_mods[mi]; mi++) {
                    apply_zsh_modifier(unbraced_mods[mi], result_buf, sizeof(result_buf));
                }
                val = result_buf;
            }
            if (zsh_flags[0] != '\0' && val) {
                strncpy(result_buf, val, sizeof(result_buf) - 1);
                result_buf[sizeof(result_buf) - 1] = '\0';
                for (size_t fi = 0; zsh_flags[fi]; fi++) {
                    if (zsh_flags[fi] == 'U') {
                        for (char *q = result_buf; *q; q++) *q = (char)toupper((unsigned char)*q);
                    } else if (zsh_flags[fi] == 'L') {
                        for (char *q = result_buf; *q; q++) *q = (char)tolower((unsigned char)*q);
                    } else if (zsh_flags[fi] == 'C') {
                        bool word_start = true;
                        for (char *q = result_buf; *q; q++) {
                            if (isspace((unsigned char)*q)) { word_start = true; }
                            else if (word_start) { *q = (char)toupper((unsigned char)*q); word_start = false; }
                            else { *q = (char)tolower((unsigned char)*q); }
                        }
                    } else if (zsh_flags[fi] == 'f') {
                        for (char *q = result_buf; *q; q++) {
                            if (*q == '\r' || *q == '\n') *q = ' ';
                        }
                    } else if (zsh_flags[fi] == 'P') {
                        char indir[NTZSH_MAX_INPUT] = {0};
                        const char *il = local_var_get(self, result_buf);
                        if (il) {
                            strncpy(result_buf, il, sizeof(result_buf) - 1);
                        } else if (GetEnvironmentVariableA(result_buf, indir, sizeof(indir)) > 0) {
                            strncpy(result_buf, indir, sizeof(result_buf) - 1);
                        } else {
                            result_buf[0] = '\0';
                        }
                    } else if (zsh_flags[fi] == 's' && zsh_flags[fi + 1] != '\0') {
                        char delim = zsh_flags[fi + 1];
                        const char *sep_end = strchr(zsh_flags + fi + 2, delim);
                        if (sep_end) {
                            char sep = zsh_flags[fi + 2];
                            if (sep && sep != delim) {
                                for (char *q = result_buf; *q; q++) {
                                    if (*q == sep) *q = ' ';
                                }
                            }
                            fi = (size_t)(sep_end - zsh_flags);
                        }
                    } else if (zsh_flags[fi] == 'j' && zsh_flags[fi + 1] != '\0') {
                        char delim = zsh_flags[fi + 1];
                        const char *sep_end = strchr(zsh_flags + fi + 2, delim);
                        if (sep_end) {
                            char sep = zsh_flags[fi + 2];
                            if (sep && sep != delim) {
                                for (char *q = result_buf; *q; q++) {
                                    if (*q == ' ') *q = sep;
                                }
                            }
                            fi = (size_t)(sep_end - zsh_flags);
                        }
                    } else if (zsh_flags[fi] == 'e') {
                        char exp_eval[NTZSH_MAX_INPUT] = {0};
                        shell_expand_variables_internal(self, result_buf, exp_eval, sizeof(exp_eval), depth + 1);
                        strncpy(result_buf, exp_eval, sizeof(result_buf) - 1);
                        result_buf[sizeof(result_buf) - 1] = '\0';
                    } else if (zsh_flags[fi] == 'q') {
                        char qbuf[NTZSH_MAX_INPUT] = {0};
                        size_t qi = 0;
                        qbuf[qi++] = '\'';
                        for (char *q = result_buf; *q && qi + 5 < sizeof(qbuf); q++) {
                            if (*q == '\'') {
                                qbuf[qi++] = '\''; qbuf[qi++] = '\\'; qbuf[qi++] = '\''; qbuf[qi++] = '\'';
                            } else {
                                qbuf[qi++] = *q;
                            }
                        }
                        qbuf[qi++] = '\'';
                        qbuf[qi] = '\0';
                        strncpy(result_buf, qbuf, sizeof(result_buf) - 1);
                    } else if (zsh_flags[fi] == 'Q') {
                        char qbuf[NTZSH_MAX_INPUT] = {0};
                        size_t qi = 0;
                        const char *p = result_buf;
                        while (*p && qi + 1 < sizeof(qbuf)) {
                            if (*p == '\'' || *p == '"') {
                                char q = *p++;
                                while (*p && *p != q && qi + 1 < sizeof(qbuf)) {
                                    if (q == '"' && *p == '\\' && *(p + 1)) p++;
                                    qbuf[qi++] = *p++;
                                }
                                if (*p == q) p++;
                            } else if (*p == '\\' && *(p + 1)) {
                                p++;
                                qbuf[qi++] = *p++;
                            } else {
                                qbuf[qi++] = *p++;
                            }
                        }
                        qbuf[qi] = '\0';
                        strncpy(result_buf, qbuf, sizeof(result_buf) - 1);
                    }
                }
                val = result_buf;
            }

            if (check_set) {
                if (!var_is_set) {
                    if (val && *val != '\0') var_is_set = true;
                    else if (!has_assoc_key && local_var_get(self, var_name) != NULL) var_is_set = true;
                    else if (!has_assoc_key && GetEnvironmentVariableA(var_name, env_buf, sizeof(env_buf)) > 0) var_is_set = true;
                }
                val = var_is_set ? "1" : "0";
            }

            if (val) {
                while (*val && dst < end) *dst++ = *val++;
            }
        } else {
            *dst++ = *src++;
        }
    }
    *dst = '\0';
}
