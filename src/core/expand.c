/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "shell.h"
#include "zsh_omz.h"
#include "shell_utils.h"
#include "../io/redir.h"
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
    if (!e->array_name) { free(e); return; }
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
    if (!e->array_name || !e->key || !e->value) {
        free(e->array_name);
        free(e->key);
        free(e->value);
        free(e);
        return;
    }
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

static void append_ifs_split(Shell *self, const char *val, bool in_double, char **dst, char *end) {
    if (!val) return;
    if (in_double || !self || (!self->opt_posix && !self->opt_sh_word_split)) {
        while (*val && *dst < end) *(*dst)++ = *val++;
        return;
    }
    char ifs_buf[64];
    bool ifs_set = false;
    const char *ifs = shell_var_get_scalar(self, "IFS", ifs_buf, sizeof(ifs_buf), &ifs_set);
    if (!ifs_set) ifs = " \t\n";
    if (!*ifs) {
        while (*val && *dst < end) *(*dst)++ = *val++;
        return;
    }

    const char *p = val;
    bool first_field = true;
    while (*p && *dst < end) {
        while (*p && (*p == ' ' || *p == '\t' || *p == '\n') && strchr(ifs, *p) != NULL) p++;
        if (!*p) break;
        if (!first_field && *dst < end) *(*dst)++ = ' ';
        first_field = false;

        const char *fstart = p;
        bool need_quote = false;
        while (*p && strchr(ifs, *p) == NULL) {
            if (*p == ' ' || *p == '\t') need_quote = true;
            p++;
        }
        if (need_quote && *dst < end) *(*dst)++ = '"';
        for (const char *q = fstart; q < p && *dst < end; q++) {
            if (need_quote && (*q == '"' || *q == '\\') && *dst + 1 < end) *(*dst)++ = '\\';
            *(*dst)++ = *q;
        }
        if (need_quote && *dst < end) *(*dst)++ = '"';
        if (*p && strchr(ifs, *p) != NULL) p++;
    }
}

static void run_subcmd_and_capture(Shell *self, const char *subcmd, bool in_double, char **dst, char *end) {
    if (!self || !subcmd) return;
    char temp_dir[MAX_PATH], temp_file[MAX_PATH];
    if (GetTempPathA(sizeof(temp_dir), temp_dir) == 0 ||
        GetTempFileNameA(temp_dir, "nzc", 0, temp_file) == 0) {
        return;
    }

    char saved_cwd[MAX_PATH] = {0};
    DWORD sc_len = GetCurrentDirectoryA(sizeof(saved_cwd), saved_cwd);
    if (sc_len == 0 || sc_len >= sizeof(saved_cwd)) {
        strncpy(saved_cwd, self->cwd, sizeof(saved_cwd) - 1);
        saved_cwd[sizeof(saved_cwd) - 1] = '\0';
    }
    char *env_snapshot = GetEnvironmentStringsA();
    ShellVar *vars_snapshot = shell_vars_snapshot(self);
    bool saved_running = self->running;
    int saved_exit_code = self->exit_code;
    char *saved_traps[10] = {0};
    shell_traps_enter_subshell(self, saved_traps);

    RedirInfo rinfo;
    memset(&rinfo, 0, sizeof(rinfo));
    rinfo.has_stdout = true;
    strncpy(rinfo.stdout_file, temp_file, sizeof(rinfo.stdout_file) - 1);
    RedirContext rctx;
    if (redir_apply_crt(&rinfo, &rctx)) {
        self->vptr->execute_line(self, subcmd);
        fflush(stdout);
        redir_restore_crt(&rctx);
    }
    redir_info_free(&rinfo);

    SetCurrentDirectoryA(saved_cwd);
    strncpy(self->cwd, saved_cwd, sizeof(self->cwd) - 1);
    self->cwd[sizeof(self->cwd) - 1] = '\0';
    shell_traps_leave_subshell(self, saved_traps);
    shell_vars_restore(self, vars_snapshot);
    self->running = saved_running;
    self->exit_code = saved_exit_code;
    if (env_snapshot) {
        char *cur_env = GetEnvironmentStringsA();
        if (cur_env) {
            for (char *cp = cur_env; *cp; cp += strlen(cp) + 1) {
                if (*cp == '=') continue;
                char *eq = strchr(cp, '=');
                if (eq) {
                    *eq = '\0';
                    SetEnvironmentVariableA(cp, NULL);
                    *eq = '=';
                }
            }
            FreeEnvironmentStringsA(cur_env);
        }
        for (char *sp = env_snapshot; *sp; sp += strlen(sp) + 1) {
            if (*sp == '=') continue;
            char *eq = strchr(sp, '=');
            if (eq) {
                *eq = '\0';
                SetEnvironmentVariableA(sp, eq + 1);
                *eq = '=';
            }
        }
        FreeEnvironmentStringsA(env_snapshot);
    }

    FILE *cf = fopen(temp_file, "rb");
    if (cf) {
        char *cap = (char *)malloc(NTZSH_MAX_INPUT);
        if (cap) {
            size_t rd = fread(cap, 1, NTZSH_MAX_INPUT - 1, cf);
            while (rd > 0 && (cap[rd - 1] == '\n' || cap[rd - 1] == '\r')) rd--;
            cap[rd] = '\0';
            append_ifs_split(self, cap, in_double, dst, end);
            free(cap);
        }
        fclose(cf);
    }
    DeleteFileA(temp_file);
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
    bool in_double = false;

    struct ExpandScratch {
        char nest_val[NTZSH_MAX_INPUT];
        char env_buf[NTZSH_MAX_INPUT];
        char result_buf[NTZSH_MAX_INPUT];
    } *es = (struct ExpandScratch *)calloc(1, sizeof(*es));
    if (!es) {
        output[0] = '\0';
        return;
    }
    #define nest_val (es->nest_val)
    #define env_buf (es->env_buf)
    #define result_buf (es->result_buf)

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

        if (*src == '\\' && !in_single && src[1]) {
            if (!in_double || src[1] == '$' || src[1] == '`' || src[1] == '"' || src[1] == '\\') {
                *dst++ = *src++;
                if (dst < end) *dst++ = *src++;
                continue;
            }
        }

        if (*src == '\'' && !in_double) {
            in_single = !in_single;
            *dst++ = *src++;
            continue;
        }
        if (*src == '"' && !in_single) {
            in_double = !in_double;
            *dst++ = *src++;
            continue;
        }

        /* Tilde expansion: ~ and ~user (skip standalone =~ operator) */
        if (!in_single && !in_double && *src == '~' &&
            (src == input || *(src - 1) == ' ' || *(src - 1) == '\t' ||
             (*(src - 1) == '=' && (src == input + 1 || (*(src - 2) != ' ' && *(src - 2) != '\t'))))) {
            if (*(src + 1) == '/' || *(src + 1) == '\\' || *(src + 1) == ' ' || *(src + 1) == '\t' || *(src + 1) == '\0') {
                char home[MAX_PATH] = {0};
                DWORD hlen = GetEnvironmentVariableA("USERPROFILE", home, sizeof(home));
                if (hlen == 0 || hlen >= sizeof(home)) {
                    hlen = GetEnvironmentVariableA("HOME", home, sizeof(home));
                }
                if (hlen == 0 || hlen >= sizeof(home)) {
                    strcpy(home, ".");
                }
                const char *h = home;
                while (*h && dst < end) *dst++ = *h++;
                src++;
                continue;
            } else if (isalnum((unsigned char)*(src + 1)) || *(src + 1) == '_' || *(src + 1) == '-' || *(src + 1) == '.') {
                const char *uend = src + 1;
                while (*uend && *uend != '/' && *uend != '\\' && *uend != ' ' && *uend != '\t') uend++;
                size_t ulen = (size_t)(uend - (src + 1));
                char uname[128] = {0};
                if (ulen < sizeof(uname)) {
                    memcpy(uname, src + 1, ulen);
                    uname[ulen] = '\0';
                    char cur_user[128] = {0};
                    DWORD culen = sizeof(cur_user);
                    char resolved_home[MAX_PATH] = {0};
                    if (GetUserNameA(cur_user, &culen) && _stricmp(uname, cur_user) == 0) {
                        DWORD hlen = GetEnvironmentVariableA("USERPROFILE", resolved_home, sizeof(resolved_home));
                        if (hlen == 0 || hlen >= sizeof(resolved_home)) {
                            GetEnvironmentVariableA("HOME", resolved_home, sizeof(resolved_home));
                        }
                    } else {
                        char sysdrv[16] = "C:";
                        GetEnvironmentVariableA("SystemDrive", sysdrv, sizeof(sysdrv));
                        snprintf(resolved_home, sizeof(resolved_home), "%s\\Users\\%s", sysdrv, uname);
                        DWORD attr = GetFileAttributesA(resolved_home);
                        if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
                            resolved_home[0] = '\0';
                        }
                    }
                    if (resolved_home[0]) {
                        const char *h = resolved_home;
                        while (*h && dst < end) *dst++ = *h++;
                        src = uend;
                        continue;
                    }
                }
            }
        }

        /* Arithmetic expansion: $(( ... )) */
        if (!in_single && src[0] == '$' && src[1] == '(' && src[2] == '(') {
            src += 3;
            char *expr = (char *)malloc(NTZSH_MAX_INPUT);
            char *exp_expr = (char *)malloc(NTZSH_MAX_INPUT);
            if (!expr || !exp_expr) { free(expr); free(exp_expr); break; }
            char *ep = expr;
            int depth_parens = 1;
            while (*src && depth_parens > 0 && ep < expr + NTZSH_MAX_INPUT - 2) {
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
            shell_expand_variables_internal(self, expr, exp_expr, NTZSH_MAX_INPUT, depth + 1);

            bool err = false;
            NumberValue res = math_eval(exp_expr, shell_var_lookup, shell_var_set, self, &err);
            free(expr);
            free(exp_expr);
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
            char *subcmd = (char *)malloc(NTZSH_MAX_INPUT);
            if (!subcmd) continue;
            size_t si = 0;
            int pdepth = 1;
            bool sub_sq = false, sub_dq = false;
            while (*src && pdepth > 0 && si < NTZSH_MAX_INPUT - 1) {
                if (*src == '\\' && !sub_sq && src[1]) {
                    subcmd[si++] = *src++;
                    if (si < NTZSH_MAX_INPUT - 1) subcmd[si++] = *src++;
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
            if (is_out_sub && (!self || self->procsub_out_count >= 16)) {
                free(subcmd);
                continue;
            }
            if (GetTempPathA(sizeof(temp_dir), temp_dir) > 0 &&
                GetTempFileNameA(temp_dir, "nzp", 0, temp_file) > 0) {
                if (is_out_sub) {
                    self->procsub_out_files[self->procsub_out_count] = _strdup(temp_file);
                    self->procsub_out_cmds[self->procsub_out_count] = _strdup(subcmd);
                    self->procsub_out_count++;
                } else {
                    RedirInfo rinfo;
                    memset(&rinfo, 0, sizeof(rinfo));
                    rinfo.has_stdout = true;
                    strncpy(rinfo.stdout_file, temp_file, sizeof(rinfo.stdout_file) - 1);
                    RedirContext rctx;
                    if (redir_apply_crt(&rinfo, &rctx)) {
                        self->vptr->execute_line(self, subcmd);
                        redir_restore_crt(&rctx);
                    }
                    redir_info_free(&rinfo);
                }
                const char *tp = temp_file;
                while (*tp && dst < end) *dst++ = *tp++;
            }
            free(subcmd);
            continue;
        }

        /* Command substitution: $( ... ) with nested paren & quote support */
        if (!in_single && src[0] == '$' && src[1] == '(' && src[2] != '(') {
            src += 2;
            char *subcmd = (char *)malloc(NTZSH_MAX_INPUT);
            if (!subcmd) continue;
            size_t si = 0;
            int pdepth = 1;
            bool sub_sq = false, sub_dq = false;
            while (*src && pdepth > 0 && si < NTZSH_MAX_INPUT - 1) {
                if (*src == '\\' && !sub_sq && src[1]) {
                    subcmd[si++] = *src++;
                    if (si < NTZSH_MAX_INPUT - 1) subcmd[si++] = *src++;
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
                free(subcmd);
                continue;
            }

            run_subcmd_and_capture(self, subcmd, in_double, &dst, end);
            free(subcmd);
            continue;
        }

        /* Backtick command substitution: ` ... ` */
        if (!in_single && *src == '`') {
            src++;
            char *subcmd = (char *)malloc(NTZSH_MAX_INPUT);
            if (!subcmd) continue;
            size_t si = 0;
            while (*src && *src != '`' && si < NTZSH_MAX_INPUT - 1) {
                if (*src == '\\' && (src[1] == '$' || src[1] == '`' || src[1] == '\\')) {
                    src++;
                }
                subcmd[si++] = *src++;
            }
            if (*src == '`') src++;
            subcmd[si] = '\0';
            run_subcmd_and_capture(self, subcmd, in_double, &dst, end);
            free(subcmd);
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
            } else if (*src == '-') {
                src++;
                char flags_buf[16];
                size_t fi = 0;
                if (self->opt_allexport) flags_buf[fi++] = 'a';
                if (self->opt_errexit)   flags_buf[fi++] = 'e';
                if (self->opt_noglob)    flags_buf[fi++] = 'f';
                if (self->opt_nounset)   flags_buf[fi++] = 'u';
                if (self->opt_xtrace)    flags_buf[fi++] = 'x';
                if (self->opt_noclobber) flags_buf[fi++] = 'C';
                flags_buf[fi] = '\0';
                const char *fp = flags_buf;
                while (*fp && dst < end) *dst++ = *fp++;
                continue;
            } else if (*src == '*' || *src == '@') {
                char sym = *src++;
                int cnt = self->call_stack ? self->call_stack->argc : self->script_argc;
                char **v = self->call_stack ? self->call_stack->argv : self->script_argv;
                if (sym == '@' && in_double) {
                    if (cnt == 0 && dst > output && *(dst - 1) == '"' && *src == '"') {
                        dst--;
                        src++;
                        in_double = false;
                    } else if (v) {
                        for (int a = 0; a < cnt; a++) {
                            if (a > 0) {
                                if (dst < end) *dst++ = '"';
                                if (dst < end) *dst++ = ' ';
                                if (dst < end) *dst++ = '"';
                            }
                            const char *parg = v[a];
                            if (parg) {
                                while (*parg && dst < end) {
                                    if ((*parg == '"' || *parg == '\\') && dst + 1 < end) *dst++ = '\\';
                                    *dst++ = *parg++;
                                }
                            }
                        }
                    }
                } else if (v) {
                    char sep = ' ';
                    if (sym == '*' && in_double) {
                        char ibuf[16];
                        bool iset = false;
                        const char *ifs = shell_var_get_scalar(self, "IFS", ibuf, sizeof(ibuf), &iset);
                        if (iset) sep = ifs[0]; /* '\0' if IFS="" */
                    }
                    for (int a = 0; a < cnt; a++) {
                        const char *parg = v[a];
                        if (parg) {
                            if (!in_double) append_ifs_split(self, parg, false, &dst, end);
                            else while (*parg && dst < end) *dst++ = *parg++;
                        }
                        if (a < cnt - 1 && sep != '\0' && dst < end) *dst++ = sep;
                    }
                }
                continue;
            } else if (isdigit((unsigned char)*src)) {
                int pos = *src - '0';
                src++;
                if (pos == 0) {
                    const char *a0 = (self && self->argv0) ? self->argv0 : "ntzsh";
                    while (*a0 && dst < end) *dst++ = *a0++;
                    continue;
                }
                int cnt = self->call_stack ? self->call_stack->argc : self->script_argc;
                char **v = self->call_stack ? self->call_stack->argv : self->script_argv;
                if (v && pos > 0 && pos <= cnt && v[pos - 1]) {
                    append_ifs_split(self, v[pos - 1], in_double, &dst, end);
                }
                continue;
            }

            char var_expr[512];
            size_t i = 0;
            bool is_braced = false;
            bool check_set = false;
            bool is_bang = false;
            bool has_nest_val = false;
            nest_val[0] = '\0';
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
                    if (colon[1] == '-' || colon[1] == '=' || colon[1] == '?' || colon[1] == '+' ||
                        colon[1] == '#' || colon[1] == '|' || colon[1] == '*') {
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
                    const char *uncol = NULL;
                    for (const char *p = expr_p; *p; p++) {
                        if (*p == '[' || *p == ']') break;
                        if (p > expr_p && (*p == '-' || *p == '=' || *p == '?' || *p == '+')) {
                            uncol = p;
                            break;
                        }
                    }
                    if (uncol) {
                        size_t nlen = (size_t)(uncol - expr_p);
                        if (nlen < sizeof(var_name)) {
                            strncpy(var_name, expr_p, nlen);
                            var_name[nlen] = '\0';
                        }
                        op = 'U'; /* Uncolonized POSIX modifier: - = ? + */
                        op_extra = *uncol;
                        pattern_arg = uncol + 1;
                    } else {
                        strncpy(var_name, expr_p, sizeof(var_name) - 1);
                    }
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
                        for (int ji = 0; ji < NTZSH_MAX_JOBS; ji++) {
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
                const char *sval = shell_var_get_scalar(self, resolved_name, env_buf, sizeof(env_buf), &var_is_set);
                if (var_is_set && sval) {
                    val = sval;
                }
            }
            if (is_bang && !is_count && val && *val) {
                const char *indir_name = local_var_resolve_nameref(self, val);
                bool indir_set = false;
                const char *ival = shell_var_get_scalar(self, indir_name, env_buf, sizeof(env_buf), &indir_set);
                val = (indir_set && ival) ? ival : "";
            }
            }

            result_buf[0] = '\0';

            /* Array indexing and slicing for general variables */
            if (bracket && val && _stricmp(var_name, "pipestatus") != 0 && _stricmp(var_name, "PIPESTATUS") != 0) {
                char *val_copy = (char *)malloc(NTZSH_MAX_INPUT);
                if (!val_copy) { val = ""; } else {
                strncpy(val_copy, val, NTZSH_MAX_INPUT - 1);
                val_copy[NTZSH_MAX_INPUT - 1] = '\0';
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
                free(val_copy);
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
                char exp_pat[NTZSH_MAX_INPUT] = {0};
                if (pattern_arg && strchr(pattern_arg, '$') != NULL) {
                    shell_expand_variables_internal(self, pattern_arg, exp_pat, sizeof(exp_pat), depth + 1);
                    pattern_arg = exp_pat;
                }
                if (op_extra == '-') {
                    if (!val || *val == '\0') val = pattern_arg;
                } else if (op_extra == '=') {
                    if (!val || *val == '\0') {
                        val = pattern_arg;
                        if (self->call_stack) local_var_set(self, var_name, pattern_arg);
                        else shell_var_set_scalar(self, var_name, pattern_arg, false);
                    }
                } else if (op_extra == '+') {
                    if (val && *val != '\0') val = pattern_arg;
                    else val = "";
                } else if (op_extra == '?') {
                    if (!val || *val == '\0') {
                        fprintf(stderr, "ntzsh: %s: %s\n", var_name, (pattern_arg && *pattern_arg) ? pattern_arg : "parameter null or not set");
                        self->last_exit_code = 1;
                        if (!self->is_interactive) {
                            self->exit_code = 1;
                            self->running = false;
                        }
                        val = "";
                    }
                } else if (op_extra == '#' && val && pattern_arg) {
                    bool keep_match = (strchr(zsh_flags, 'M') != NULL);
                    char *fcopy = (char *)malloc(NTZSH_MAX_INPUT);
                    if (fcopy) {
                        strncpy(fcopy, val, NTZSH_MAX_INPUT - 1);
                        fcopy[NTZSH_MAX_INPUT - 1] = '\0';
                        result_buf[0] = '\0';
                        char *sp = NULL;
                        char *tok = strtok_s(fcopy, " \t", &sp);
                        while (tok) {
                            bool m = zsh_glob_match_pattern(pattern_arg, tok);
                            if (keep_match ? m : !m) {
                                if (result_buf[0]) strncat(result_buf, " ", sizeof(result_buf) - strlen(result_buf) - 1);
                                strncat(result_buf, tok, sizeof(result_buf) - strlen(result_buf) - 1);
                            }
                            tok = strtok_s(NULL, " \t", &sp);
                        }
                        free(fcopy);
                        val = result_buf;
                    }
                } else if ((op_extra == '|' || op_extra == '*') && val && pattern_arg) {
                    bool is_intersect = (op_extra == '*');
                    char *fcopy = (char *)malloc(NTZSH_MAX_INPUT);
                    if (fcopy) {
                        strncpy(fcopy, val, NTZSH_MAX_INPUT - 1);
                        fcopy[NTZSH_MAX_INPUT - 1] = '\0';
                        result_buf[0] = '\0';
                        int olen = zsh_array_len(self, pattern_arg);
                        char *sp = NULL;
                        char *tok = strtok_s(fcopy, " \t", &sp);
                        while (tok) {
                            bool in_other = false;
                            for (int oi = 1; oi <= olen; oi++) {
                                const char *oe = zsh_array_get_elem(self, pattern_arg, oi);
                                if (oe && strcmp(oe, tok) == 0) { in_other = true; break; }
                            }
                            if (is_intersect ? in_other : !in_other) {
                                if (result_buf[0]) strncat(result_buf, " ", sizeof(result_buf) - strlen(result_buf) - 1);
                                strncat(result_buf, tok, sizeof(result_buf) - strlen(result_buf) - 1);
                            }
                            tok = strtok_s(NULL, " \t", &sp);
                        }
                        free(fcopy);
                        val = result_buf;
                    }
                }
            } else if (op == 'U') {
                char exp_pat[NTZSH_MAX_INPUT] = {0};
                if (pattern_arg && strchr(pattern_arg, '$') != NULL) {
                    shell_expand_variables_internal(self, pattern_arg, exp_pat, sizeof(exp_pat), depth + 1);
                    pattern_arg = exp_pat;
                }
                if (op_extra == '-') {
                    if (!var_is_set) val = pattern_arg;
                } else if (op_extra == '=') {
                    if (!var_is_set) {
                        val = pattern_arg;
                        if (self->call_stack) local_var_set(self, var_name, pattern_arg);
                        else shell_var_set_scalar(self, var_name, pattern_arg, false);
                    }
                } else if (op_extra == '+') {
                    if (var_is_set) val = pattern_arg;
                    else val = "";
                } else if (op_extra == '?') {
                    if (!var_is_set) {
                        fprintf(stderr, "ntzsh: %s: %s\n", var_name, (pattern_arg && *pattern_arg) ? pattern_arg : "parameter not set");
                        self->last_exit_code = 1;
                        if (!self->is_interactive) {
                            self->exit_code = 1;
                            self->running = false;
                        }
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
                size_t vlen = strlen(val);
                bool has_m = (strchr(zsh_flags, 'M') != NULL);
                bool has_b = (strchr(zsh_flags, 'B') != NULL);
                bool has_e = (strchr(zsh_flags, 'E') != NULL);
                bool longest = (op_extra == '#');
                size_t match_len = (size_t)-1;
                if (strpbrk(pattern_arg, "*?") != NULL) {
                    if (longest) {
                        for (size_t k = vlen; k <= vlen; k--) {
                            char sub[NTZSH_MAX_INPUT];
                            size_t clen = k < sizeof(sub) ? k : sizeof(sub) - 1;
                            memcpy(sub, val, clen);
                            sub[clen] = '\0';
                            if (zsh_glob_match_pattern(pattern_arg, sub)) { match_len = clen; break; }
                            if (k == 0) break;
                        }
                    } else {
                        for (size_t k = 0; k <= vlen; k++) {
                            char sub[NTZSH_MAX_INPUT];
                            size_t clen = k < sizeof(sub) ? k : sizeof(sub) - 1;
                            memcpy(sub, val, clen);
                            sub[clen] = '\0';
                            if (zsh_glob_match_pattern(pattern_arg, sub)) { match_len = clen; break; }
                        }
                    }
                } else {
                    size_t plen = strlen(pattern_arg);
                    if (strncmp(val, pattern_arg, plen) == 0) match_len = plen;
                }
                if (match_len != (size_t)-1) {
                    if (has_b) {
                        snprintf(result_buf, sizeof(result_buf), "1");
                        val = result_buf;
                    } else if (has_e) {
                        snprintf(result_buf, sizeof(result_buf), "%zu", match_len + 1);
                        val = result_buf;
                    } else if (has_m) {
                        if (match_len >= sizeof(result_buf)) match_len = sizeof(result_buf) - 1;
                        memcpy(result_buf, val, match_len);
                        result_buf[match_len] = '\0';
                        val = result_buf;
                    } else {
                        val += match_len;
                    }
                } else if (has_m) {
                    val = "";
                } else if (has_b || has_e) {
                    snprintf(result_buf, sizeof(result_buf), "%zu", vlen + 1);
                    val = result_buf;
                }
            } else if (op == '%' && val && pattern_arg) {
                size_t vlen = strlen(val);
                bool has_m = (strchr(zsh_flags, 'M') != NULL);
                bool has_b = (strchr(zsh_flags, 'B') != NULL);
                bool has_e = (strchr(zsh_flags, 'E') != NULL);
                bool longest = (op_extra == '%');
                size_t match_start = (size_t)-1;
                if (strpbrk(pattern_arg, "*?") != NULL) {
                    if (longest) {
                        for (size_t k = 0; k <= vlen; k++) {
                            if (zsh_glob_match_pattern(pattern_arg, val + k)) { match_start = k; break; }
                        }
                    } else {
                        for (size_t k = vlen; k <= vlen; k--) {
                            if (zsh_glob_match_pattern(pattern_arg, val + k)) { match_start = k; break; }
                            if (k == 0) break;
                        }
                    }
                } else {
                    size_t plen = strlen(pattern_arg);
                    if (vlen >= plen && strcmp(val + vlen - plen, pattern_arg) == 0) match_start = vlen - plen;
                }
                if (match_start != (size_t)-1) {
                    if (has_b) {
                        snprintf(result_buf, sizeof(result_buf), "%zu", match_start + 1);
                        val = result_buf;
                    } else if (has_e) {
                        snprintf(result_buf, sizeof(result_buf), "%zu", vlen + 1);
                        val = result_buf;
                    } else if (has_m) {
                        val += match_start;
                    } else {
                        size_t rem_len = match_start;
                        if (rem_len >= sizeof(result_buf)) rem_len = sizeof(result_buf) - 1;
                        strncpy(result_buf, val, rem_len);
                        result_buf[rem_len] = '\0';
                        val = result_buf;
                    }
                } else if (has_m) {
                    val = "";
                } else if (has_b || has_e) {
                    snprintf(result_buf, sizeof(result_buf), "%zu", vlen + 1);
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
                    int target_occ = 1;
                    const char *iflag = strstr(zsh_flags, "I:");
                    if (iflag) target_occ = atoi(iflag + 2);
                    if (target_occ < 1) target_occ = 1;
                    int occ = 0;

                    while (*vp && out_p < out_end) {
                        if (strncmp(vp, find_str, flen) == 0) {
                            occ++;
                            if (replace_all || occ == target_occ) {
                                for (size_t k = 0; k < rlen && out_p < out_end; k++) *out_p++ = replace_str[k];
                                vp += flen;
                                if (!replace_all) {
                                    while (*vp && out_p < out_end) *out_p++ = *vp++;
                                    break;
                                }
                            } else {
                                *out_p++ = *vp++;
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
                    } else if (zsh_flags[fi] == 'F') {
                        for (char *q = result_buf; *q; q++) {
                            if (*q == ' ') *q = '\n';
                        }
                    } else if (zsh_flags[fi] == 'z') {
                        char zbuf[NTZSH_MAX_INPUT] = {0};
                        size_t zi = 0;
                        bool in_sq = false, in_dq = false, in_sp = true;
                        for (char *q = result_buf; *q && zi + 2 < sizeof(zbuf); q++) {
                            if (*q == '\'' && !in_dq) { in_sq = !in_sq; continue; }
                            if (*q == '"' && !in_sq) { in_dq = !in_dq; continue; }
                            if (!in_sq && !in_dq && isspace((unsigned char)*q)) {
                                if (!in_sp) { zbuf[zi++] = ' '; in_sp = true; }
                            } else {
                                zbuf[zi++] = *q;
                                in_sp = false;
                            }
                        }
                        if (zi > 0 && zbuf[zi - 1] == ' ') zi--;
                        zbuf[zi] = '\0';
                        strncpy(result_buf, zbuf, sizeof(result_buf) - 1);
                        result_buf[sizeof(result_buf) - 1] = '\0';
                    } else if (zsh_flags[fi] == 'u') {
                        char *uwords[256];
                        int ucnt = 0;
                        char ucopy[NTZSH_MAX_INPUT];
                        strncpy(ucopy, result_buf, sizeof(ucopy) - 1);
                        ucopy[sizeof(ucopy) - 1] = '\0';
                        char *usp = NULL;
                        char *tok = strtok_s(ucopy, " \t", &usp);
                        while (tok && ucnt < 256) {
                            bool dup = false;
                            for (int ui = 0; ui < ucnt; ui++) {
                                if (strcmp(uwords[ui], tok) == 0) { dup = true; break; }
                            }
                            if (!dup) uwords[ucnt++] = tok;
                            tok = strtok_s(NULL, " \t", &usp);
                        }
                        result_buf[0] = '\0';
                        for (int ui = 0; ui < ucnt; ui++) {
                            if (ui > 0) strncat(result_buf, " ", sizeof(result_buf) - strlen(result_buf) - 1);
                            strncat(result_buf, uwords[ui], sizeof(result_buf) - strlen(result_buf) - 1);
                        }
                    } else if (zsh_flags[fi] == 'o' || zsh_flags[fi] == 'O') {
                        bool desc = (zsh_flags[fi] == 'O');
                        bool icase = (strchr(zsh_flags, 'i') != NULL);
                        bool num = (strchr(zsh_flags, 'n') != NULL);
                        char *swords[256];
                        int scnt = 0;
                        char scopy[NTZSH_MAX_INPUT];
                        strncpy(scopy, result_buf, sizeof(scopy) - 1);
                        scopy[sizeof(scopy) - 1] = '\0';
                        char *ssp = NULL;
                        char *tok = strtok_s(scopy, " \t", &ssp);
                        while (tok && scnt < 256) { swords[scnt++] = tok; tok = strtok_s(NULL, " \t", &ssp); }
                        for (int a = 0; a < scnt; a++) {
                            for (int b = a + 1; b < scnt; b++) {
                                int cmp = 0;
                                if (num) {
                                    long long va = _strtoi64(swords[a], NULL, 10);
                                    long long vb = _strtoi64(swords[b], NULL, 10);
                                    cmp = (va > vb) ? 1 : (va < vb ? -1 : 0);
                                } else {
                                    cmp = icase ? _stricmp(swords[a], swords[b]) : strcmp(swords[a], swords[b]);
                                }
                                if (desc ? (cmp < 0) : (cmp > 0)) {
                                    char *tmp = swords[a]; swords[a] = swords[b]; swords[b] = tmp;
                                }
                            }
                        }
                        result_buf[0] = '\0';
                        for (int a = 0; a < scnt; a++) {
                            if (a > 0) strncat(result_buf, " ", sizeof(result_buf) - strlen(result_buf) - 1);
                            strncat(result_buf, swords[a], sizeof(result_buf) - strlen(result_buf) - 1);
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
                    } else if (zsh_flags[fi] == 'p') {
                        /* Modifier prefix for (ps:sep:) / (pj:sep:) */
                    } else if (zsh_flags[fi] == 's' && zsh_flags[fi + 1] != '\0') {
                        bool interp_p = (fi > 0 && zsh_flags[fi - 1] == 'p');
                        char delim = zsh_flags[fi + 1];
                        const char *sep_end = strchr(zsh_flags + fi + 2, delim);
                        if (sep_end) {
                            size_t raw_slen = (size_t)(sep_end - (zsh_flags + fi + 2));
                            if (raw_slen > 0 && raw_slen < 32) {
                                char sep[32];
                                size_t slen = 0;
                                const char *sp_src = zsh_flags + fi + 2;
                                for (size_t si2 = 0; si2 < raw_slen && slen < sizeof(sep) - 1; si2++) {
                                    if (interp_p && sp_src[si2] == '\\' && si2 + 1 < raw_slen) {
                                        si2++;
                                        if (sp_src[si2] == 'n') sep[slen++] = '\n';
                                        else if (sp_src[si2] == 't') sep[slen++] = '\t';
                                        else if (sp_src[si2] == 'r') sep[slen++] = '\r';
                                        else sep[slen++] = sp_src[si2];
                                    } else {
                                        sep[slen++] = sp_src[si2];
                                    }
                                }
                                sep[slen] = '\0';
                                char sbuf[NTZSH_MAX_INPUT] = {0};
                                size_t si = 0;
                                const char *p = result_buf;
                                while (*p && si + 1 < sizeof(sbuf)) {
                                    if (slen > 0 && strncmp(p, sep, slen) == 0) {
                                        sbuf[si++] = ' ';
                                        p += slen;
                                    } else {
                                        sbuf[si++] = *p++;
                                    }
                                }
                                sbuf[si] = '\0';
                                strncpy(result_buf, sbuf, sizeof(result_buf) - 1);
                                result_buf[sizeof(result_buf) - 1] = '\0';
                            }
                            fi = (size_t)(sep_end - zsh_flags);
                        }
                    } else if (zsh_flags[fi] == 'j' && zsh_flags[fi + 1] != '\0') {
                        bool interp_p = (fi > 0 && zsh_flags[fi - 1] == 'p');
                        char delim = zsh_flags[fi + 1];
                        const char *sep_end = strchr(zsh_flags + fi + 2, delim);
                        if (sep_end) {
                            size_t raw_slen = (size_t)(sep_end - (zsh_flags + fi + 2));
                            if (raw_slen > 0 && raw_slen < 32) {
                                char sep[32];
                                size_t slen = 0;
                                const char *sp_src = zsh_flags + fi + 2;
                                for (size_t si2 = 0; si2 < raw_slen && slen < sizeof(sep) - 1; si2++) {
                                    if (interp_p && sp_src[si2] == '\\' && si2 + 1 < raw_slen) {
                                        si2++;
                                        if (sp_src[si2] == 'n') sep[slen++] = '\n';
                                        else if (sp_src[si2] == 't') sep[slen++] = '\t';
                                        else if (sp_src[si2] == 'r') sep[slen++] = '\r';
                                        else sep[slen++] = sp_src[si2];
                                    } else {
                                        sep[slen++] = sp_src[si2];
                                    }
                                }
                                sep[slen] = '\0';
                                char jbuf[NTZSH_MAX_INPUT] = {0};
                                size_t ji = 0;
                                for (const char *p = result_buf; *p && ji + slen < sizeof(jbuf); p++) {
                                    if (*p == ' ') {
                                        memcpy(jbuf + ji, sep, slen);
                                        ji += slen;
                                    } else {
                                        jbuf[ji++] = *p;
                                    }
                                }
                                jbuf[ji] = '\0';
                                strncpy(result_buf, jbuf, sizeof(result_buf) - 1);
                                result_buf[sizeof(result_buf) - 1] = '\0';
                            }
                            fi = (size_t)(sep_end - zsh_flags);
                        }
                    } else if (zsh_flags[fi] == 'e') {
                        char exp_eval[NTZSH_MAX_INPUT] = {0};
                        shell_expand_variables_internal(self, result_buf, exp_eval, sizeof(exp_eval), depth + 1);
                        strncpy(result_buf, exp_eval, sizeof(result_buf) - 1);
                        result_buf[sizeof(result_buf) - 1] = '\0';
                    } else if (zsh_flags[fi] == 'q') {
                        if (zsh_flags[fi + 1] == '-' || zsh_flags[fi + 1] == '+' || zsh_flags[fi + 1] == 'q') {
                            fi++;
                        }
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
                    else {
                        bool chk = false;
                        shell_var_get_scalar(self, var_name, env_buf, sizeof(env_buf), &chk);
                        if (chk) var_is_set = true;
                    }
                }
                val = var_is_set ? "1" : "0";
            } else if (self && self->opt_nounset && !var_is_set && op == '\0' && !has_nest_val &&
                       var_name[0] != '\0' && (!val || *val == '\0') &&
                       _stricmp(var_name, "PWD") != 0 && _stricmp(var_name, "OLDPWD") != 0 &&
                       _stricmp(var_name, "RANDOM") != 0 && _stricmp(var_name, "SECONDS") != 0 &&
                       _stricmp(var_name, "LINENO") != 0 && _stricmp(var_name, "EPOCHSECONDS") != 0 &&
                       _stricmp(var_name, "EPOCHREALTIME") != 0) {
                fprintf(stderr, "ntzsh: %s: unbound variable\n", var_name);
                self->last_exit_code = 1;
                if (!self->is_interactive) {
                    self->exit_code = 1;
                    self->running = false;
                }
                val = "";
            }

            if (val) {
                append_ifs_split(self, val, in_double, &dst, end);
            }
        } else {
            *dst++ = *src++;
        }
    }
    *dst = '\0';
    #undef nest_val
    #undef env_buf
    #undef result_buf
    free(es);
}
