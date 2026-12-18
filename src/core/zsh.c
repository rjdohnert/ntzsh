/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "shell.h"
#include "zle.h"
#include "zsh_omz.h"
#include "shell_builtins.h"
#include "shell_help.h"
#include "self_test.h"
#include "shell_utils.h"
#include "zmodload.h"
#include "managers.h"
#include "prompt.h"
#include "azure.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <ctype.h>
#include <conio.h>
#include <io.h>
#include <fcntl.h>
#include <stdint.h>
#include <time.h>
#include <locale.h>

/* ========================================================================= */
/*                          1. UTILITY FUNCTIONS                             */
/* ========================================================================= */

#define trim_whitespace shell_trim_whitespace
#define strip_surrounding_quotes shell_strip_surrounding_quotes
#define levenshtein_distance shell_levenshtein_distance
#define option_matches shell_option_matches

static void suggest_correction(const char *cmd) {
    static const char *known_commands[] = {
        "cd", "pwd", "echo", "export", "unset", "alias", "unalias",
        "which", "history", "source", "setopt", "unsetopt", "emulate", "psox", "registry",
        "clear", "help", "exit", "dir", "cls", "type", "copy", "move",
        "del", "mkdir", "rmdir", "git", "python", "cmd", "powershell",
        "notepad", "curl", "where", "tasklist", NULL
    };

    const char *best_match = NULL;
    int best_dist = 999;

    for (int i = 0; known_commands[i]; i++) {
        int dist = levenshtein_distance(cmd, known_commands[i]);
        if (dist < best_dist) {
            best_dist = dist;
            best_match = known_commands[i];
        }
    }

    if (best_match && best_dist <= 2 && strlen(cmd) >= 2) {
        printf("\x1b[33mzsh: command not found: %s. Did you mean: '%s'?\x1b[0m\n", cmd, best_match);
    } else {
        printf("\x1b[31mzsh: command not found: %s\x1b[0m\n", cmd);
    }
}

static bool is_cmd_internal(const char *cmd) {
    static const char *cmd_internals[] = {
        "dir", "copy", "del", "erase", "cls", "type", "move", "ren", "rename",
        "md", "mkdir", "rd", "rmdir", "ver", "vol", "assoc", "ftype", "tree",
        "attrib", "pause", "start", "tasklist", "taskkill", NULL
    };
    for (int i = 0; cmd_internals[i]; i++) {
        if (_stricmp(cmd, cmd_internals[i]) == 0) return true;
    }
    return false;
}

bool is_builtin(const char *name) {
    if (!name) return false;
    if (is_cmd_builtin_name(name)) return true;
    if (is_bsd_builtin_name(name)) return true;
    if (_stricmp(name, "set") == 0 || _stricmp(name, "call") == 0) return true;
    static const char *builtins[] = {
        "cd", "pwd", "echo", "print", "cat", "export", "unset",
        "alias", "unalias", "which", "whence", "history",
        "source", ".", "setopt", "unsetopt", "emulate", "psox", "wt", "terminal",
        "compdef", "compctl", "autoload", "zstyle",
        "zle", "compadd", "compinit", "_describe", "_arguments",
        "_files", "_values", "_wanted", "_alternative", "_message", "_call_program",
        "compset", "compquote", "_tags", "_requested",
        "zstat", "compaudit", "zpty", "coproc", "ssh-agent", "eval",
        "zparseopts", "strftime",
        "azsub", "azimds", "azrest",
        "add-zsh-hook", "is-at-least", "colors",
        "registry", "clear", "help", "exit",
        "jobs", "fg", "bg", "stop", "wait",
        "pushd", "popd", "dirs", "bindkey",
        "local", "typeset", "declare", "shopt", "mapfile", "readarray", "return", "break", "continue", "trap", "read", "getopts",
        ":", "shift", "readonly", "exec", "umask", "times", "hash", "type", "fc", "newgrp",
        "fork", "self-test", "selftest", NULL
    };
    for (int i = 0; builtins[i]; i++) {
        if (_stricmp(name, builtins[i]) == 0) return true;
    }
    return false;
}

static bool has_batch_ext(const char *path) {
    size_t len = strlen(path);
    if (len >= 4 && (_stricmp(path + len - 4, ".bat") == 0 || _stricmp(path + len - 4, ".cmd") == 0)) {
        return true;
    }
    return false;
}

/* ========================================================================= */
/*                          5. MATH ENGINE HOOKS                             */
/* ========================================================================= */

static volatile LONG g_pending_sigint = 0;
static volatile LONG g_pending_sighup = 0;

static BOOL WINAPI ntzsh_console_ctrl_handler(DWORD ctrl_type) {
    if (ctrl_type == CTRL_C_EVENT || ctrl_type == CTRL_BREAK_EVENT) {
        InterlockedExchange(&g_pending_sigint, 1);
        return TRUE;
    }
    if (ctrl_type == CTRL_CLOSE_EVENT || ctrl_type == CTRL_LOGOFF_EVENT || ctrl_type == CTRL_SHUTDOWN_EVENT) {
        InterlockedExchange(&g_pending_sighup, 1);
        return FALSE;
    }
    return FALSE;
}

void shell_check_pending_traps(Shell *self) {
    if (!self || self->in_trap) return;
    if (InterlockedExchange(&g_pending_sigint, 0) != 0) {
        if (self->trap_int && self->trap_int[0] != '\0') {
            char *t = _strdup(self->trap_int);
            if (t) {
                self->in_trap = true;
                self->vptr->execute_line(self, t);
                self->in_trap = false;
                free(t);
            }
        } else if (!self->trap_int) {
            self->last_exit_code = 130;
        }
    }
    if (InterlockedExchange(&g_pending_sighup, 0) != 0) {
        if (self->trap_hup && self->trap_hup[0] != '\0') {
            char *t = _strdup(self->trap_hup);
            if (t) {
                self->in_trap = true;
                self->vptr->execute_line(self, t);
                self->in_trap = false;
                free(t);
            }
        }
    }
    if (self->job_mgr) {
        int done = job_mgr_notify(self->job_mgr);
        if (done > 0 && self->trap_chld && self->trap_chld[0] != '\0') {
            char *t = _strdup(self->trap_chld);
            if (t) {
                self->in_trap = true;
                self->vptr->execute_line(self, t);
                self->in_trap = false;
                free(t);
            }
        }
    }
}

void shell_fire_err_trap(Shell *self, int rc) {
    if (!self || rc == 0 || self->suppress_errexit || self->in_trap) return;
    if (self->trap_err && self->trap_err[0] != '\0') {
        char *t = _strdup(self->trap_err);
        if (t) {
            self->in_trap = true;
            self->vptr->execute_line(self, t);
            self->in_trap = false;
            free(t);
        }
    }
}

void shell_traps_enter_subshell(Shell *self, char *saved[10]) {
    if (!self) return;
    char **ptrs[10] = {
        &self->trap_exit, &self->trap_int, &self->trap_term, &self->trap_hup, &self->trap_quit,
        &self->trap_err, &self->trap_usr1, &self->trap_usr2, &self->trap_alrm, &self->trap_chld
    };
    for (int i = 0; i < 10; i++) {
        saved[i] = *ptrs[i];
        /* POSIX: subshells reset non-ignored traps, preserve ignored ('') traps */
        if (*ptrs[i] && (*ptrs[i])[0] == '\0') {
            *ptrs[i] = _strdup("");
        } else {
            *ptrs[i] = NULL;
        }
    }
}

void shell_traps_leave_subshell(Shell *self, char *saved[10]) {
    if (!self) return;
    if (self->trap_exit && self->trap_exit[0] != '\0') {
        char *texit = self->trap_exit;
        self->trap_exit = NULL;
        self->vptr->execute_line(self, texit);
        free(texit);
    }
    char **ptrs[10] = {
        &self->trap_exit, &self->trap_int, &self->trap_term, &self->trap_hup, &self->trap_quit,
        &self->trap_err, &self->trap_usr1, &self->trap_usr2, &self->trap_alrm, &self->trap_chld
    };
    for (int i = 0; i < 10; i++) {
        free(*ptrs[i]);
        *ptrs[i] = saved[i];
        saved[i] = NULL;
    }
}

int shell_get_float_precision(Shell *self) {
    (void)self;
    char buf[16] = {0};
    DWORD len = GetEnvironmentVariableA("FLOAT_PRECISION", buf, sizeof(buf));
    if (len > 0 && len < sizeof(buf)) {
        return atoi(buf);
    }
    return -1; /* Auto compact %.10g */
}

const char *shell_var_lookup(void *ctx, const char *name) {
    Shell *self = (Shell *)ctx;
    if (!name) return "0";
    const char *lval = self ? local_var_get(self, name) : NULL;
    if (lval) return lval;

    static char env_buf[NTZSH_MAX_INPUT];
    if (_stricmp(name, "RANDOM") == 0) {
        snprintf(env_buf, sizeof(env_buf), "%d", rand() % 32768);
        return env_buf;
    } else if (_stricmp(name, "SECONDS") == 0) {
        DWORD now = GetTickCount();
        DWORD el = self ? (now - self->start_tick) / 1000 : 0;
        snprintf(env_buf, sizeof(env_buf), "%lu", el);
        return env_buf;
    } else if (_stricmp(name, "LINENO") == 0) {
        snprintf(env_buf, sizeof(env_buf), "%d", (self && self->current_lineno > 0) ? self->current_lineno : 1);
        return env_buf;
    } else if (_stricmp(name, "EPOCHSECONDS") == 0) {
        time_t t = time(NULL);
        snprintf(env_buf, sizeof(env_buf), "%lld", (long long)t);
        return env_buf;
    } else if (_stricmp(name, "EPOCHREALTIME") == 0) {
        FILETIME ft;
        GetSystemTimeAsFileTime(&ft);
        unsigned long long t100ns = (((unsigned long long)ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
        unsigned long long unix_us = (t100ns - 116444736000000000ULL) / 10;
        time_t secs = unix_us / 1000000;
        unsigned int us = (unsigned int)(unix_us % 1000000);
        snprintf(env_buf, sizeof(env_buf), "%lld.%06u", (long long)secs, us);
        return env_buf;
    }

    bool is_set = false;
    const char *sval = shell_var_get_scalar(self, name, env_buf, sizeof(env_buf), &is_set);
    if (is_set && sval) return sval;
    return "0";
}

void shell_var_set(void *ctx, const char *name, NumberValue val) {
    Shell *self = (Shell *)ctx;
    if (!name) return;
    char num_str[64];
    math_format_number(val, shell_get_float_precision(self), num_str, sizeof(num_str));
    if (self && self->call_stack) local_var_set(self, name, num_str);
    else shell_var_set_scalar(self, name, num_str, false);
}

/* ========================================================================= */

static int parse_arguments(char *line, char **argv) {
    int argc = 0;
    char *src = line;
    char *dst = line;

    while (*src) {
        while (*src == ' ' || *src == '\t') src++;
        if (!*src) break;

        char *arg_start = dst;
        bool in_single = false;
        bool in_double = false;
        bool had_char = false;

        while (*src) {
            if (in_single) {
                if (*src == '\'') { in_single = false; had_char = true; src++; }
                else { *dst++ = *src++; had_char = true; }
            } else if (in_double) {
                if (*src == '"') { in_double = false; had_char = true; src++; }
                else if (*src == '\\' && *(src + 1) == '"') {
                    bool windows_path = (dst - arg_start >= 2 &&
                                         isalpha((unsigned char)arg_start[0]) &&
                                         arg_start[1] == ':') ||
                                        (dst - arg_start >= 2 &&
                                         arg_start[0] == '\\' &&
                                         arg_start[1] == '\\');
                    bool closing_quote = *(src + 2) == '\0' ||
                                         *(src + 2) == ' ' || *(src + 2) == '\t';
                    if (windows_path && closing_quote) {
                        *dst++ = *src++;
                        in_double = false;
                        src++;
                    } else {
                        src++;
                        *dst++ = *src++;
                    }
                    had_char = true;
                } else { *dst++ = *src++; had_char = true; }
            } else {
                if (*src == ' ' || *src == '\t') break;
                if (*src == '\'') { in_single = true; had_char = true; src++; }
                else if (*src == '"') { in_double = true; had_char = true; src++; }
                else if (*src == '\\') {
                    if (*(src + 1) == ' ' || *(src + 1) == '\t' ||
                        *(src + 1) == '"' || *(src + 1) == '\'') {
                        src++; *dst++ = *src++;
                    } else {
                        *dst++ = *src++;
                    }
                    had_char = true;
                } else { *dst++ = *src++; had_char = true; }
            }
        }

        if (had_char || arg_start != dst) {
            while (*src == ' ' || *src == '\t') src++;
            *dst++ = '\0';
            argv[argc++] = arg_start;
            if (argc >= NTZSH_MAX_ARGS - 1) break;
        }
    }

    argv[argc] = NULL;
    return argc;
}

/* ZLE and Tab Completion implemented in src/core/zle.c */

/* ========================================================================= */
/*                          8. EXTERNAL DISPATCH                             */
/* ========================================================================= */

static void append_win32_arg(char *dest, size_t dest_size, const char *arg) {
    size_t cur_len = strlen(dest);
    if (cur_len >= dest_size - 1) return;

    bool needs_quotes = (*arg == '\0') || strpbrk(arg, " \t\"&|<>()^%") != NULL;
    char *d = dest + cur_len;
    char *d_end = dest + dest_size - 1;

    if (needs_quotes && d < d_end) *d++ = '"';

    for (const char *p = arg; *p && d < d_end; p++) {
        if (*p == '"') {
            if (d < d_end - 1) {
                *d++ = '\\';
                *d++ = '"';
            }
        } else if (*p == '\\') {
            const char *b = p;
            while (*b == '\\') b++;
            if (*b == '"' || (*b == '\0' && needs_quotes)) {
                while (p < b && d < d_end) {
                    if (d < d_end - 1) *d++ = '\\';
                    *d++ = *p++;
                }
                p--;
            } else {
                *d++ = *p;
            }
        } else {
            *d++ = *p;
        }
    }

    if (needs_quotes && d < d_end) *d++ = '"';
    *d = '\0';
}

#define MAX_SHEBANG_ARGS 16

static bool search_shebang_interp_in_path(const char *name, char *out, size_t out_sz) {
    if (!name || !*name || !out || out_sz == 0) return false;
    static const char *exts[] = { ".exe", ".cmd", ".bat", "" };
    for (int e = 0; e < 4; e++) {
        if (SearchPathA(NULL, name, exts[e][0] ? exts[e] : NULL, (DWORD)out_sz, out, NULL)) {
            return true;
        }
    }
    return false;
}

static int split_shebang_args(const char *str, char args[][256], int max_args) {
    int count = 0;
    const char *p = str;
    while (*p && count < max_args) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;

        size_t len = 0;
        char quote = '\0';
        while (*p && (quote || (*p != ' ' && *p != '\t'))) {
            if (!quote && (*p == '"' || *p == '\'')) {
                quote = *p++;
                continue;
            }
            if (quote && *p == quote) {
                quote = '\0';
                p++;
                continue;
            }
            if (len < 255) {
                args[count][len++] = *p;
            }
            p++;
        }
        args[count][len] = '\0';
        if (len > 0) count++;
    }
    return count;
}

static bool resolve_shebang(const char *script_path, char *interp_out, size_t interp_sz,
                            char args_out[][256], int *argc_out, int max_args) {
    if (!script_path || !interp_out || interp_sz == 0) return false;
    interp_out[0] = '\0';
    if (argc_out) *argc_out = 0;

    size_t slen = strlen(script_path);
    if (slen >= 4) {
        const char *ext = script_path + slen - 4;
        if (_stricmp(ext, ".exe") == 0 || _stricmp(ext, ".com") == 0 ||
            _stricmp(ext, ".bat") == 0 || _stricmp(ext, ".cmd") == 0) {
            return false;
        }
    }

    wchar_t wpath[MAX_PATH];
    if (!path_utf8_to_wide(script_path, wpath, MAX_PATH)) return false;
    FILE *fp = _wfopen(wpath, L"rb");
    if (!fp) return false;
    char line[2048] = {0};
    if (!fgets(line, sizeof(line), fp)) {
        fclose(fp);
        return false;
    }
    fclose(fp);

    const unsigned char *u = (const unsigned char *)line;
    char *p = line;
    if (u[0] == 0xEF && u[1] == 0xBB && u[2] == 0xBF) {
        p += 3;
    }
    if (p[0] != '#' || p[1] != '!') return false;
    p += 2;
    while (*p == ' ' || *p == '\t') p++;
    char *nl = strpbrk(p, "\r\n");
    if (nl) *nl = '\0';
    if (*p == '\0') return false;

    char *tok1 = p;
    while (*p && *p != ' ' && *p != '\t') p++;
    if (*p) {
        *p++ = '\0';
        while (*p == ' ' || *p == '\t') p++;
    }
    char *rest = (*p) ? p : NULL;

    const char *base1 = strrchr(tok1, '/');
    const char *bslash1 = strrchr(tok1, '\\');
    if (bslash1 && (!base1 || bslash1 > base1)) base1 = bslash1;
    base1 = base1 ? base1 + 1 : tok1;

    if (_stricmp(base1, "env") == 0) {
        if (!rest || !*rest) return false;
        char tokens[MAX_SHEBANG_ARGS + 2][256];
        int ntok = split_shebang_args(rest, tokens, MAX_SHEBANG_ARGS + 2);
        if (ntok == 0) return false;

        int idx = 0;
        if (strcmp(tokens[0], "-S") == 0 || strcmp(tokens[0], "--split-string") == 0) {
            idx = 1;
            if (idx >= ntok) return false;
        }

        const char *target = tokens[idx++];
        if (_stricmp(target, "sh") == 0 || _stricmp(target, "zsh") == 0 || _stricmp(target, "ntzsh") == 0) {
            GetModuleFileNameA(NULL, interp_out, (DWORD)interp_sz);
        } else if (!search_shebang_interp_in_path(target, interp_out, interp_sz)) {
            return false;
        }

        if (args_out && argc_out) {
            int out_i = 0;
            while (idx < ntok && out_i < max_args) {
                strncpy(args_out[out_i], tokens[idx], 255);
                args_out[out_i][255] = '\0';
                out_i++;
                idx++;
            }
            *argc_out = out_i;
        }
        return true;
    }

    if (_stricmp(base1, "sh") == 0 || _stricmp(base1, "zsh") == 0 || _stricmp(base1, "ntzsh") == 0) {
        GetModuleFileNameA(NULL, interp_out, (DWORD)interp_sz);
        if (rest && args_out && argc_out) {
            *argc_out = split_shebang_args(rest, args_out, max_args);
        }
        return true;
    }

    char win_interp[MAX_PATH];
    path_to_win32(tok1, win_interp, sizeof(win_interp));
    wchar_t w_interp[MAX_PATH];
    DWORD iattr = path_utf8_to_wide(win_interp, w_interp, MAX_PATH)
        ? GetFileAttributesW(w_interp)
        : INVALID_FILE_ATTRIBUTES;
    if (iattr != INVALID_FILE_ATTRIBUTES && !(iattr & FILE_ATTRIBUTE_DIRECTORY)) {
        strncpy(interp_out, win_interp, interp_sz - 1);
        interp_out[interp_sz - 1] = '\0';
    } else if (!search_shebang_interp_in_path(base1, interp_out, interp_sz)) {
        return false;
    }
    if (rest && args_out && argc_out) {
        *argc_out = split_shebang_args(rest, args_out, max_args);
    }
    return true;
}

static int execute_external(Shell *self, int argc, char **argv, const RedirInfo *redir, HANDLE pipe_in, HANDLE pipe_out, PROCESS_INFORMATION *out_pi) {
    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof(pi));

    char resolved_target[MAX_PATH] = {0};
    bool is_batch = false;
    bool is_internal = is_cmd_internal(argv[0]);

    if (!is_internal) {
        char win32_cmd[MAX_PATH];
        path_to_win32(argv[0], win32_cmd, sizeof(win32_cmd));

        if (strchr(win32_cmd, '\\') != NULL || strchr(argv[0], '/') != NULL) {
            DWORD attr = GetFileAttributesA(win32_cmd);
            if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
                fprintf(stderr, "ntzsh: %s: is a directory\n", argv[0]);
                return 126;
            }
            if (attr != INVALID_FILE_ATTRIBUTES) {
                strncpy(resolved_target, win32_cmd, sizeof(resolved_target) - 1);
                is_batch = has_batch_ext(resolved_target);
            }
        } else {
            static const char *exts[] = { "", ".exe", ".cmd", ".bat", ".com" };
            for (int e = 0; e < 5; e++) {
                if (SearchPathA(NULL, argv[0], exts[e][0] ? exts[e] : NULL, MAX_PATH, resolved_target, NULL)) {
                    is_batch = has_batch_ext(resolved_target);
                    break;
                }
            }
        }

        if (resolved_target[0] == '\0') {
            if (self->opt_correct) suggest_correction(argv[0]);
            else printf("\x1b[31mzsh: command not found: %s\x1b[0m\n", argv[0]);
            return 127;
        }
    }

    if (is_batch) {
        return batch_engine_execute_file(self, resolved_target, argc, argv);
    }

    char shebang_interp[MAX_PATH] = {0};
    char shebang_args[MAX_SHEBANG_ARGS][256];
    int shebang_argc = 0;
    bool has_shebang = (!is_internal && resolved_target[0] != '\0')
        ? resolve_shebang(resolved_target, shebang_interp, sizeof(shebang_interp),
                          shebang_args, &shebang_argc, MAX_SHEBANG_ARGS)
        : false;

    char cmdline[NTZSH_MAX_INPUT * 2] = {0};
    if (has_shebang) {
        if (has_batch_ext(shebang_interp)) {
            char *sh_argv[NTZSH_MAX_ARGS];
            int sh_argc = 0;
            sh_argv[sh_argc++] = shebang_interp;
            for (int s = 0; s < shebang_argc && sh_argc < NTZSH_MAX_ARGS - 1; s++) {
                sh_argv[sh_argc++] = shebang_args[s];
            }
            for (int i = 0; i < argc && sh_argc < NTZSH_MAX_ARGS - 1; i++) {
                sh_argv[sh_argc++] = (i == 0 && resolved_target[0] != '\0') ? resolved_target : argv[i];
            }
            return batch_engine_execute_file(self, shebang_interp, sh_argc, sh_argv);
        }
        append_win32_arg(cmdline, sizeof(cmdline), shebang_interp);
        for (int s = 0; s < shebang_argc; s++) {
            strncat(cmdline, " ", sizeof(cmdline) - strlen(cmdline) - 1);
            append_win32_arg(cmdline, sizeof(cmdline), shebang_args[s]);
        }
        strncat(cmdline, " ", sizeof(cmdline) - strlen(cmdline) - 1);
    }

    for (int i = 0; i < argc; i++) {
        char arg_win32[MAX_PATH];
        const char *arg = argv[i];
        if (i == 0 && resolved_target[0] != '\0' && !is_batch) {
            arg = resolved_target;
        } else if (path_has_unix_slash(arg) && (arg[0] == '/' || arg[0] == '~' || arg[1] == ':')) {
            if (arg[0] == '/' && isalpha((unsigned char)arg[1]) && arg[2] == '\0') {
                /* Command switch like /b, /w, /s, /i - leave as is */
            } else {
                path_to_win32(arg, arg_win32, sizeof(arg_win32));
                arg = arg_win32;
            }
        }

        if (i > 0) {
            strncat(cmdline, " ", sizeof(cmdline) - strlen(cmdline) - 1);
        }
        append_win32_arg(cmdline, sizeof(cmdline), arg);
    }

    RedirHandles hdls;
    RedirContext ext_rctx;
    bool use_crt_redir = (redir && redir->has_ordered_fds);
    bool has_redir = (redir && !use_crt_redir && (redir->has_stdin || redir->has_stdout || redir->has_stderr || redir->stderr_to_stdout || redir->stdout_to_stderr || redir->has_heredoc));
    if (use_crt_redir) {
        memset(&hdls, 0, sizeof(hdls));
        if (!redir_apply_crt(redir, &ext_rctx)) {
            return 1;
        }
    } else if (has_redir) {
        if (!redir_setup_handles(redir, &hdls)) {
            return 1;
        }
    } else {
        memset(&hdls, 0, sizeof(hdls));
    }

    STARTUPINFOW siW;
    memset(&siW, 0, sizeof(siW));
    siW.cb = sizeof(siW);
    if (use_crt_redir || has_redir || pipe_in || pipe_out) {
        siW.dwFlags |= STARTF_USESTDHANDLES;
        siW.hStdInput  = pipe_in ? pipe_in : (use_crt_redir ? (HANDLE)_get_osfhandle(_fileno(stdin)) : (hdls.h_in ? hdls.h_in : GetStdHandle(STD_INPUT_HANDLE)));
        siW.hStdOutput = pipe_out ? pipe_out : (use_crt_redir ? (HANDLE)_get_osfhandle(_fileno(stdout)) : (hdls.h_out ? hdls.h_out : GetStdHandle(STD_OUTPUT_HANDLE)));
        siW.hStdError  = use_crt_redir ? (HANDLE)_get_osfhandle(_fileno(stderr)) : (hdls.h_err ? hdls.h_err : GetStdHandle(STD_ERROR_HANDLE));
    }

    wchar_t *wcmdline = (wchar_t *)malloc((strlen(cmdline) + 1) * sizeof(wchar_t));
    BOOL created = FALSE;
    if (wcmdline && path_utf8_to_wide(cmdline, wcmdline, strlen(cmdline) + 1) > 0) {
        created = CreateProcessW(NULL, wcmdline, NULL, NULL, TRUE, 0, NULL, NULL, &siW, &pi);
    }
    free(wcmdline);

    if (created) {
        if (use_crt_redir) redir_restore_crt(&ext_rctx);
        else redir_cleanup_handles(&hdls);
        if (out_pi) {
            *out_pi = pi;
            return 0;
        }
        return job_mgr_wait_foreground(self->job_mgr, pi.hProcess, pi.hThread, pi.dwProcessId, cmdline);
    }

    DWORD create_err = GetLastError();
    if (use_crt_redir) redir_restore_crt(&ext_rctx);
    else redir_cleanup_handles(&hdls);
    fprintf(stderr, "ntzsh: execution failed: %s\n", argv[0]);
    if (create_err == ERROR_ACCESS_DENIED || create_err == ERROR_BAD_EXE_FORMAT || create_err == ERROR_ELEVATION_REQUIRED) {
        return 126;
    }
    return 127;
}

/* ========================================================================= */
/*                          9. BUILT-IN COMMANDS                             */
/* ========================================================================= */

/* Built-in Forward Declarations */
/* Core builtin declarations are in shell_builtins.h */

#define CORRECT_NONE 0
#define CORRECT_APPLIED 1
#define CORRECT_ABORT 2
#define CORRECT_EDIT 3

static bool is_valid_command_name(Shell *self, const char *name) {
    if (!name || !*name) return false;
    if (is_builtin(name) || is_cmd_internal(name)) return true;
    if (self->alias_mgr && self->alias_mgr->vptr->resolve(self->alias_mgr, name) != NULL) return true;
    if (func_table_get(self, name) != NULL) return true;
    if (is_executable_file(name)) return true;
    return false;
}

static int interactive_correct_command(Shell *self, int *argc, char **argv) {
    if (_isatty(_fileno(stdin)) == 0) return CORRECT_NONE;

    static const char *known_commands[] = {
        "cd", "pwd", "echo", "cat", "export", "unset", "alias", "unalias",
        "which", "history", "source", "setopt", "unsetopt", "emulate", "psox", "registry",
        "clear", "help", "exit", "jobs", "fg", "bg", "stop", "wait",
        "ps", "top", "kill", "mkfifo", "jot", "look", "fmt", "rev", "nl", "mktemp",
        "base64", "hexdump", "yes", "true", "false", "head", "tail", "wc", "sort", "uniq",
        "dir", "cls", "type", "copy", "move", "del", "mkdir", "rmdir",
        "git", "python", "cmd", "powershell", "notepad", "curl", "where", "tasklist", "read", "getopts", NULL
    };

    const char *cmd = argv[0];
    if (strchr(cmd, '/') != NULL || strchr(cmd, '\\') != NULL || strchr(cmd, '=') != NULL) {
        return CORRECT_NONE;
    }

    const char *best_match = NULL;
    int best_dist = 999;

    for (int i = 0; known_commands[i]; i++) {
        int dist = levenshtein_distance(cmd, known_commands[i]);
        if (dist < best_dist) {
            best_dist = dist;
            best_match = known_commands[i];
        }
    }

    if (best_match && best_dist <= 2 && strlen(cmd) >= 2) {
        printf("\x1b[33mzsh: correct '%s' to '%s' [nyae]? \x1b[0m", cmd, best_match);
        fflush(stdout);
        int ch = _getch();
        if (ch == 'y' || ch == 'Y' || ch == 13 || ch == 10) {
            printf("y\n");
            argv[0] = (char *)best_match;
            return CORRECT_APPLIED;
        } else if (ch == 'e' || ch == 'E') {
            printf("e\n");
            char full_cmd[NTZSH_MAX_INPUT] = {0};
            size_t flen = 0;
            for (int i = 0; i < *argc && flen + 1 < sizeof(full_cmd); i++) {
                if (i > 0) {
                    if (flen + 2 >= sizeof(full_cmd)) break;
                    full_cmd[flen++] = ' ';
                }
                int nw = snprintf(full_cmd + flen, sizeof(full_cmd) - flen, "%s", argv[i]);
                if (nw < 0) break;
                if ((size_t)nw >= sizeof(full_cmd) - flen) {
                    flen = sizeof(full_cmd) - 1;
                    break;
                }
                flen += (size_t)nw;
            }
            full_cmd[flen] = '\0';
            zle_push_line(full_cmd);
            return CORRECT_EDIT;
        } else if (ch == 'a' || ch == 'A' || ch == 3) {
            printf("a\n");
            return CORRECT_ABORT;
        } else {
            printf("n\n");
            return CORRECT_NONE;
        }
    }
    return CORRECT_NONE;
}

typedef struct ProcSubst {
    bool is_input; /* true = <(), false = >() */
    char temp_file[MAX_PATH];
    char subcmd[NTZSH_MAX_INPUT];
} ProcSubst;

static int handle_process_substitutions(Shell *self, char *line, ProcSubst *subs, int max_subs) {
    int count = 0;
    size_t out_cap = NTZSH_MAX_INPUT * 2;
    char *out_buf = (char *)malloc(out_cap);
    char *subcmd = (char *)malloc(NTZSH_MAX_INPUT);
    char *run_cmd = (char *)malloc(NTZSH_MAX_INPUT * 2);
    if (!out_buf || !subcmd || !run_cmd) {
        free(out_buf);
        free(subcmd);
        free(run_cmd);
        return 0;
    }
    char *dst = out_buf;
    char *end = out_buf + out_cap - 1;
    const char *src = line;
    bool in_single = false;
    bool in_double = false;

    while (*src && dst < end) {
        if (*src == '\'' && !in_double) {
            in_single = !in_single;
            *dst++ = *src++;
        } else if (*src == '"' && !in_single) {
            in_double = !in_double;
            *dst++ = *src++;
        } else if (!in_single && (*src == '<' || *src == '>') && *(src + 1) == '(' && count < max_subs) {
            bool is_in = (*src == '<');
            src += 2;
            size_t si = 0;
            int depth = 1;
            while (*src && depth > 0 && si < NTZSH_MAX_INPUT - 1) {
                if (*src == '(') depth++;
                else if (*src == ')') {
                    depth--;
                    if (depth == 0) { src++; break; }
                }
                subcmd[si++] = *src++;
            }
            subcmd[si] = '\0';

            char temp_path[MAX_PATH] = {0};
            char temp_file[MAX_PATH] = {0};
            DWORD tp_len = GetTempPathA(sizeof(temp_path), temp_path);
            if (tp_len == 0 || tp_len >= sizeof(temp_path) ||
                GetTempFileNameA(temp_path, "ntz_ps", 0, temp_file) == 0) {
                break;
            }

            subs[count].is_input = is_in;
            strncpy(subs[count].temp_file, temp_file, sizeof(subs[count].temp_file) - 1);
            subs[count].temp_file[sizeof(subs[count].temp_file) - 1] = '\0';
            strncpy(subs[count].subcmd, subcmd, sizeof(subs[count].subcmd) - 1);
            subs[count].subcmd[sizeof(subs[count].subcmd) - 1] = '\0';

            if (is_in) {
                snprintf(run_cmd, NTZSH_MAX_INPUT * 2, "%s > \"%s\"", subcmd, temp_file);
                self->vptr->execute_line(self, run_cmd);
            }

            count++;
            const char *fp = temp_file;
            while (*fp && dst < end) *dst++ = *fp++;
        } else {
            *dst++ = *src++;
        }
    }
    *dst = '\0';
    strncpy(line, out_buf, NTZSH_MAX_INPUT - 1);
    line[NTZSH_MAX_INPUT - 1] = '\0';
    free(out_buf);
    free(subcmd);
    free(run_cmd);
    return count;
}

static void cleanup_process_substitutions(Shell *self, ProcSubst *subs, int count) {
    char *run_cmd = (char *)malloc(NTZSH_MAX_INPUT * 2);
    for (int i = 0; i < count; i++) {
        if (!subs[i].is_input && run_cmd) {
            snprintf(run_cmd, NTZSH_MAX_INPUT * 2, "%s < \"%s\"", subs[i].subcmd, subs[i].temp_file);
            self->vptr->execute_line(self, run_cmd);
        }
        DeleteFileA(subs[i].temp_file);
    }
    free(run_cmd);
}

/* Extended globbing and OMZ helpers implemented in src/core/zsh_omz.c */

static int shell_execute_single_command_with_io_internal(Shell *self, char *raw_slice, HANDLE pipe_in, HANDLE pipe_out, PROCESS_INFORMATION *out_pi, char **out_glob_pool);

static int shell_execute_single_command_with_io(Shell *self, char *raw_slice, HANDLE pipe_in, HANDLE pipe_out, PROCESS_INFORMATION *out_pi) {
    if (!raw_slice) return 0;
    char *glob_pool = NULL;
    if (strstr(raw_slice, "<(") == NULL && strstr(raw_slice, ">(") == NULL) {
        int r = shell_execute_single_command_with_io_internal(self, raw_slice, pipe_in, pipe_out, out_pi, &glob_pool);
        free(glob_pool);
        return r;
    }
    char *slice_copy = (char *)malloc(NTZSH_MAX_INPUT);
    ProcSubst *proc_subs = (ProcSubst *)calloc(16, sizeof(ProcSubst));
    if (!slice_copy || !proc_subs) {
        free(slice_copy);
        free(proc_subs);
        return 1;
    }
    strncpy(slice_copy, raw_slice, NTZSH_MAX_INPUT - 1);
    slice_copy[NTZSH_MAX_INPUT - 1] = '\0';

    int count = handle_process_substitutions(self, slice_copy, proc_subs, 16);
    int ret = shell_execute_single_command_with_io_internal(self, slice_copy, pipe_in, pipe_out, out_pi, &glob_pool);
    free(glob_pool);
    if (count > 0) {
        cleanup_process_substitutions(self, proc_subs, count);
    }
    free(slice_copy);
    free(proc_subs);
    return ret;
}

static int shell_execute_single_command_with_io_internal(Shell *self, char *raw_slice, HANDLE pipe_in, HANDLE pipe_out, PROCESS_INFORMATION *out_pi, char **out_glob_pool) {
    trim_whitespace(raw_slice);
    if (*raw_slice == '\0' || *raw_slice == '#') return 0;

    /* Subshell environment isolation: ( cmd ) */
    size_t raw_len = strlen(raw_slice);
    bool is_subshell = false;
    if (raw_len >= 2 && raw_slice[0] == '(' && raw_slice[1] != '(' && raw_slice[raw_len - 1] == ')') {
        int pdepth = 0;
        bool in_sq = false, in_dq = false;
        is_subshell = true;
        for (size_t k = 0; k < raw_len; k++) {
            char ch = raw_slice[k];
            if (ch == '\\' && !in_sq && k + 1 < raw_len) { k++; continue; }
            if (ch == '\'' && !in_dq) { in_sq = !in_sq; continue; }
            if (ch == '"' && !in_sq) { in_dq = !in_dq; continue; }
            if (!in_sq && !in_dq) {
                if (ch == '(') pdepth++;
                else if (ch == ')') {
                    pdepth--;
                    if (pdepth == 0 && k < raw_len - 1) {
                        is_subshell = false;
                        break;
                    }
                }
            }
        }
        if (pdepth != 0) is_subshell = false;
    }
    if (is_subshell) {
        char inner[NTZSH_MAX_INPUT];
        size_t in_len = raw_len - 2;
        if (in_len >= sizeof(inner)) in_len = sizeof(inner) - 1;
        strncpy(inner, raw_slice + 1, in_len);
        inner[in_len] = '\0';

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

        int sub_ret = self->vptr->execute_line(self, inner);

        shell_traps_leave_subshell(self, saved_traps);
        self->running = saved_running;
        self->exit_code = saved_exit_code;
        shell_vars_restore(self, vars_snapshot);

        SetCurrentDirectoryA(saved_cwd);
        strncpy(self->cwd, saved_cwd, sizeof(self->cwd) - 1);
        self->cwd[sizeof(self->cwd) - 1] = '\0';
        SetEnvironmentVariableA("PWD", saved_cwd);

        if (env_snapshot) {
            char *cur_env = GetEnvironmentStringsA();
            if (cur_env) {
                char *cp = cur_env;
                while (*cp) {
                    if (*cp != '=') {
                        char *eq = strchr(cp, '=');
                        if (eq) {
                            *eq = '\0';
                            char *sp = env_snapshot;
                            bool found = false;
                            while (*sp) {
                                if (*sp != '=') {
                                    char *seq = strchr(sp, '=');
                                    if (seq) {
                                        *seq = '\0';
                                        if (_stricmp(cp, sp) == 0) found = true;
                                        *seq = '=';
                                    }
                                }
                                if (found) break;
                                sp += strlen(sp) + 1;
                            }
                            if (!found) {
                                SetEnvironmentVariableA(cp, NULL);
                            }
                            *eq = '=';
                        }
                    }
                    cp += strlen(cp) + 1;
                }
                FreeEnvironmentStringsA(cur_env);
            }
            char *sp = env_snapshot;
            while (*sp) {
                if (*sp != '=') {
                    char *eq = strchr(sp, '=');
                    if (eq) {
                        *eq = '\0';
                        SetEnvironmentVariableA(sp, eq + 1);
                        *eq = '=';
                    }
                }
                sp += strlen(sp) + 1;
            }
            FreeEnvironmentStringsA(env_snapshot);
        }

        if (out_pi) { out_pi->hProcess = NULL; out_pi->hThread = NULL; }
        self->last_exit_code = sub_ret;
        return sub_ret;
    }

    char preprocessed[NTZSH_MAX_INPUT];
    redir_preprocess(raw_slice, preprocessed, sizeof(preprocessed));

    char line_buf[NTZSH_MAX_INPUT];
    shell_expand_variables(self, preprocessed, line_buf, sizeof(line_buf));
    trim_whitespace(line_buf);
    if (*line_buf == '\0' || *line_buf == '#') return 0;

    char *argv[NTZSH_MAX_ARGS];
    int argc = parse_arguments(line_buf, argv);
    if (argc == 0) return 0;

    bool is_standalone_assign = (strchr(argv[0], '=') != NULL && !is_builtin(argv[0]) &&
                                 !is_cmd_builtin_name(argv[0]) && !is_bsd_builtin_name(argv[0]));
    if (!self->opt_noglob && !is_standalone_assign) {
        zsh_expand_globs_argv(self, &argc, argv, out_glob_pool);
        if (argc == 0) return 0;
    }

    if (self->opt_xtrace) {
        fprintf(stderr, "+");
        for (int xi = 0; xi < argc; xi++) fprintf(stderr, " %s", argv[xi]);
        fprintf(stderr, "\n");
    }

    /* Check Standalone Array Assignment VAR=(val1 val2 ...) or VAR+=(val1 ...) */
    if (strchr(argv[0], '=') != NULL && !is_builtin(argv[0]) && !is_cmd_builtin_name(argv[0]) && !is_bsd_builtin_name(argv[0])) {
        char *eq = strchr(argv[0], '=');
        if (eq && (eq[1] == '(' || (eq[1] == '\0' && argc > 1 && argv[1][0] == '('))) {
            bool is_append = (eq > argv[0] && *(eq - 1) == '+');
            if (is_append) *(eq - 1) = '\0';
            *eq = '\0';
            char *items[NTZSH_MAX_ARGS];
            char *owned[NTZSH_MAX_ARGS];
            int icnt = 0;
            int ocnt = 0;
            if (eq[1] == '(') {
                const char *first = eq + 2;
                char *copy0 = _strdup(first);
                if (copy0) {
                    owned[ocnt++] = copy0;
                    if (argc == 1) {
                        char *cp = strrchr(copy0, ')');
                        if (cp) *cp = '\0';
                    }
                    if (copy0[0] != '\0') items[icnt++] = copy0;
                }
            }
            int start_idx = (eq[1] == '(') ? 1 : 2;
            if (eq[1] == '\0' && argc > 1 && argv[1][0] == '(') {
                char *copy1 = _strdup(argv[1] + 1);
                if (copy1) {
                    owned[ocnt++] = copy1;
                    if (argc == 2) {
                        char *cp = strrchr(copy1, ')');
                        if (cp) *cp = '\0';
                    }
                    if (copy1[0] != '\0') items[icnt++] = copy1;
                }
            }
            for (int i = start_idx; i < argc && icnt < NTZSH_MAX_ARGS; i++) {
                char *c = _strdup(argv[i]);
                if (!c) break;
                owned[ocnt++] = c;
                if (i == argc - 1) {
                    char *cp = strrchr(c, ')');
                    if (cp) *cp = '\0';
                }
                if (c[0] != '\0') items[icnt++] = c;
            }
            if (is_append) zsh_array_append(self, argv[0], icnt, items);
            else zsh_array_set(self, argv[0], icnt, items, false);
            for (int i = 0; i < ocnt; i++) free(owned[i]);
            if (out_pi) { out_pi->hProcess = NULL; out_pi->hThread = NULL; }
            self->last_exit_code = 0;
            return 0;
        }
    }

    /* Check Standalone Variable Assignment VAR=val or assoc map[key]=val */
    if (strchr(argv[0], '=') != NULL && !is_builtin(argv[0]) && !is_cmd_builtin_name(argv[0]) && !is_bsd_builtin_name(argv[0])) {
        bool all_assign = true;
        for (int i = 0; i < argc; i++) {
            char *eq = strchr(argv[i], '=');
            if (!eq || eq == argv[i]) { all_assign = false; break; }
            char *lb = (char *)memchr(argv[i], '[', (size_t)(eq - argv[i]));
            if (lb) {
                char *rb = (char *)memchr(lb + 1, ']', (size_t)(eq - (lb + 1)));
                if (!rb || rb + 1 != eq) { all_assign = false; break; }
            } else {
                for (char *c = argv[i]; c < eq; c++) {
                    if (!isalnum((unsigned char)*c) && *c != '_') { all_assign = false; break; }
                }
            }
        }
        if (all_assign) {
            for (int i = 0; i < argc; i++) {
                char *eq = strchr(argv[i], '=');
                *eq = '\0';
                char *lb = strchr(argv[i], '[');
                if (lb) {
                    *lb = '\0';
                    char *rb = strchr(lb + 1, ']');
                    if (rb) *rb = '\0';
                    shell_assoc_set(self, argv[i], lb + 1, eq + 1);
                    if (rb) *rb = ']';
                    *lb = '[';
                } else {
                    const char *target_name = local_var_resolve_nameref(self, argv[i]);
                    if (!shell_var_set_scalar(self, target_name, eq + 1, !self->opt_posix)) {
                        *eq = '=';
                        if (out_pi) { out_pi->hProcess = NULL; out_pi->hThread = NULL; }
                        self->last_exit_code = 1;
                        return 1;
                    }
                    if (self->call_stack) local_var_set(self, target_name, eq + 1);
                }
                *eq = '=';
            }
            if (out_pi) { out_pi->hProcess = NULL; out_pi->hThread = NULL; }
            self->last_exit_code = 0;
            return 0;
        }

        /* Inline temporary env prefix: VAR=val ... cmd [args...] */
        int assign_cnt = 0;
        for (int i = 0; i < argc; i++) {
            char *eq = strchr(argv[i], '=');
            if (!eq || eq == argv[i]) break;
            bool valid_name = (isalpha((unsigned char)argv[i][0]) || argv[i][0] == '_');
            for (char *c = argv[i] + 1; valid_name && c < eq; c++) {
                if (!isalnum((unsigned char)*c) && *c != '_') valid_name = false;
            }
            if (!valid_name) break;
            assign_cnt++;
        }
        if (assign_cnt > 0 && assign_cnt < argc) {
            char saved_names[16][128];
            char saved_vals[16][1024];
            bool had_saved[16];
            int save_n = (assign_cnt < 16) ? assign_cnt : 16;
            for (int i = 0; i < save_n; i++) {
                char *eq = strchr(argv[i], '=');
                *eq = '\0';
                if (shell_var_is_readonly(self, argv[i])) {
                    fprintf(stderr, "ntzsh: %s: readonly variable\n", argv[i]);
                    *eq = '=';
                    for (int j = 0; j < i; j++) {
                        SetEnvironmentVariableA(saved_names[j], had_saved[j] ? saved_vals[j] : NULL);
                    }
                    if (out_pi) { out_pi->hProcess = NULL; out_pi->hThread = NULL; }
                    self->last_exit_code = 1;
                    return 1;
                }
                strncpy(saved_names[i], argv[i], 127);
                saved_names[i][127] = '\0';
                DWORD sl = GetEnvironmentVariableA(saved_names[i], saved_vals[i], sizeof(saved_vals[i]));
                had_saved[i] = (sl > 0 && sl < sizeof(saved_vals[i]));
                SetEnvironmentVariableA(saved_names[i], eq + 1);
                *eq = '=';
            }
            char *sub_cmd = (char *)calloc(1, NTZSH_MAX_INPUT);
            int sub_rc = 1;
            if (sub_cmd) {
                size_t sub_len = 0;
                for (int i = assign_cnt; i < argc; i++) {
                    if (!shell_append_quoted_arg(sub_cmd, NTZSH_MAX_INPUT, &sub_len, argv[i], i > assign_cnt)) {
                        break;
                    }
                }
                sub_rc = self->vptr->execute_line(self, sub_cmd);
                free(sub_cmd);
            }
            for (int i = 0; i < save_n; i++) {
                SetEnvironmentVariableA(saved_names[i], had_saved[i] ? saved_vals[i] : NULL);
            }
            if (out_pi) { out_pi->hProcess = NULL; out_pi->hThread = NULL; }
            self->last_exit_code = sub_rc;
            return sub_rc;
        }
    }

    /* Check Alias Substitution */
    const char *resolved_alias = self->alias_mgr->vptr->resolve(self->alias_mgr, argv[0]);
    if (resolved_alias) {
        char *rebuilt = (char *)malloc(NTZSH_MAX_INPUT);
        if (!rebuilt) {
            self->last_exit_code = 1;
            return 1;
        }
        snprintf(rebuilt, NTZSH_MAX_INPUT, "%s", resolved_alias);
        size_t rlen = strlen(rebuilt);
        for (int i = 1; i < argc; i++) {
            if (!shell_append_quoted_arg(rebuilt, NTZSH_MAX_INPUT, &rlen, argv[i], true)) break;
        }
        strncpy(line_buf, rebuilt, NTZSH_MAX_INPUT - 1);
        line_buf[NTZSH_MAX_INPUT - 1] = '\0';
        free(rebuilt);
        argc = parse_arguments(line_buf, argv);
        if (argc == 0) return 0;
    }

    RedirInfo rinfo;
    if (!redir_extract(&argc, argv, &rinfo)) {
        redir_info_free(&rinfo);
        self->last_exit_code = 1;
        return 1;
    }
    rinfo.noclobber = self->opt_noclobber;
    if (rinfo.has_heredoc && !rinfo.heredoc_quoted && rinfo.heredoc_content && rinfo.heredoc_content[0]) {
        char *exp_hd = (char *)malloc(NTZSH_MAX_INPUT);
        if (exp_hd) {
            shell_expand_variables(self, rinfo.heredoc_content, exp_hd, NTZSH_MAX_INPUT);
            free(rinfo.heredoc_content);
            rinfo.heredoc_content = exp_hd;
            rinfo.heredoc_len = strlen(exp_hd);
            rinfo.heredoc_cap = NTZSH_MAX_INPUT;
        }
    }
    if (argc == 0) {
        redir_info_free(&rinfo);
        return 0;
    }

    if (self->opt_correct && _isatty(_fileno(stdin)) &&
        !is_valid_command_name(self, argv[0])) {
        int corr = interactive_correct_command(self, &argc, argv);
        if (corr == CORRECT_ABORT) {
            redir_info_free(&rinfo);
            self->last_exit_code = 1;
            return 1;
        } else if (corr == CORRECT_EDIT) {
            redir_info_free(&rinfo);
            self->last_exit_code = 0;
            return 0;
        }
    }

    bool bypass_func = false;
    bool force_external = false;
    if (strcmp(argv[0], "builtin") == 0 && argc > 1) {
        bypass_func = true;
        for (int s = 0; s < argc - 1; s++) argv[s] = argv[s + 1];
        argc--;
        argv[argc] = NULL;
    } else if (strcmp(argv[0], "command") == 0 && argc > 1) {
        if (strcmp(argv[1], "-v") == 0 || strcmp(argv[1], "-V") == 0) {
            redir_info_free(&rinfo);
            argv[1] = argv[0];
            return builtin_which(self, argc - 1, argv + 1);
        }
        bypass_func = true;
        for (int s = 0; s < argc - 1; s++) argv[s] = argv[s + 1];
        argc--;
        argv[argc] = NULL;
    }

    bool is_func = (!bypass_func) && (func_table_get(self, argv[0]) != NULL);
    bool is_bultin_cmd = (!force_external) && is_builtin(argv[0]);

    if (out_pi && (pipe_in || pipe_out) && is_bultin_cmd) {
        redir_info_free(&rinfo);
        char self_exe[MAX_PATH];
        if (GetModuleFileNameA(NULL, self_exe, sizeof(self_exe)) == 0) return 127;
        char *child_argv[] = { self_exe, "-c", raw_slice, NULL };
        RedirInfo child_redir;
        memset(&child_redir, 0, sizeof(child_redir));
        return execute_external(self, 3, child_argv, &child_redir,
                                pipe_in, pipe_out, out_pi);
    }

    if (is_func || is_bultin_cmd) {
        int saved_pipe_in = -1;
        int saved_pipe_out = -1;

        if (pipe_in) {
            saved_pipe_in = _dup(_fileno(stdin));
            HANDLE h_dup = NULL;
            if (DuplicateHandle(GetCurrentProcess(), pipe_in, GetCurrentProcess(), &h_dup, 0, TRUE, DUPLICATE_SAME_ACCESS) && h_dup) {
                int fd_in = _open_osfhandle((intptr_t)h_dup, _O_RDONLY);
                if (fd_in >= 0) {
                    _dup2(fd_in, _fileno(stdin));
                    _close(fd_in);
                } else {
                    CloseHandle(h_dup);
                }
            }
        }
        if (pipe_out) {
            saved_pipe_out = _dup(_fileno(stdout));
            HANDLE h_dup = NULL;
            if (DuplicateHandle(GetCurrentProcess(), pipe_out, GetCurrentProcess(), &h_dup, 0, TRUE, DUPLICATE_SAME_ACCESS) && h_dup) {
                int fd_out = _open_osfhandle((intptr_t)h_dup, _O_WRONLY);
                if (fd_out >= 0) {
                    _dup2(fd_out, _fileno(stdout));
                    _close(fd_out);
                } else {
                    CloseHandle(h_dup);
                }
            }
        }

        RedirContext rctx;
        bool has_redir = (rinfo.has_stdin || rinfo.has_stdout || rinfo.has_stderr || rinfo.stderr_to_stdout || rinfo.stdout_to_stderr || rinfo.has_heredoc || rinfo.extra_fd_count > 0);
        if (has_redir) {
            if (!redir_apply_crt(&rinfo, &rctx)) {
                redir_info_free(&rinfo);
                if (saved_pipe_in >= 0) { _dup2(saved_pipe_in, _fileno(stdin)); _close(saved_pipe_in); }
                if (saved_pipe_out >= 0) { _dup2(saved_pipe_out, _fileno(stdout)); _close(saved_pipe_out); }
                self->last_exit_code = 1;
                return 1;
            }
        }

        int ret = 0;
        if (strcmp(argv[0], "local") == 0 || strcmp(argv[0], "typeset") == 0 || strcmp(argv[0], "declare") == 0) {
            bool is_assoc = false;
            bool is_nameref = false;
            bool is_unique = false;
            int arg_start = 1;
            while (arg_start < argc && argv[arg_start][0] == '-') {
                if (strchr(argv[arg_start], 'A') != NULL) is_assoc = true;
                if (strchr(argv[arg_start], 'n') != NULL) is_nameref = true;
                if (strchr(argv[arg_start], 'U') != NULL) is_unique = true;
                arg_start++;
            }
            if (is_unique) {
                for (int i = arg_start; i < argc; i++) {
                    char *eq = strchr(argv[i], '=');
                    if (eq) *eq = '\0';
                    zsh_array_set_unique(self, argv[i], true);
                    if (eq) *eq = '=';
                }
            }
            if (is_assoc) {
                for (int i = arg_start; i < argc; i++) {
                    char *eq = strchr(argv[i], '=');
                    if (eq) *eq = '\0';
                    shell_assoc_declare(self, argv[i]);
                    if (eq) *eq = '=';
                }
                ret = 0;
            } else if (is_nameref) {
                if (!self->call_stack) {
                    fprintf(stderr, "ntzsh: %s -n: can only be used in a function\n", argv[0]);
                    ret = 1;
                } else {
                    for (int i = arg_start; i < argc; i++) {
                        char *eq = strchr(argv[i], '=');
                        if (eq) {
                            *eq = '\0';
                            local_var_set_nameref(self, argv[i], eq + 1);
                            *eq = '=';
                        }
                    }
                    ret = 0;
                }
            } else if (!self->call_stack && strcmp(argv[0], "local") == 0) {
                fprintf(stderr, "ntzsh: %s: can only be used in a function\n", argv[0]);
                ret = 1;
            } else {
                for (int i = arg_start; i < argc; i++) {
                    char *eq = strchr(argv[i], '=');
                    if (eq && eq[1] == '(') {
                        *eq = '\0';
                        const char *aname = argv[i];
                        char *aitems[NTZSH_MAX_ARGS];
                        int acnt = 0;
                        const char *first = eq + 2;
                        if (*first) {
                            size_t fl = strlen(first);
                            if (fl > 0 && first[fl - 1] == ')') {
                                if (fl > 1) {
                                    char *dup = _strdup(first);
                                    if (dup) {
                                        dup[fl - 1] = '\0';
                                        aitems[acnt++] = dup;
                                    }
                                }
                            } else {
                                char *fdup = _strdup(first);
                                if (fdup) aitems[acnt++] = fdup;
                                while (i + 1 < argc) {
                                    i++;
                                    size_t tl = strlen(argv[i]);
                                    if (tl > 0 && argv[i][tl - 1] == ')') {
                                        if (tl > 1 && acnt < NTZSH_MAX_ARGS - 1) {
                                            char *dup = _strdup(argv[i]);
                                            if (dup) {
                                                dup[tl - 1] = '\0';
                                                aitems[acnt++] = dup;
                                            }
                                        }
                                        break;
                                    } else if (acnt < NTZSH_MAX_ARGS - 1) {
                                        char *dup = _strdup(argv[i]);
                                        if (dup) aitems[acnt++] = dup;
                                    }
                                }
                            }
                        }
                        zsh_array_set(self, aname, acnt, aitems, is_unique);
                        for (int k = 0; k < acnt; k++) free(aitems[k]);
                        *eq = '=';
                    } else if (eq) {
                        *eq = '\0';
                        if (self->call_stack) local_var_set(self, argv[i], eq + 1);
                        SetEnvironmentVariableA(argv[i], eq + 1);
                        *eq = '=';
                    } else {
                        if (self->call_stack) local_var_set(self, argv[i], "");
                    }
                }
                ret = 0;
            }
        } else if (strcmp(argv[0], "return") == 0) {
            self->is_returning = true;
            self->return_code = (argc > 1) ? atoi(argv[1]) : self->last_exit_code;
            self->last_exit_code = self->return_code;
            ret = self->return_code;
        } else if (strcmp(argv[0], "fork") == 0) {
            ret = builtin_fork(self, argc, argv);
        } else if (is_func) {
            UserFunc *uf = func_table_get(self, argv[0]);
            if (!call_frame_push(self, argc - 1, argv + 1)) {
                ret = 1;
            } else {
                if (!uf->body) {
                    ret = 0;
                } else if (uf->body->type == AST_COMMAND && uf->body->cmd.argc == 1) {
                    ret = ast_execute_script(self, uf->body->cmd.argv[0]);
                } else {
                    ret = ast_execute(self, uf->body);
                }
                call_frame_pop(self);
                self->is_returning = false;
            }
        } else if (strcmp(argv[0], ":") == 0) {
            ret = 0;
        } else if (strcmp(argv[0], "exec") == 0) {
            if (argc == 1) {
                has_redir = false; /* Keep redirections permanently */
                ret = 0;
            } else {
                char exec_cmd[NTZSH_MAX_INPUT] = {0};
                size_t elen = 0;
                for (int ei = 1; ei < argc; ei++) {
                    if (!shell_append_quoted_arg(exec_cmd, sizeof(exec_cmd), &elen, argv[ei], ei > 1)) break;
                }
                ret = self->vptr->execute_line(self, exec_cmd);
                self->exit_code = ret;
                self->last_exit_code = ret;
                self->running = false;
            }
        } else if (strcmp(argv[0], "type") == 0 && self->opt_posix) {
            ret = builtin_type(self, argc, argv);
        } else if (is_cmd_builtin_name(argv[0]))      ret = dispatch_cmd_builtin(self, argc, argv);
        else if (is_bsd_builtin_name(argv[0]))        ret = dispatch_bsd_builtin(self, argc, argv);
        else if (_stricmp(argv[0], "set") == 0) {
            if ((argc == 1 && self->opt_posix) ||
                (argc >= 2 && (argv[1][0] == '-' || argv[1][0] == '+'))) {
                ret = builtin_set(self, argc, argv);
            } else {
                ret = batch_builtin_set(self, argc, argv);
            }
        }
        else if (strcmp(argv[0], "shift") == 0)         ret = builtin_shift(self, argc, argv);
        else if (strcmp(argv[0], "readonly") == 0)      ret = builtin_readonly(self, argc, argv);
        else if (strcmp(argv[0], "umask") == 0)         ret = builtin_umask(self, argc, argv);
        else if (strcmp(argv[0], "times") == 0)         ret = builtin_times(self, argc, argv);
        else if (strcmp(argv[0], "hash") == 0)          ret = builtin_hash(self, argc, argv);
        else if (strcmp(argv[0], "fc") == 0)            ret = builtin_fc(self, argc, argv);
        else if (strcmp(argv[0], "newgrp") == 0)        ret = builtin_newgrp(self, argc, argv);
        else if (_stricmp(argv[0], "call") == 0) {
            ret = (argc > 1) ? batch_engine_execute_file(self, argv[1], argc - 2, argv + 2) : 0;
        }
        else if (strcmp(argv[0], "cd") == 0)            ret = builtin_cd(self, argc, argv);
        else if (strcmp(argv[0], "pushd") == 0)         ret = builtin_pushd(self, argc, argv);
        else if (strcmp(argv[0], "popd") == 0)          ret = builtin_popd(self, argc, argv);
        else if (strcmp(argv[0], "dirs") == 0)          ret = builtin_dirs(self, argc, argv);
        else if (strcmp(argv[0], "bindkey") == 0)       ret = builtin_bindkey(self, argc, argv);
        else if (strcmp(argv[0], "pwd") == 0)       ret = builtin_pwd(self, argc, argv);
        else if (strcmp(argv[0], "echo") == 0)      ret = builtin_echo(self, argc, argv);
        else if (strcmp(argv[0], "print") == 0)     ret = builtin_print(self, argc, argv);
        else if (strcmp(argv[0], "cat") == 0)       ret = builtin_cat(self, argc, argv);
        else if (strcmp(argv[0], "export") == 0)    ret = builtin_export(self, argc, argv);
        else if (strcmp(argv[0], "unset") == 0)     ret = builtin_unset(self, argc, argv);
        else if (strcmp(argv[0], "alias") == 0)     ret = builtin_alias(self, argc, argv);
        else if (strcmp(argv[0], "unalias") == 0)   ret = builtin_unalias(self, argc, argv);
        else if (strcmp(argv[0], "which") == 0 || strcmp(argv[0], "whence") == 0) ret = builtin_which(self, argc, argv);
        else if (strcmp(argv[0], "history") == 0)   ret = builtin_history(self, argc, argv);
        else if (strcmp(argv[0], "source") == 0 || strcmp(argv[0], ".") == 0) ret = builtin_source(self, argc, argv);
        else if (strcmp(argv[0], "setopt") == 0)    ret = builtin_setopt(self, argc, argv);
        else if (strcmp(argv[0], "unsetopt") == 0)  ret = builtin_unsetopt(self, argc, argv);
        else if (strcmp(argv[0], "emulate") == 0)   ret = builtin_emulate(self, argc, argv);
        else if (strcmp(argv[0], "psox") == 0)      ret = builtin_psox(self, argc, argv);
        else if (strcmp(argv[0], "wt") == 0 || strcmp(argv[0], "terminal") == 0) ret = builtin_wt(self, argc, argv);
        else if (strcmp(argv[0], "compdef") == 0)     ret = builtin_compdef(self, argc, argv);
        else if (strcmp(argv[0], "compctl") == 0)     ret = builtin_compctl(self, argc, argv);
        else if (strcmp(argv[0], "autoload") == 0)     ret = builtin_autoload(self, argc, argv);
        else if (strcmp(argv[0], "zstyle") == 0)       ret = builtin_zstyle(self, argc, argv);
        else if (strcmp(argv[0], "zle") == 0)          ret = builtin_zle(self, argc, argv);
        else if (strcmp(argv[0], "compadd") == 0)      ret = builtin_compadd(self, argc, argv);
        else if (strcmp(argv[0], "compinit") == 0)     ret = builtin_compinit(self, argc, argv);
        else if (strcmp(argv[0], "_describe") == 0)    ret = builtin_describe(self, argc, argv);
        else if (strcmp(argv[0], "_arguments") == 0)   ret = builtin_arguments(self, argc, argv);
        else if (strcmp(argv[0], "_files") == 0)       ret = builtin_files(self, argc, argv);
        else if (strcmp(argv[0], "_values") == 0)      ret = builtin_values(self, argc, argv);
        else if (strcmp(argv[0], "_wanted") == 0)      ret = builtin_wanted(self, argc, argv);
        else if (strcmp(argv[0], "_alternative") == 0) ret = builtin_alternative(self, argc, argv);
        else if (strcmp(argv[0], "_message") == 0)     ret = builtin_message(self, argc, argv);
        else if (strcmp(argv[0], "_call_program") == 0) ret = builtin_call_program(self, argc, argv);
        else if (strcmp(argv[0], "compset") == 0)      ret = builtin_compset(self, argc, argv);
        else if (strcmp(argv[0], "compquote") == 0)    ret = builtin_compquote(self, argc, argv);
        else if (strcmp(argv[0], "_tags") == 0)        ret = builtin_tags(self, argc, argv);
        else if (strcmp(argv[0], "_requested") == 0)   ret = builtin_requested(self, argc, argv);
        else if (strcmp(argv[0], "eval") == 0) {
            char eval_buf[NTZSH_MAX_INPUT] = {0};
            for (int ei = 1; ei < argc; ei++) {
                if (ei > 1) strncat(eval_buf, " ", sizeof(eval_buf) - strlen(eval_buf) - 1);
                strncat(eval_buf, argv[ei], sizeof(eval_buf) - strlen(eval_buf) - 1);
            }
            ret = eval_buf[0] ? ast_execute_script(self, eval_buf) : 0;
        }
        else if (strcmp(argv[0], "shopt") == 0) {
            bool set_opt = false, unset_opt = false, quiet_opt = false;
            int idx = 1;
            while (idx < argc && argv[idx][0] == '-') {
                if (strchr(argv[idx], 's')) set_opt = true;
                if (strchr(argv[idx], 'u')) unset_opt = true;
                if (strchr(argv[idx], 'q')) quiet_opt = true;
                idx++;
            }
            if (idx >= argc) {
                if (!quiet_opt) {
                    printf("extglob        \t%s\n", self->opt_extended_glob ? "on" : "off");
                    printf("pipefail       \t%s\n", self->opt_pipefail ? "on" : "off");
                    printf("ksharrays      \t%s\n", self->opt_ksh_arrays ? "on" : "off");
                }
                ret = 0;
            } else {
                ret = 0;
                for (; idx < argc; idx++) {
                    const char *oname = argv[idx];
                    if (strcmp(oname, "extglob") == 0 || strcmp(oname, "globstar") == 0) {
                        if (set_opt) self->opt_extended_glob = true;
                        else if (unset_opt) self->opt_extended_glob = false;
                        else if (quiet_opt && !self->opt_extended_glob) ret = 1;
                    } else if (strcmp(oname, "pipefail") == 0) {
                        if (set_opt) self->opt_pipefail = true;
                        else if (unset_opt) self->opt_pipefail = false;
                        else if (quiet_opt && !self->opt_pipefail) ret = 1;
                    } else if (strcmp(oname, "ksharrays") == 0) {
                        if (set_opt) self->opt_ksh_arrays = true;
                        else if (unset_opt) self->opt_ksh_arrays = false;
                        else if (quiet_opt && !self->opt_ksh_arrays) ret = 1;
                    } else if (strcmp(oname, "nullglob") == 0 || strcmp(oname, "dotglob") == 0 || strcmp(oname, "nocaseglob") == 0) {
                        /* Accepted Bash shopt options */
                    } else {
                        if (!quiet_opt) fprintf(stderr, "ntzsh: shopt: %s: invalid shell option name\n", oname);
                        ret = 1;
                    }
                }
            }
        }
        else if (strcmp(argv[0], "mapfile") == 0 || strcmp(argv[0], "readarray") == 0) {
            bool strip_nl = false;
            int max_lines = -1;
            const char *arr_name = "MAPFILE";
            for (int mi = 1; mi < argc; mi++) {
                if (strcmp(argv[mi], "-t") == 0) strip_nl = true;
                else if (strcmp(argv[mi], "-n") == 0 && mi + 1 < argc) max_lines = atoi(argv[++mi]);
                else if (argv[mi][0] != '-') arr_name = argv[mi];
            }
            char *items[NTZSH_MAX_ARGS];
            int item_cnt = 0;
            char line_in[NTZSH_MAX_INPUT];
            while (item_cnt < NTZSH_MAX_ARGS - 1 && (max_lines < 0 || item_cnt < max_lines) &&
                   fgets(line_in, sizeof(line_in), stdin) != NULL) {
                if (strip_nl) {
                    size_t ll = strlen(line_in);
                    while (ll > 0 && (line_in[ll - 1] == '\n' || line_in[ll - 1] == '\r')) {
                        line_in[--ll] = '\0';
                    }
                }
                items[item_cnt++] = _strdup(line_in);
            }
            zsh_array_set(self, arr_name, item_cnt, items, false);
            for (int mi = 0; mi < item_cnt; mi++) free(items[mi]);
            ret = 0;
        }
        else if (strcmp(argv[0], "ssh-agent") == 0) {
            bool has_pipe = (GetFileAttributesA("\\\\.\\pipe\\openssh-ssh-agent") != INVALID_FILE_ATTRIBUTES);
            bool want_s = (argc == 1 || (argc >= 2 && strcmp(argv[1], "-s") == 0));
            if (want_s || has_pipe) {
                printf("SSH_AUTH_SOCK='\\\\.\\pipe\\openssh-ssh-agent'; export SSH_AUTH_SOCK;\n"
                       "SSH_AGENT_PID=1; export SSH_AGENT_PID;\n"
                       "echo Agent pid 1;\n");
                ret = 0;
            } else {
                ret = 0;
            }
        }
        else if (strcmp(argv[0], "zstat") == 0)        ret = builtin_zstat(self, argc, argv);
        else if (strcmp(argv[0], "zparseopts") == 0)   ret = builtin_zparseopts(self, argc, argv);
        else if (strcmp(argv[0], "strftime") == 0)     ret = builtin_strftime(self, argc, argv);
        else if (strcmp(argv[0], "azsub") == 0)        ret = builtin_azsub(self, argc, argv);
        else if (strcmp(argv[0], "azimds") == 0)       ret = builtin_azimds(self, argc, argv);
        else if (strcmp(argv[0], "azrest") == 0)       ret = builtin_azrest(self, argc, argv);
        else if (strcmp(argv[0], "compaudit") == 0)    ret = builtin_compaudit(self, argc, argv);
        else if (strcmp(argv[0], "zpty") == 0)         ret = builtin_zpty(self, argc, argv);
        else if (strcmp(argv[0], "coproc") == 0) {
            if (argc > 1) {
                char bg_cmd[NTZSH_MAX_INPUT] = {0};
                for (int c = 1; c < argc; c++) {
                    if (c > 1) strncat(bg_cmd, " ", sizeof(bg_cmd) - strlen(bg_cmd) - 1);
                    strncat(bg_cmd, argv[c], sizeof(bg_cmd) - strlen(bg_cmd) - 1);
                }
                ret = shell_execute_pipeline_bg(self, bg_cmd, true);
            } else {
                ret = 0;
            }
        }
        else if (strcmp(argv[0], "add-zsh-hook") == 0) ret = builtin_add_zsh_hook(self, argc, argv);
        else if (strcmp(argv[0], "is-at-least") == 0)  ret = builtin_is_at_least(self, argc, argv);
        else if (strcmp(argv[0], "colors") == 0)       ret = builtin_colors(self, argc, argv);
        else if (strcmp(argv[0], "registry") == 0)  ret = builtin_registry(self, argc, argv);
        else if (strcmp(argv[0], "clear") == 0)     ret = builtin_clear(self, argc, argv);
        else if (strcmp(argv[0], "trap") == 0)      ret = builtin_trap(self, argc, argv);
        else if (strcmp(argv[0], "help") == 0)      ret = builtin_help(self, argc, argv);
        else if (strcmp(argv[0], "jobs") == 0)      ret = cmd_jobs(self, argc, argv);
        else if (strcmp(argv[0], "fg") == 0)        ret = cmd_fg(self, argc, argv);
        else if (strcmp(argv[0], "bg") == 0)        ret = cmd_bg(self, argc, argv);
        else if (strcmp(argv[0], "stop") == 0)      ret = cmd_stop(self, argc, argv);
        else if (strcmp(argv[0], "wait") == 0)      ret = cmd_wait(self, argc, argv);
        else if (strcmp(argv[0], "read") == 0)      ret = builtin_read(self, argc, argv);
        else if (strcmp(argv[0], "getopts") == 0)   ret = builtin_getopts(self, argc, argv);
        else if (strcmp(argv[0], "self-test") == 0 || strcmp(argv[0], "selftest") == 0) ret = run_self_tests(self);
        else if (strcmp(argv[0], "exit") == 0) {
            int code = self->last_exit_code;
            if (argc > 1) {
                char *endptr;
                code = (int)strtol(argv[1], &endptr, 10);
                if (*endptr != '\0') {
                    printf("\x1b[31mntzsh: exit: numeric argument required: %s\x1b[0m\n", argv[1]);
                    code = 2;
                }
            }
            if (self->trap_exit) {
                char *texit = self->trap_exit;
                self->trap_exit = NULL;
                self->vptr->execute_line(self, texit);
                free(texit);
            }
            self->exit_code = code;
            self->last_exit_code = code;
            self->running = false;
            ret = code;
        }

        if (has_redir) {
            redir_restore_crt(&rctx);
        }
        if (saved_pipe_out >= 0) {
            fflush(stdout);
            _dup2(saved_pipe_out, _fileno(stdout));
            _close(saved_pipe_out);
            if (_isatty(_fileno(stdout))) {
                setvbuf(stdout, NULL, _IONBF, 0);
            }
        }
        if (saved_pipe_in >= 0) {
            _dup2(saved_pipe_in, _fileno(stdin));
            _close(saved_pipe_in);
            if (_isatty(_fileno(stdin))) {
                setvbuf(stdin, NULL, _IONBF, 0);
            }
        }

        if (out_pi) {
            out_pi->hProcess = NULL;
            out_pi->hThread = NULL;
        }

        redir_info_free(&rinfo);
        self->last_exit_code = ret;
        return ret;
    }

    /* Auto-cd: supports UNIX / and Windows \ */
    char win32_test[MAX_PATH];
    path_to_win32(argv[0], win32_test, sizeof(win32_test));
    DWORD attr = GetFileAttributesA(win32_test);
    if (self->opt_autocd && !self->opt_posix && attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
        char prev[MAX_PATH] = {0};
        DWORD plen = GetCurrentDirectoryA(MAX_PATH, prev);
        if (plen == 0 || plen >= MAX_PATH) {
            strncpy(prev, self->cwd, sizeof(prev) - 1);
            prev[sizeof(prev) - 1] = '\0';
        }
        if (SetCurrentDirectoryA(win32_test)) {
            strncpy(self->oldpwd, prev, sizeof(self->oldpwd) - 1);
            self->oldpwd[sizeof(self->oldpwd) - 1] = '\0';
            DWORD clen = GetCurrentDirectoryA(MAX_PATH, self->cwd);
            if (clen == 0 || clen >= MAX_PATH) {
                strncpy(self->cwd, win32_test, sizeof(self->cwd) - 1);
                self->cwd[sizeof(self->cwd) - 1] = '\0';
            }
            SetEnvironmentVariableA("PWD", self->cwd);
            SetEnvironmentVariableA("OLDPWD", self->oldpwd);
            if (out_pi) { out_pi->hProcess = NULL; out_pi->hThread = NULL; }
            redir_info_free(&rinfo);
            self->last_exit_code = 0;
            return 0;
        }
    }

    int autoload_rc = 0;
    if (zsh_autoload_invoke(self, argv[0], argc, argv, &autoload_rc)) {
        if (out_pi) { out_pi->hProcess = NULL; out_pi->hThread = NULL; }
        redir_info_free(&rinfo);
        self->last_exit_code = autoload_rc;
        return autoload_rc;
    }

    /* External command */
    int ret = execute_external(self, argc, argv, &rinfo, pipe_in, pipe_out, out_pi);
    redir_info_free(&rinfo);
    self->last_exit_code = ret;
    return ret;
}

static void flush_procsub_out(Shell *self) {
    if (!self || self->procsub_out_count <= 0) return;
    int count = self->procsub_out_count;
    char *files[16];
    char *cmds[16];
    for (int i = 0; i < count; i++) {
        files[i] = self->procsub_out_files[i];
        cmds[i] = self->procsub_out_cmds[i];
        self->procsub_out_files[i] = NULL;
        self->procsub_out_cmds[i] = NULL;
    }
    self->procsub_out_count = 0;
    for (int i = 0; i < count; i++) {
        if (files[i] && cmds[i]) {
            char line[NTZSH_MAX_INPUT];
            snprintf(line, sizeof(line), "%s < \"%s\"", cmds[i], files[i]);
            self->vptr->execute_line(self, line);
            DeleteFileA(files[i]);
        }
        free(files[i]);
        free(cmds[i]);
    }
}

int shell_execute_single_command(Shell *self, char *raw_slice) {
    int rc = shell_execute_single_command_with_io(self, raw_slice, NULL, NULL, NULL);
    flush_procsub_out(self);
    return rc;
}

int shell_execute_pipeline(Shell *self, char *cmd_slice) {
    trim_whitespace(cmd_slice);
    if (*cmd_slice == '\0' || *cmd_slice == '#') return 0;

    if (cmd_slice[0] == '!' && (cmd_slice[1] == ' ' || cmd_slice[1] == '\t')) {
        char *rest = cmd_slice + 1;
        while (*rest == ' ' || *rest == '\t') rest++;
        bool prev_sup = self->suppress_errexit;
        self->suppress_errexit = true;
        int rc = shell_execute_pipeline(self, rest);
        self->suppress_errexit = prev_sup;
        int neg = (rc == 0) ? 1 : 0;
        self->last_exit_code = neg;
        return neg;
    }

    /* Check if pipe operator | exists outside quotes */
    char *stages[32];
    int stage_count = 0;

    char current_stage[NTZSH_MAX_INPUT];
    char *c = current_stage;
    const char *p = cmd_slice;
    bool in_single = false;
    bool in_double = false;
    int paren_depth = 0;

    char *c_end = current_stage + sizeof(current_stage) - 1;
    bool stage_limit_hit = false;

    while (*p) {
        if (*p == '\\' && *(p + 1) && !in_single) {
            if (c < c_end) *c++ = *p++; else p++;
            if (c < c_end) *c++ = *p++; else p++;
        } else if (*p == '\'' && !in_double) {
            in_single = !in_single;
            if (c < c_end) *c++ = *p++; else p++;
        } else if (*p == '"' && !in_single) {
            in_double = !in_double;
            if (c < c_end) *c++ = *p++; else p++;
        } else if (*p == '(' && !in_single && !in_double) {
            paren_depth++;
            if (c < c_end) *c++ = *p++; else p++;
        } else if (*p == ')' && !in_single && !in_double && paren_depth > 0) {
            paren_depth--;
            if (c < c_end) *c++ = *p++; else p++;
        } else if (*p == '|' && !in_single && !in_double && paren_depth == 0 && !(p > cmd_slice && *(p - 1) == '>')) {
            if (*(p + 1) == '|') {
                /* || logical OR */
                if (c < c_end) *c++ = *p++; else p++;
                if (c < c_end) *c++ = *p++; else p++;
            } else {
                *c = '\0';
                p++;
                trim_whitespace(current_stage);
                if (current_stage[0] != '\0') {
                    if (stage_count >= 32) {
                        stage_limit_hit = true;
                        break;
                    }
                    stages[stage_count++] = _strdup(current_stage);
                }
                c = current_stage;
            }
        } else {
            if (c < c_end) *c++ = *p++; else p++;
        }
    }
    *c = '\0';
    trim_whitespace(current_stage);
    if (!stage_limit_hit && current_stage[0] != '\0') {
        if (stage_count >= 32) {
            stage_limit_hit = true;
        } else {
            stages[stage_count++] = _strdup(current_stage);
        }
    }
    if (stage_limit_hit) {
        fprintf(stderr, "ntzsh: pipeline exceeds maximum of 32 stages\n");
        for (int i = 0; i < stage_count; i++) free(stages[i]);
        self->last_exit_code = 1;
        return 1;
    }

    if (stage_count <= 1) {
        for (int i = 0; i < stage_count; i++) free(stages[i]);
        int ret = shell_execute_single_command(self, cmd_slice);
        self->pipestatus[0] = ret;
        self->pipestatus_count = 1;
        return ret;
    }

    /* Multi-stage pipeline */
    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    sa.lpSecurityDescriptor = NULL;

    typedef struct PipeHandle {
        HANDLE read;
        HANDLE write;
    } PipeHandle;

    PipeHandle pipes[31];
    for (int i = 0; i < stage_count - 1; i++) {
        if (!CreatePipe(&pipes[i].read, &pipes[i].write, &sa, 16 * 1024 * 1024)) {
            fprintf(stderr, "ntzsh: failed to create pipeline\n");
            for (int j = 0; j < i; j++) {
                CloseHandle(pipes[j].read);
                CloseHandle(pipes[j].write);
            }
            for (int k = 0; k < stage_count; k++) free(stages[k]);
            return 1;
        }
    }

    HANDLE procs_to_wait[32];
    int proc_count = 0;
    HANDLE stage_procs[32] = {0};
    int stage_ret[32] = {0};
    int last_exit = 0;

    for (int i = 0; i < stage_count; i++) {
        HANDLE h_in = (i == 0) ? NULL : pipes[i - 1].read;
        HANDLE h_out = (i == stage_count - 1) ? NULL : pipes[i].write;

        PROCESS_INFORMATION pi;
        ZeroMemory(&pi, sizeof(pi));

        for (int p = 0; p < stage_count - 1; p++) {
            if (pipes[p].read) {
                SetHandleInformation(pipes[p].read, HANDLE_FLAG_INHERIT,
                                     (pipes[p].read == h_in) ? HANDLE_FLAG_INHERIT : 0);
            }
            if (pipes[p].write) {
                SetHandleInformation(pipes[p].write, HANDLE_FLAG_INHERIT,
                                     (pipes[p].write == h_out) ? HANDLE_FLAG_INHERIT : 0);
            }
        }
        stage_ret[i] = shell_execute_single_command_with_io(self, stages[i], h_in, h_out, &pi);
        stage_procs[i] = pi.hProcess;
        for (int p = 0; p < stage_count - 1; p++) {
            if (pipes[p].read) SetHandleInformation(pipes[p].read, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
            if (pipes[p].write) SetHandleInformation(pipes[p].write, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
        }

        /* Close pipe write handle in parent as soon as stage is launched */
        if (h_out) {
            CloseHandle(h_out);
            pipes[i].write = NULL;
        }
        /* Close previous pipe read handle in parent once consumed */
        if (h_in) {
            CloseHandle(h_in);
            pipes[i - 1].read = NULL;
        }

        if (pi.hProcess) {
            procs_to_wait[proc_count++] = pi.hProcess;
            CloseHandle(pi.hThread);
        }
    }

    /* Wait for all spawned processes in the pipeline */
    if (proc_count > 0) {
        WaitForMultipleObjects(proc_count, procs_to_wait, TRUE, INFINITE);
    }

    self->pipestatus_count = stage_count;
    for (int i = 0; i < stage_count; i++) {
        if (stage_procs[i]) {
            DWORD exit_code = 0;
            GetExitCodeProcess(stage_procs[i], &exit_code);
            self->pipestatus[i] = (int)exit_code;
            CloseHandle(stage_procs[i]);
        } else {
            self->pipestatus[i] = stage_ret[i];
        }
    }
    if (self->opt_pipefail) {
        last_exit = 0;
        for (int i = stage_count - 1; i >= 0; i--) {
            if (self->pipestatus[i] != 0) {
                last_exit = self->pipestatus[i];
                break;
            }
        }
    } else {
        last_exit = self->pipestatus[stage_count - 1];
    }

    for (int i = 0; i < stage_count; i++) {
        free(stages[i]);
    }

    for (int i = 0; i < stage_count - 1; i++) {
        if (pipes[i].read) { CloseHandle(pipes[i].read); pipes[i].read = NULL; }
        if (pipes[i].write) { CloseHandle(pipes[i].write); pipes[i].write = NULL; }
    }

    self->last_exit_code = last_exit;
    return last_exit;
}

/* ========================================================================= */
/*          LOGICAL STATE FORKING (SPAWN + SNAPSHOT OVER PIPE)               */
/* ========================================================================= */

#define ZSH_FORK_MAGIC   0x5A534846u /* "ZSHF" */
#define ZSH_FORK_VERSION 1u

typedef struct ZshForkHeader {
    uint32_t magic;
    uint32_t version;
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
    int umask_val;
    bool prompt_twoline;
    bool keymap_vi;
    bool vi_insert_mode;
    int optind;
    int optpos;
    int current_lineno;
    int last_exit_code;
} ZshForkHeader;

static bool zsh_pipe_write_all(HANDLE hPipe, const void *buf, size_t len) {
    const BYTE *p = (const BYTE *)buf;
    size_t remaining = len;
    while (remaining > 0) {
        DWORD chunk = (remaining > 0x40000000u) ? 0x40000000u : (DWORD)remaining;
        DWORD written = 0;
        if (!WriteFile(hPipe, p, chunk, &written, NULL) || written == 0) return false;
        p += written;
        remaining -= written;
    }
    return true;
}

static bool zsh_pipe_read_all(HANDLE hPipe, void *buf, size_t len) {
    BYTE *p = (BYTE *)buf;
    size_t remaining = len;
    while (remaining > 0) {
        DWORD chunk = (remaining > 0x40000000u) ? 0x40000000u : (DWORD)remaining;
        DWORD nread = 0;
        if (!ReadFile(hPipe, p, chunk, &nread, NULL) || nread == 0) return false;
        p += nread;
        remaining -= nread;
    }
    return true;
}

static bool zsh_fork_write_str(HANDLE hPipe, const char *s) {
    if (!s) {
        uint32_t null_marker = UINT32_MAX;
        return zsh_pipe_write_all(hPipe, &null_marker, sizeof(null_marker));
    }
    size_t slen = strlen(s);
    if (slen >= UINT32_MAX) return false;
    uint32_t len32 = (uint32_t)slen;
    if (!zsh_pipe_write_all(hPipe, &len32, sizeof(len32))) return false;
    if (len32 > 0 && !zsh_pipe_write_all(hPipe, s, len32)) return false;
    return true;
}

static bool zsh_fork_read_str(HANDLE hPipe, char **out) {
    *out = NULL;
    uint32_t len32 = 0;
    if (!zsh_pipe_read_all(hPipe, &len32, sizeof(len32))) return false;
    if (len32 == UINT32_MAX) return true;
    if (len32 > 16u * 1024u * 1024u) return false;
    char *buf = (char *)malloc((size_t)len32 + 1);
    if (!buf) return false;
    if (len32 > 0 && !zsh_pipe_read_all(hPipe, buf, len32)) {
        free(buf);
        return false;
    }
    buf[len32] = '\0';
    *out = buf;
    return true;
}

static bool zsh_fork_write_ast(HANDLE hPipe, const ASTNode *node) {
    if (!node) {
        uint8_t present = 0;
        return zsh_pipe_write_all(hPipe, &present, sizeof(present));
    }
    uint8_t present = 1;
    uint32_t type = (uint32_t)node->type;
    if (!zsh_pipe_write_all(hPipe, &present, sizeof(present)) ||
        !zsh_pipe_write_all(hPipe, &type, sizeof(type))) {
        return false;
    }
    switch (node->type) {
        case AST_COMMAND: {
            uint32_t argc = (uint32_t)(node->cmd.argc > 0 ? node->cmd.argc : 0);
            if (!zsh_pipe_write_all(hPipe, &argc, sizeof(argc))) return false;
            for (uint32_t i = 0; i < argc; i++) {
                if (!zsh_fork_write_str(hPipe, node->cmd.argv[i])) return false;
            }
            break;
        }
        case AST_IF:
            if (!zsh_fork_write_ast(hPipe, node->if_stmt.cond) ||
                !zsh_fork_write_ast(hPipe, node->if_stmt.then_branch) ||
                !zsh_fork_write_ast(hPipe, node->if_stmt.else_branch)) return false;
            break;
        case AST_FOR:
        case AST_SELECT: {
            uint32_t cnt = (uint32_t)(node->for_loop.item_count > 0 ? node->for_loop.item_count : 0);
            if (!zsh_fork_write_str(hPipe, node->for_loop.var_name) ||
                !zsh_pipe_write_all(hPipe, &cnt, sizeof(cnt))) return false;
            for (uint32_t i = 0; i < cnt; i++) {
                if (!zsh_fork_write_str(hPipe, node->for_loop.items[i])) return false;
            }
            if (!zsh_fork_write_ast(hPipe, node->for_loop.body)) return false;
            break;
        }
        case AST_WHILE:
        case AST_UNTIL:
            if (!zsh_fork_write_ast(hPipe, node->while_loop.cond) ||
                !zsh_fork_write_ast(hPipe, node->while_loop.body)) return false;
            break;
        case AST_FUNC_DEF:
            if (!zsh_fork_write_str(hPipe, node->func_def.name) ||
                !zsh_fork_write_ast(hPipe, node->func_def.body)) return false;
            break;
        case AST_BLOCK:
            if (!zsh_fork_write_ast(hPipe, node->block.first)) return false;
            break;
        case AST_ARITH:
            if (!zsh_fork_write_str(hPipe, node->arith.expr)) return false;
            break;
        case AST_SEQUENCE: {
            int32_t op = (int32_t)node->seq.op;
            if (!zsh_fork_write_ast(hPipe, node->seq.left) ||
                !zsh_fork_write_ast(hPipe, node->seq.right) ||
                !zsh_pipe_write_all(hPipe, &op, sizeof(op))) return false;
            break;
        }
        case AST_CASE: {
            uint32_t arms = (uint32_t)(node->case_stmt.arm_count > 0 ? node->case_stmt.arm_count : 0);
            if (!zsh_fork_write_str(hPipe, node->case_stmt.word) ||
                !zsh_pipe_write_all(hPipe, &arms, sizeof(arms))) return false;
            for (uint32_t i = 0; i < arms; i++) {
                uint8_t ft = node->case_stmt.arms[i].fallthrough ? 1 : 0;
                if (!zsh_fork_write_str(hPipe, node->case_stmt.arms[i].pattern) ||
                    !zsh_fork_write_ast(hPipe, node->case_stmt.arms[i].body) ||
                    !zsh_pipe_write_all(hPipe, &ft, sizeof(ft))) return false;
            }
            break;
        }
        case AST_ALWAYS:
            if (!zsh_fork_write_ast(hPipe, node->always_stmt.try_body) ||
                !zsh_fork_write_ast(hPipe, node->always_stmt.always_body)) return false;
            break;
        case AST_RAW_LINE:
            if (!zsh_fork_write_str(hPipe, node->raw_line.line) ||
                !zsh_fork_write_str(hPipe, node->raw_line.heredoc_body)) return false;
            break;
        case AST_FOR_ARITH:
            if (!zsh_fork_write_str(hPipe, node->for_arith.init_expr) ||
                !zsh_fork_write_str(hPipe, node->for_arith.cond_expr) ||
                !zsh_fork_write_str(hPipe, node->for_arith.step_expr) ||
                !zsh_fork_write_ast(hPipe, node->for_arith.body)) return false;
            break;
        case AST_ANON_FUNC: {
            uint32_t argc = (uint32_t)(node->anon_func.argc > 0 ? node->anon_func.argc : 0);
            if (!zsh_fork_write_ast(hPipe, node->anon_func.body) ||
                !zsh_pipe_write_all(hPipe, &argc, sizeof(argc))) return false;
            for (uint32_t i = 0; i < argc; i++) {
                if (!zsh_fork_write_str(hPipe, node->anon_func.argv[i])) return false;
            }
            break;
        }
        case AST_REDIR:
            if (!zsh_fork_write_ast(hPipe, node->redir.inner) ||
                !zsh_fork_write_str(hPipe, node->redir.redir_str)) return false;
            break;
        case AST_PIPELINE:
            if (!zsh_fork_write_ast(hPipe, node->pipeline.left) ||
                !zsh_fork_write_ast(hPipe, node->pipeline.right)) return false;
            break;
        default:
            return false;
    }
    return zsh_fork_write_ast(hPipe, node->next);
}

static bool zsh_fork_read_ast(HANDLE hPipe, ASTNode **out) {
    *out = NULL;
    uint8_t present = 0;
    if (!zsh_pipe_read_all(hPipe, &present, sizeof(present))) return false;
    if (!present) return true;

    uint32_t type = 0;
    if (!zsh_pipe_read_all(hPipe, &type, sizeof(type))) return false;
    ASTNode *node = (ASTNode *)calloc(1, sizeof(ASTNode));
    if (!node) return false;
    node->type = (ASTNodeType)type;

    bool ok = true;
    switch (node->type) {
        case AST_COMMAND: {
            uint32_t argc = 0;
            if (!zsh_pipe_read_all(hPipe, &argc, sizeof(argc)) || argc > 65536u) { ok = false; break; }
            node->cmd.argc = (int)argc;
            if (argc > 0) {
                node->cmd.argv = (char **)calloc(argc + 1, sizeof(char *));
                if (!node->cmd.argv) { ok = false; break; }
                for (uint32_t i = 0; i < argc; i++) {
                    if (!zsh_fork_read_str(hPipe, &node->cmd.argv[i])) { ok = false; break; }
                }
            }
            break;
        }
        case AST_IF:
            ok = zsh_fork_read_ast(hPipe, &node->if_stmt.cond) &&
                 zsh_fork_read_ast(hPipe, &node->if_stmt.then_branch) &&
                 zsh_fork_read_ast(hPipe, &node->if_stmt.else_branch);
            break;
        case AST_FOR:
        case AST_SELECT: {
            uint32_t cnt = 0;
            if (!zsh_fork_read_str(hPipe, &node->for_loop.var_name) ||
                !zsh_pipe_read_all(hPipe, &cnt, sizeof(cnt)) || cnt > 65536u) { ok = false; break; }
            node->for_loop.item_count = (int)cnt;
            if (cnt > 0) {
                node->for_loop.items = (char **)calloc(cnt, sizeof(char *));
                if (!node->for_loop.items) { ok = false; break; }
                for (uint32_t i = 0; i < cnt; i++) {
                    if (!zsh_fork_read_str(hPipe, &node->for_loop.items[i])) { ok = false; break; }
                }
            }
            if (ok) ok = zsh_fork_read_ast(hPipe, &node->for_loop.body);
            break;
        }
        case AST_WHILE:
        case AST_UNTIL:
            ok = zsh_fork_read_ast(hPipe, &node->while_loop.cond) &&
                 zsh_fork_read_ast(hPipe, &node->while_loop.body);
            break;
        case AST_FUNC_DEF:
            ok = zsh_fork_read_str(hPipe, &node->func_def.name) &&
                 zsh_fork_read_ast(hPipe, &node->func_def.body);
            break;
        case AST_BLOCK:
            ok = zsh_fork_read_ast(hPipe, &node->block.first);
            break;
        case AST_ARITH:
            ok = zsh_fork_read_str(hPipe, &node->arith.expr);
            break;
        case AST_SEQUENCE: {
            int32_t op = 0;
            ok = zsh_fork_read_ast(hPipe, &node->seq.left) &&
                 zsh_fork_read_ast(hPipe, &node->seq.right) &&
                 zsh_pipe_read_all(hPipe, &op, sizeof(op));
            node->seq.op = (int)op;
            break;
        }
        case AST_CASE: {
            uint32_t arms = 0;
            if (!zsh_fork_read_str(hPipe, &node->case_stmt.word) ||
                !zsh_pipe_read_all(hPipe, &arms, sizeof(arms)) || arms > 65536u) { ok = false; break; }
            node->case_stmt.arm_count = (int)arms;
            if (arms > 0) {
                node->case_stmt.arms = (CaseArm *)calloc(arms, sizeof(CaseArm));
                if (!node->case_stmt.arms) { ok = false; break; }
                for (uint32_t i = 0; i < arms; i++) {
                    uint8_t ft = 0;
                    if (!zsh_fork_read_str(hPipe, &node->case_stmt.arms[i].pattern) ||
                        !zsh_fork_read_ast(hPipe, &node->case_stmt.arms[i].body) ||
                        !zsh_pipe_read_all(hPipe, &ft, sizeof(ft))) { ok = false; break; }
                    node->case_stmt.arms[i].fallthrough = (ft != 0);
                }
            }
            break;
        }
        case AST_ALWAYS:
            ok = zsh_fork_read_ast(hPipe, &node->always_stmt.try_body) &&
                 zsh_fork_read_ast(hPipe, &node->always_stmt.always_body);
            break;
        case AST_RAW_LINE:
            ok = zsh_fork_read_str(hPipe, &node->raw_line.line) &&
                 zsh_fork_read_str(hPipe, &node->raw_line.heredoc_body);
            break;
        case AST_FOR_ARITH:
            ok = zsh_fork_read_str(hPipe, &node->for_arith.init_expr) &&
                 zsh_fork_read_str(hPipe, &node->for_arith.cond_expr) &&
                 zsh_fork_read_str(hPipe, &node->for_arith.step_expr) &&
                 zsh_fork_read_ast(hPipe, &node->for_arith.body);
            break;
        case AST_ANON_FUNC: {
            uint32_t argc = 0;
            if (!zsh_fork_read_ast(hPipe, &node->anon_func.body) ||
                !zsh_pipe_read_all(hPipe, &argc, sizeof(argc)) || argc > 65536u) { ok = false; break; }
            node->anon_func.argc = (int)argc;
            if (argc > 0) {
                node->anon_func.argv = (char **)calloc(argc + 1, sizeof(char *));
                if (!node->anon_func.argv) { ok = false; break; }
                for (uint32_t i = 0; i < argc; i++) {
                    if (!zsh_fork_read_str(hPipe, &node->anon_func.argv[i])) { ok = false; break; }
                }
            }
            break;
        }
        case AST_REDIR:
            ok = zsh_fork_read_ast(hPipe, &node->redir.inner) &&
                 zsh_fork_read_str(hPipe, &node->redir.redir_str);
            break;
        case AST_PIPELINE:
            ok = zsh_fork_read_ast(hPipe, &node->pipeline.left) &&
                 zsh_fork_read_ast(hPipe, &node->pipeline.right);
            break;
        default:
            ok = false;
            break;
    }

    if (ok) ok = zsh_fork_read_ast(hPipe, &node->next);
    if (!ok) {
        ast_destroy(node);
        return false;
    }
    *out = node;
    return true;
}

static bool zsh_fork_write_snapshot(HANDLE hPipe, Shell *parent, const char *command) {
    ZshForkHeader hdr;
    ZeroMemory(&hdr, sizeof(hdr));
    hdr.magic = ZSH_FORK_MAGIC;
    hdr.version = ZSH_FORK_VERSION;
    hdr.opt_autocd = parent->opt_autocd;
    hdr.opt_correct = parent->opt_correct;
    hdr.opt_posix = parent->opt_posix;
    hdr.opt_autopair = parent->opt_autopair;
    hdr.opt_transient = parent->opt_transient;
    hdr.opt_errexit = parent->opt_errexit;
    hdr.opt_pipefail = parent->opt_pipefail;
    hdr.opt_extended_glob = parent->opt_extended_glob;
    hdr.opt_ksh_arrays = parent->opt_ksh_arrays;
    hdr.opt_prompt_subst = parent->opt_prompt_subst;
    hdr.opt_nounset = parent->opt_nounset;
    hdr.opt_noglob = parent->opt_noglob;
    hdr.opt_xtrace = parent->opt_xtrace;
    hdr.opt_allexport = parent->opt_allexport;
    hdr.opt_noclobber = parent->opt_noclobber;
    hdr.opt_sh_word_split = parent->opt_sh_word_split;
    hdr.umask_val = parent->umask_val;
    hdr.prompt_twoline = parent->prompt_twoline;
    hdr.keymap_vi = parent->keymap_vi;
    hdr.vi_insert_mode = parent->vi_insert_mode;
    hdr.optind = parent->optind;
    hdr.optpos = parent->optpos;
    hdr.current_lineno = parent->current_lineno;
    hdr.last_exit_code = parent->last_exit_code;
    if (!zsh_pipe_write_all(hPipe, &hdr, sizeof(hdr))) return false;

    char cwd_buf[MAX_PATH] = {0};
    GetCurrentDirectoryA(sizeof(cwd_buf), cwd_buf);
    if (!zsh_fork_write_str(hPipe, cwd_buf) ||
        !zsh_fork_write_str(hPipe, parent->oldpwd) ||
        !zsh_fork_write_str(hPipe, parent->prompt_format) ||
        !zsh_fork_write_str(hPipe, parent->color_user) ||
        !zsh_fork_write_str(hPipe, parent->color_host) ||
        !zsh_fork_write_str(hPipe, parent->color_cwd) ||
        !zsh_fork_write_str(hPipe, parent->color_symbol) ||
        !zsh_fork_write_str(hPipe, parent->trap_int) ||
        !zsh_fork_write_str(hPipe, parent->trap_term)) {
        return false;
    }

    uint32_t ds_cnt = (uint32_t)(parent->dirstack_count > 0 ? parent->dirstack_count : 0);
    if (ds_cnt > NTZSH_DIRSTACK_CAP) ds_cnt = NTZSH_DIRSTACK_CAP;
    if (!zsh_pipe_write_all(hPipe, &ds_cnt, sizeof(ds_cnt))) return false;
    for (uint32_t i = 0; i < ds_cnt; i++) {
        if (!zsh_fork_write_str(hPipe, parent->dirstack[i])) return false;
    }

    uint32_t s_argc = (uint32_t)(parent->script_argc > 0 && parent->script_argv ? parent->script_argc : 0);
    if (!zsh_pipe_write_all(hPipe, &s_argc, sizeof(s_argc))) return false;
    if (parent->script_argv) {
        for (uint32_t i = 0; i < s_argc; i++) {
            if (!zsh_fork_write_str(hPipe, parent->script_argv[i])) return false;
        }
    }

    uint32_t alias_cnt = (uint32_t)(parent->alias_mgr ? parent->alias_mgr->count : 0);
    if (!zsh_pipe_write_all(hPipe, &alias_cnt, sizeof(alias_cnt))) return false;
    if (parent->alias_mgr) {
        for (uint32_t i = 0; i < alias_cnt; i++) {
            if (!zsh_fork_write_str(hPipe, parent->alias_mgr->entries[i].name) ||
                !zsh_fork_write_str(hPipe, parent->alias_mgr->entries[i].replacement)) return false;
        }
    }

    uint32_t assoc_cnt = 0;
    for (AssocEntry *ae = parent->assoc_vars; ae; ae = ae->next) assoc_cnt++;
    if (!zsh_pipe_write_all(hPipe, &assoc_cnt, sizeof(assoc_cnt))) return false;
    for (AssocEntry *ae = parent->assoc_vars; ae; ae = ae->next) {
        if (!zsh_fork_write_str(hPipe, ae->array_name) ||
            !zsh_fork_write_str(hPipe, ae->key) ||
            !zsh_fork_write_str(hPipe, ae->value)) return false;
    }

    uint32_t arr_cnt = 0;
    for (ZshArray *za = parent->zsh_arrays; za; za = za->next) arr_cnt++;
    if (!zsh_pipe_write_all(hPipe, &arr_cnt, sizeof(arr_cnt))) return false;
    for (ZshArray *za = parent->zsh_arrays; za; za = za->next) {
        uint8_t uniq = za->unique ? 1 : 0;
        uint32_t icnt = (uint32_t)(za->count > 0 ? za->count : 0);
        if (!zsh_fork_write_str(hPipe, za->name) ||
            !zsh_pipe_write_all(hPipe, &uniq, sizeof(uniq)) ||
            !zsh_pipe_write_all(hPipe, &icnt, sizeof(icnt))) return false;
        for (uint32_t i = 0; i < icnt; i++) {
            if (!zsh_fork_write_str(hPipe, za->items[i])) return false;
        }
    }

    uint32_t fn_cnt = 0;
    for (UserFunc *uf = parent->func_table; uf; uf = uf->next) fn_cnt++;
    if (!zsh_pipe_write_all(hPipe, &fn_cnt, sizeof(fn_cnt))) return false;
    for (UserFunc *uf = parent->func_table; uf; uf = uf->next) {
        if (!zsh_fork_write_str(hPipe, uf->name) ||
            !zsh_fork_write_ast(hPipe, uf->body)) return false;
    }

    uint32_t auto_cnt = 0;
    for (AutoloadEntry *al = parent->autoloads; al; al = al->next) auto_cnt++;
    if (!zsh_pipe_write_all(hPipe, &auto_cnt, sizeof(auto_cnt))) return false;
    for (AutoloadEntry *al = parent->autoloads; al; al = al->next) {
        uint8_t ks = al->ksh_style ? 1 : 0;
        if (!zsh_fork_write_str(hPipe, al->name) ||
            !zsh_pipe_write_all(hPipe, &ks, sizeof(ks))) return false;
    }

    return zsh_fork_write_str(hPipe, command ? command : "");
}

bool shell_fork_spawn(Shell *parent, const char *command, bool background, int *out_exit_code, DWORD *out_pid) {
    if (!parent || !command || !*command) return false;

    char self_exe[MAX_PATH];
    DWORD exe_len = GetModuleFileNameA(NULL, self_exe, sizeof(self_exe));
    if (exe_len == 0 || exe_len >= sizeof(self_exe)) return false;

    SECURITY_ATTRIBUTES sa;
    ZeroMemory(&sa, sizeof(sa));
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE hReadPipe = NULL;
    HANDLE hWritePipe = NULL;
    if (!CreatePipe(&hReadPipe, &hWritePipe, &sa, 0)) return false;
    SetHandleInformation(hWritePipe, HANDLE_FLAG_INHERIT, 0);

    fflush(stdout);
    fflush(stderr);

    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    intptr_t os_in = _get_osfhandle(_fileno(stdin));
    intptr_t os_out = _get_osfhandle(_fileno(stdout));
    intptr_t os_err = _get_osfhandle(_fileno(stderr));
    si.hStdInput = (os_in != -1) ? (HANDLE)os_in : GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = (os_out != -1) ? (HANDLE)os_out : GetStdHandle(STD_OUTPUT_HANDLE);
    si.hStdError = (os_err != -1) ? (HANDLE)os_err : GetStdHandle(STD_ERROR_HANDLE);
    ZeroMemory(&pi, sizeof(pi));

    char cmdline[MAX_PATH + 64];
    snprintf(cmdline, sizeof(cmdline), "\"%s\" --fork-pipe %llu",
             self_exe, (unsigned long long)(uintptr_t)hReadPipe);

    BOOL created = CreateProcessA(NULL, cmdline, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi);
    CloseHandle(hReadPipe);
    if (!created) {
        CloseHandle(hWritePipe);
        return false;
    }

    bool wrote = zsh_fork_write_snapshot(hWritePipe, parent, command);
    CloseHandle(hWritePipe);

    if (!wrote) {
        WaitForSingleObject(pi.hProcess, 1000);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return false;
    }

    if (out_pid) *out_pid = pi.dwProcessId;
    if (background) {
        int jid = job_mgr_add(parent->job_mgr, pi.dwProcessId, pi.hProcess, pi.hThread, command);
        if (jid < 0) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            parent->last_exit_code = 1;
            if (out_exit_code) *out_exit_code = 1;
            return false;
        }
        printf("[%d] %lu\n", jid, pi.dwProcessId);
        fflush(stdout);
        parent->last_exit_code = 0;
        if (out_exit_code) *out_exit_code = 0;
    } else {
        CloseHandle(pi.hThread);
        WaitForSingleObject(pi.hProcess, INFINITE);
        DWORD exit_code = 0;
        GetExitCodeProcess(pi.hProcess, &exit_code);
        CloseHandle(pi.hProcess);
        parent->last_exit_code = (int)exit_code;
        if (out_exit_code) *out_exit_code = (int)exit_code;
    }
    return true;
}

int shell_run_fork_child(Shell *shell, const char *pipe_handle_arg) {
    if (!shell || !pipe_handle_arg || !*pipe_handle_arg) return 1;
    char *end_ptr = NULL;
    unsigned long long raw_handle = _strtoui64(pipe_handle_arg, &end_ptr, 10);
    if (!end_ptr || *end_ptr != '\0' || raw_handle == 0) return 1;
    HANDLE hPipe = (HANDLE)(uintptr_t)raw_handle;

    ZshForkHeader hdr;
    if (!zsh_pipe_read_all(hPipe, &hdr, sizeof(hdr)) ||
        hdr.magic != ZSH_FORK_MAGIC || hdr.version != ZSH_FORK_VERSION) {
        CloseHandle(hPipe);
        return 1;
    }

    shell->running = true;
    shell->start_tick = GetTickCount();
    shell->opt_autocd = hdr.opt_autocd;
    shell->opt_correct = hdr.opt_correct;
    shell->opt_posix = hdr.opt_posix;
    shell->opt_autopair = hdr.opt_autopair;
    shell->opt_transient = hdr.opt_transient;
    shell->opt_errexit = hdr.opt_errexit;
    shell->opt_pipefail = hdr.opt_pipefail;
    shell->opt_extended_glob = hdr.opt_extended_glob;
    shell->opt_ksh_arrays = hdr.opt_ksh_arrays;
    shell->opt_prompt_subst = hdr.opt_prompt_subst;
    shell->opt_nounset = hdr.opt_nounset;
    shell->opt_noglob = hdr.opt_noglob;
    shell->opt_xtrace = hdr.opt_xtrace;
    shell->opt_allexport = hdr.opt_allexport;
    shell->opt_noclobber = hdr.opt_noclobber;
    shell->opt_sh_word_split = hdr.opt_sh_word_split;
    shell->umask_val = hdr.umask_val;
    shell->prompt_twoline = hdr.prompt_twoline;
    shell->keymap_vi = hdr.keymap_vi;
    shell->vi_insert_mode = hdr.vi_insert_mode;
    shell->optind = hdr.optind;
    shell->optpos = hdr.optpos;
    shell->current_lineno = hdr.current_lineno;
    shell->last_exit_code = hdr.last_exit_code;

    char *cwd = NULL, *oldpwd = NULL, *pfmt = NULL;
    char *cu = NULL, *ch = NULL, *cc = NULL, *cs = NULL;
    char *tint = NULL, *tterm = NULL;
    if (!zsh_fork_read_str(hPipe, &cwd) ||
        !zsh_fork_read_str(hPipe, &oldpwd) ||
        !zsh_fork_read_str(hPipe, &pfmt) ||
        !zsh_fork_read_str(hPipe, &cu) ||
        !zsh_fork_read_str(hPipe, &ch) ||
        !zsh_fork_read_str(hPipe, &cc) ||
        !zsh_fork_read_str(hPipe, &cs) ||
        !zsh_fork_read_str(hPipe, &tint) ||
        !zsh_fork_read_str(hPipe, &tterm)) {
        free(cwd); free(oldpwd); free(pfmt); free(cu); free(ch); free(cc); free(cs); free(tint); free(tterm);
        CloseHandle(hPipe);
        return 1;
    }
    if (cwd && *cwd) {
        SetCurrentDirectoryA(cwd);
        strncpy(shell->cwd, cwd, sizeof(shell->cwd) - 1);
    }
    if (oldpwd) strncpy(shell->oldpwd, oldpwd, sizeof(shell->oldpwd) - 1);
    if (pfmt) strncpy(shell->prompt_format, pfmt, sizeof(shell->prompt_format) - 1);
    if (cu) strncpy(shell->color_user, cu, sizeof(shell->color_user) - 1);
    if (ch) strncpy(shell->color_host, ch, sizeof(shell->color_host) - 1);
    if (cc) strncpy(shell->color_cwd, cc, sizeof(shell->color_cwd) - 1);
    if (cs) strncpy(shell->color_symbol, cs, sizeof(shell->color_symbol) - 1);
    shell->trap_int = tint;
    shell->trap_term = tterm;
    free(cwd); free(oldpwd); free(pfmt); free(cu); free(ch); free(cc); free(cs);

    uint32_t ds_cnt = 0;
    if (!zsh_pipe_read_all(hPipe, &ds_cnt, sizeof(ds_cnt)) || ds_cnt > NTZSH_DIRSTACK_CAP) {
        CloseHandle(hPipe); return 1;
    }
    shell->dirstack_count = (int)ds_cnt;
    for (uint32_t i = 0; i < ds_cnt; i++) {
        char *ds = NULL;
        if (!zsh_fork_read_str(hPipe, &ds)) { CloseHandle(hPipe); return 1; }
        if (ds) {
            strncpy(shell->dirstack[i], ds, MAX_PATH - 1);
            shell->dirstack[i][MAX_PATH - 1] = '\0';
        }
        free(ds);
    }

    uint32_t s_argc = 0;
    if (!zsh_pipe_read_all(hPipe, &s_argc, sizeof(s_argc)) || s_argc > NTZSH_MAX_ARGS) {
        goto fail;
    }
    if (s_argc > 0) {
        shell->script_argv = (char **)calloc(s_argc, sizeof(char *));
        if (!shell->script_argv) goto fail;
        shell->script_argc = (int)s_argc;
        for (uint32_t i = 0; i < s_argc; i++) {
            if (!zsh_fork_read_str(hPipe, &shell->script_argv[i])) goto fail;
        }
    }

    uint32_t alias_cnt = 0;
    if (!zsh_pipe_read_all(hPipe, &alias_cnt, sizeof(alias_cnt)) || alias_cnt > 65536u) {
        goto fail;
    }
    for (uint32_t i = 0; i < alias_cnt; i++) {
        char *aname = NULL, *arep = NULL;
        if (!zsh_fork_read_str(hPipe, &aname) || !zsh_fork_read_str(hPipe, &arep)) {
            free(aname); free(arep); goto fail;
        }
        if (aname && arep && shell->alias_mgr) {
            shell->alias_mgr->vptr->set(shell->alias_mgr, aname, arep);
        }
        free(aname);
        free(arep);
    }

    uint32_t assoc_cnt = 0;
    if (!zsh_pipe_read_all(hPipe, &assoc_cnt, sizeof(assoc_cnt)) || assoc_cnt > 65536u) {
        goto fail;
    }
    for (uint32_t i = 0; i < assoc_cnt; i++) {
        char *aname = NULL, *akey = NULL, *aval = NULL;
        if (!zsh_fork_read_str(hPipe, &aname) ||
            !zsh_fork_read_str(hPipe, &akey) ||
            !zsh_fork_read_str(hPipe, &aval)) {
            free(aname); free(akey); free(aval); goto fail;
        }
        if (aname) {
            shell_assoc_declare(shell, aname);
            if (akey && *akey) {
                shell_assoc_set(shell, aname, akey, aval ? aval : "");
            }
        }
        free(aname); free(akey); free(aval);
    }

    uint32_t arr_cnt = 0;
    if (!zsh_pipe_read_all(hPipe, &arr_cnt, sizeof(arr_cnt)) || arr_cnt > 65536u) {
        goto fail;
    }
    for (uint32_t i = 0; i < arr_cnt; i++) {
        char *arr_name = NULL;
        uint8_t uniq = 0;
        uint32_t icnt = 0;
        if (!zsh_fork_read_str(hPipe, &arr_name) ||
            !zsh_pipe_read_all(hPipe, &uniq, sizeof(uniq)) ||
            !zsh_pipe_read_all(hPipe, &icnt, sizeof(icnt)) || icnt > 65536u) {
            free(arr_name); goto fail;
        }
        char **items = icnt > 0 ? (char **)calloc(icnt, sizeof(char *)) : NULL;
        if (icnt > 0 && !items) { free(arr_name); goto fail; }
        for (uint32_t j = 0; j < icnt; j++) {
            if (!zsh_fork_read_str(hPipe, &items[j])) {
                for (uint32_t k = 0; k < j; k++) free(items[k]);
                free(items); free(arr_name); goto fail;
            }
        }
        if (arr_name) zsh_array_set(shell, arr_name, (int)icnt, items, uniq != 0);
        for (uint32_t j = 0; j < icnt; j++) free(items[j]);
        free(items);
        free(arr_name);
    }

    uint32_t fn_cnt = 0;
    if (!zsh_pipe_read_all(hPipe, &fn_cnt, sizeof(fn_cnt)) || fn_cnt > 65536u) {
        goto fail;
    }
    for (uint32_t i = 0; i < fn_cnt; i++) {
        char *fname = NULL;
        ASTNode *fbody = NULL;
        if (!zsh_fork_read_str(hPipe, &fname) || !zsh_fork_read_ast(hPipe, &fbody)) {
            free(fname); ast_destroy(fbody); goto fail;
        }
        if (fname && fbody) {
            func_table_set(shell, fname, fbody);
        } else {
            ast_destroy(fbody);
        }
        free(fname);
    }

    uint32_t auto_cnt = 0;
    if (!zsh_pipe_read_all(hPipe, &auto_cnt, sizeof(auto_cnt)) || auto_cnt > 65536u) {
        goto fail;
    }
    for (uint32_t i = 0; i < auto_cnt; i++) {
        char *aname = NULL;
        uint8_t ks = 0;
        if (!zsh_fork_read_str(hPipe, &aname) ||
            !zsh_pipe_read_all(hPipe, &ks, sizeof(ks))) {
            free(aname); goto fail;
        }
        if (aname) {
            AutoloadEntry *entry = (AutoloadEntry *)calloc(1, sizeof(AutoloadEntry));
            if (entry) {
                entry->name = _strdup(aname);
                entry->ksh_style = (ks != 0);
                entry->next = shell->autoloads;
                shell->autoloads = entry;
            }
        }
        free(aname);
    }

    char *command = NULL;
    if (!zsh_fork_read_str(hPipe, &command)) goto fail;
    CloseHandle(hPipe);

    int status = command ? shell->vptr->execute_line(shell, command) : 0;
    free(command);
    if (shell->script_argv) {
        for (int i = 0; i < shell->script_argc; i++) free(shell->script_argv[i]);
        free(shell->script_argv);
        shell->script_argv = NULL;
        shell->script_argc = 0;
    }
    return status;

fail:
    CloseHandle(hPipe);
    if (shell->script_argv) {
        for (int i = 0; i < shell->script_argc; i++) free(shell->script_argv[i]);
        free(shell->script_argv);
        shell->script_argv = NULL;
        shell->script_argc = 0;
    }
    return 1;
}

static bool zsh_fork_append_word(char *buf, size_t cap, const char *word) {
    if (!buf || !word || cap == 0) return false;
    size_t orig = strlen(buf);
    size_t used = orig;
    bool plain = (*word != '\0');
    for (const char *p = word; *p && plain; p++) {
        if (!(isalnum((unsigned char)*p) || strchr("_-./:=+,@%", *p))) plain = false;
    }
    if (used && used + 1 < cap) buf[used++] = ' ';
    else if (used) return false;
    if (plain) {
        size_t wl = strlen(word);
        if (used + wl >= cap) { buf[orig] = '\0'; return false; }
        memcpy(buf + used, word, wl + 1);
        return true;
    }
    if (used + 1 >= cap) { buf[orig] = '\0'; return false; }
    buf[used++] = '\'';
    for (const char *p = word; *p; p++) {
        if (*p == '\'') {
            if (used + 4 >= cap) { buf[orig] = '\0'; return false; }
            memcpy(buf + used, "'\\''", 4);
            used += 4;
        } else {
            if (used + 1 >= cap) { buf[orig] = '\0'; return false; }
            buf[used++] = *p;
        }
    }
    if (used + 2 > cap) { buf[orig] = '\0'; return false; }
    buf[used++] = '\'';
    buf[used] = '\0';
    return true;
}

int builtin_fork(Shell *self, int argc, char **argv) {
    if (!self) return 1;
    bool background = false;
    bool script_mode = false;
    int argi = 1;

    while (argi < argc && argv[argi] && argv[argi][0] == '-') {
        const char *opt = argv[argi];
        if (strcmp(opt, "--") == 0) {
            argi++;
            break;
        }
        if (strcmp(opt, "-h") == 0 || strcmp(opt, "--help") == 0) {
            printf("Usage: fork [-b] [-c script | command [args...]]\n");
            printf("  -b    Run forked child in background (sets $!)\n");
            printf("  -c    Execute single script string in forked child\n");
            return 0;
        }
        bool matched = false;
        for (const char *p = opt + 1; *p; p++) {
            if (*p == 'b') { background = true; matched = true; }
            else if (*p == 'c') { script_mode = true; matched = true; }
            else {
                fprintf(stderr, "fork: unknown option: -%c\n", *p);
                return 1;
            }
        }
        if (!matched) break;
        argi++;
        if (script_mode) break;
    }

    if (argi >= argc) {
        fprintf(stderr, "Usage: fork [-b] [-c script | command [args...]]\n");
        return 1;
    }

    const char *cmd_str = NULL;
    char *built_cmd = NULL;
    if (script_mode) {
        cmd_str = argv[argi];
    } else {
        size_t cap = 256;
        for (int i = argi; i < argc; i++) {
            if (argv[i]) cap += strlen(argv[i]) * 2 + 8;
        }
        built_cmd = (char *)calloc(cap, 1);
        if (!built_cmd) return 1;
        for (int i = argi; i < argc; i++) {
            if (!zsh_fork_append_word(built_cmd, cap, argv[i] ? argv[i] : "")) {
                free(built_cmd);
                fprintf(stderr, "fork: command too long\n");
                return 1;
            }
        }
        cmd_str = built_cmd;
    }

    int child_exit = 0;
    DWORD child_pid = 0;
    bool ok = shell_fork_spawn(self, cmd_str, background, &child_exit, &child_pid);
    free(built_cmd);
    if (!ok) {
        fprintf(stderr, "fork: failed to spawn child shell\n");
        return 1;
    }
    return background ? 0 : child_exit;
}

int shell_execute_pipeline_bg(Shell *self, char *cmd_slice, bool is_bg) {
    trim_whitespace(cmd_slice);
    if (*cmd_slice == '\0' || *cmd_slice == '#') return 0;

    if (!is_bg) {
        return shell_execute_pipeline(self, cmd_slice);
    }

    if (!shell_fork_spawn(self, cmd_slice, true, NULL, NULL)) {
        fprintf(stderr, "ntzsh: failed to spawn background job\n");
        self->last_exit_code = 1;
        return 1;
    }
    return 0;
}

/* Core builtins implemented in src/core/shell_builtins.c */


/* Help builtin implemented in src/core/shell_help.c */


/* ========================================================================= */
/*                          10. SHELL INITIALIZATION                         */
/* ========================================================================= */

static void load_ini_config(Shell *self, const char *ini_path) {
    FILE *fp = fopen(ini_path, "r");
    if (!fp) {
        fp = fopen(ini_path, "w");
        if (fp) {
            fprintf(fp, "# ntzsh configuration file: zsh.ini\n\n");
            fprintf(fp, "[Prompt]\n");
            fprintf(fp, "format=%%n@%%m %%~ %%#\n");
            fprintf(fp, "user_color=130;170;255\n");
            fprintf(fp, "host_color=255;203;107\n");
            fprintf(fp, "cwd_color=199;146;234\n");
            fprintf(fp, "symbol_color=195;232;141\n\n");
            fprintf(fp, "[Aliases]\n");
            fprintf(fp, "ll=dir /w\n");
            fprintf(fp, "la=dir /a\n");
            fprintf(fp, "gs=git status\n");
            fprintf(fp, "gp=git push\n");
            fprintf(fp, "gl=git log --oneline\n\n");
            fprintf(fp, "[Options]\n");
            fprintf(fp, "autocd=on\n");
            fprintf(fp, "correct=on\n");
            fprintf(fp, "psox=off\n");
            fclose(fp);
        }
        fp = fopen(ini_path, "r");
        if (!fp) return;
    }

    char line[NTZSH_MAX_INPUT];
    int section = 0; /* 1: Prompt, 2: Aliases, 3: Options */

    while (fgets(line, sizeof(line), fp)) {
        trim_whitespace(line);
        if (line[0] == '\0' || line[0] == '#' || line[0] == ';') continue;

        if (line[0] == '[' && line[strlen(line) - 1] == ']') {
            line[strlen(line) - 1] = '\0';
            const char *sec_name = line + 1;
            if (_stricmp(sec_name, "Prompt") == 0) section = 1;
            else if (_stricmp(sec_name, "Aliases") == 0) section = 2;
            else if (_stricmp(sec_name, "Options") == 0) section = 3;
            else section = 0;
            continue;
        }

        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        char *key = line;
        char *val = eq + 1;
        trim_whitespace(key);
        trim_whitespace(val);
        strip_surrounding_quotes(val);

        if (section == 1) {
            if (_stricmp(key, "format") == 0) strncpy(self->prompt_format, val, sizeof(self->prompt_format) - 1);
            else if (_stricmp(key, "user_color") == 0) strncpy(self->color_user, val, sizeof(self->color_user) - 1);
            else if (_stricmp(key, "host_color") == 0) strncpy(self->color_host, val, sizeof(self->color_host) - 1);
            else if (_stricmp(key, "cwd_color") == 0) strncpy(self->color_cwd, val, sizeof(self->color_cwd) - 1);
            else if (_stricmp(key, "symbol_color") == 0) strncpy(self->color_symbol, val, sizeof(self->color_symbol) - 1);
        } else if (section == 2) {
            self->alias_mgr->vptr->set(self->alias_mgr, key, val);
        } else if (section == 3) {
            bool is_on = (_stricmp(val, "on") == 0 || _stricmp(val, "true") == 0 || strcmp(val, "1") == 0);
            if (option_matches(key, "autocd")) self->opt_autocd = is_on;
            else if (option_matches(key, "correct")) self->opt_correct = is_on;
            else if (option_matches(key, "psox") || option_matches(key, "posix")) self->opt_posix = is_on;
        }
    }
    fclose(fp);
}

static int shell_execute_line_impl(Shell *self, const char *raw_line) {
    if (!raw_line) return 0;

    ULONGLONG t_start = GetTickCount64();

    char line_copy[NTZSH_MAX_INPUT];
    strncpy(line_copy, raw_line, sizeof(line_copy) - 1);
    line_copy[sizeof(line_copy) - 1] = '\0';
    trim_whitespace(line_copy);

    if (strlen(line_copy) == 0 || line_copy[0] == '#') return 0;

    char title_buf[MAX_PATH];
    if (!self->zle_hook_active && !self->zle_active) {
        self->history_mgr->vptr->add(self->history_mgr, line_copy);

        snprintf(title_buf, sizeof(title_buf), "ntzsh: %s", line_copy);
        SetConsoleTitleA(title_buf);
    }

    static const char *compound_words[] = {
        "if", "for", "while", "until", "function", NULL
    };
    bool compound = false;
    bool scan_single = false;
    bool scan_double = false;
    for (const char *scan = line_copy; *scan; scan++) {
        if (*scan == '\\' && !scan_single && scan[1]) {
            scan++;
            continue;
        }
        if (*scan == '\'' && !scan_double) {
            scan_single = !scan_single;
            continue;
        }
        if (*scan == '"' && !scan_single) {
            scan_double = !scan_double;
            continue;
        }
        if (scan_single || scan_double) continue;
        if (*scan == '\n' || (scan[0] == '(' && scan[1] == ')' &&
            (scan == line_copy || scan[-1] != '=') && strchr(scan + 2, '{') != NULL)) {
            compound = true;
            break;
        }
        bool token_start = scan == line_copy || isspace((unsigned char)scan[-1]) ||
                           scan[-1] == ';' || scan[-1] == '&' || scan[-1] == '|';
        if (token_start) {
            for (int i = 0; compound_words[i]; i++) {
                size_t word_len = strlen(compound_words[i]);
                if (strncmp(scan, compound_words[i], word_len) == 0 &&
                    (scan[word_len] == ' ' || scan[word_len] == '\t')) {
                    compound = true;
                    break;
                }
            }
        }
        if (!compound && scan[0] == '(' && scan[1] == '(' &&
            (scan == line_copy || scan[-1] != '$')) {
            compound = true;
        }
        if (compound) break;
    }

    /* Check for compound/scripting constructs outside quoted argument data. */
    if (compound) {
        int res = ast_execute_script(self, line_copy);
        flush_procsub_out(self);
    self->last_cmd_duration_ms = GetTickCount64() - t_start;
        return res;
    }

    /* Split line by semicolons (outside quotes) */
    char cmd_slice[NTZSH_MAX_INPUT];
    char *out_p = cmd_slice;
    char *out_end = cmd_slice + sizeof(cmd_slice) - 1;
    const char *p = line_copy;
    bool in_single = false;
    bool in_double = false;
    int paren_depth = 0;
    int last_ret = 0;
    int pending_logic = 0; /* 0: unconditional, 1: &&, 2: || */

    while (*p && out_p < out_end) {
        if (*p == '\\' && *(p + 1) && !in_single) {
            if (out_p + 2 <= out_end) { *out_p++ = *p++; *out_p++ = *p++; }
            else break;
        } else if (*p == '\'' && !in_double) {
            in_single = !in_single;
            *out_p++ = *p++;
        } else if (*p == '"' && !in_single) {
            in_double = !in_double;
            *out_p++ = *p++;
        } else if (*p == '(' && !in_single && !in_double) {
            paren_depth++;
            *out_p++ = *p++;
        } else if (*p == ')' && !in_single && !in_double && paren_depth > 0) {
            paren_depth--;
            *out_p++ = *p++;
        } else if (*p == '&' && *(p + 1) == '&' && !in_single && !in_double && paren_depth == 0) {
            *out_p = '\0';
            p += 2;
            if ((pending_logic == 0) || (pending_logic == 1 && last_ret == 0) || (pending_logic == 2 && last_ret != 0)) {
                last_ret = shell_execute_pipeline(self, cmd_slice);
            }
            out_p = cmd_slice;
            pending_logic = 1;
            if (!self->running) {
                flush_procsub_out(self);
    self->last_cmd_duration_ms = GetTickCount64() - t_start;
                return last_ret;
            }
        } else if (*p == '|' && *(p + 1) == '|' && !in_single && !in_double && paren_depth == 0) {
            *out_p = '\0';
            p += 2;
            if ((pending_logic == 0) || (pending_logic == 1 && last_ret == 0) || (pending_logic == 2 && last_ret != 0)) {
                last_ret = shell_execute_pipeline(self, cmd_slice);
            }
            out_p = cmd_slice;
            pending_logic = 2;
            if (!self->running) {
                flush_procsub_out(self);
    self->last_cmd_duration_ms = GetTickCount64() - t_start;
                return last_ret;
            }
        } else if (*p == ';' && !in_single && !in_double && paren_depth == 0) {
            *out_p = '\0';
            p++;
            if ((pending_logic == 0) || (pending_logic == 1 && last_ret == 0) || (pending_logic == 2 && last_ret != 0)) {
                last_ret = shell_execute_pipeline(self, cmd_slice);
                shell_check_pending_traps(self);
                if (last_ret != 0) shell_fire_err_trap(self, last_ret);
            }
            out_p = cmd_slice;
            pending_logic = 0;
            if (!self->running || (self->opt_errexit && !self->suppress_errexit && last_ret != 0)) {
                flush_procsub_out(self);
    self->last_cmd_duration_ms = GetTickCount64() - t_start;
                return last_ret;
            }
        } else if (*p == '&' && *(p + 1) != '&' && *(p + 1) != '>' &&
                   (p == line_copy || (*(p - 1) != '&' && *(p - 1) != '>' && *(p - 1) != '<')) &&
                   !in_single && !in_double && paren_depth == 0) {
            *out_p = '\0';
            p++;
            if ((pending_logic == 0) || (pending_logic == 1 && last_ret == 0) || (pending_logic == 2 && last_ret != 0)) {
                last_ret = shell_execute_pipeline_bg(self, cmd_slice, true);
            }
            out_p = cmd_slice;
            pending_logic = 0;
            if (!self->running) {
                flush_procsub_out(self);
    self->last_cmd_duration_ms = GetTickCount64() - t_start;
                return last_ret;
            }
        } else {
            *out_p++ = *p++;
        }
    }

    *out_p = '\0';
    if (cmd_slice[0] != '\0') {
        if ((pending_logic == 0) || (pending_logic == 1 && last_ret == 0) || (pending_logic == 2 && last_ret != 0)) {
            last_ret = shell_execute_pipeline(self, cmd_slice);
            shell_check_pending_traps(self);
            if (last_ret != 0 && pending_logic == 0) shell_fire_err_trap(self, last_ret);
        }
    }

    flush_procsub_out(self);
    self->last_cmd_duration_ms = GetTickCount64() - t_start;

    snprintf(title_buf, sizeof(title_buf), "ntzsh: %s", self->cwd);
    SetConsoleTitleA(title_buf);

    return last_ret;
}

static void shell_init_impl(Shell *self) {
    GetCurrentDirectoryA(MAX_PATH, self->cwd);
    strncpy(self->oldpwd, self->cwd, sizeof(self->oldpwd) - 1);
    strncpy(self->prompt_format, "%n@%m %~ %#", sizeof(self->prompt_format) - 1);
    strcpy(self->color_user, "130;170;255");
    strcpy(self->color_host, "255;203;107");
    strcpy(self->color_cwd, "199;146;234");
    strcpy(self->color_symbol, "195;232;141");
    self->running = true;
    self->opt_autocd = false;
    self->opt_autopair = true;
    self->opt_correct = true;
    self->opt_posix = false;
    self->opt_transient = false;
    self->prompt_twoline = false;
    self->keymap_vi = false;
    self->vi_insert_mode = true;
    self->last_cmd_duration_ms = 0;
    self->dirstack_count = 0;
    self->keybinding_count = 0;
    self->undo_count = 0;
    self->undo_idx = 0;
    self->last_exit_code = 0;
    self->opt_correct = true;
    self->opt_posix = false;
    self->last_exit_code = 0;
    self->exit_code = 0;
    self->script_argc = 0;
    self->script_argv = NULL;
    self->call_stack = NULL;
    self->func_table = NULL;
    self->is_returning = false;
    self->return_code = 0;
    self->is_breaking = false;
    self->is_continuing = false;
    self->start_tick = GetTickCount();
    self->optind = 1;
    self->optpos = 1;
    self->current_lineno = 1;
    SetEnvironmentVariableA("OPTIND", "1");

    SetEnvironmentVariableA("PWD", self->cwd);
    SetEnvironmentVariableA("OLDPWD", self->oldpwd);

    /* 1. Load zsh.ini config (or create default) */
    char ini_path[MAX_PATH];
    path_get_config("zsh.ini", ini_path, sizeof(ini_path));
    load_ini_config(self, ini_path);

    /* Apply adaptive dark/light terminal palette unless user customized colors */
    self->prompt_light_bg = shell_detect_light_background();
    shell_apply_adaptive_palette(self, false);

    /* 2. Load timestamped zsh.history */
    char hist_path[MAX_PATH];
    path_get_config("zsh.history", hist_path, sizeof(hist_path));
    self->history_mgr->vptr->load(self->history_mgr, hist_path);

    /* 3. Register built-in cloud/CLI tab completions */
    azure_register_completions(self);
}

static void shell_run_impl(Shell *self) {
    char input_line[NTZSH_MAX_INPUT];
    bool interactive = _isatty(_fileno(stdin)) != 0;
    self->is_interactive = interactive;
    if (interactive) SetConsoleCtrlHandler(ntzsh_console_ctrl_handler, TRUE);

    while (self->running) {
        shell_check_pending_traps(self);
        if (interactive) {
            if (!readline_interactive(self, input_line, sizeof(input_line))) break;
            self->vptr->execute_line(self, input_line);
        } else {
            if (!fgets(input_line, sizeof(input_line), stdin)) break;
            self->vptr->execute_line(self, input_line);
        }
    }
}

bool shell_set_compdef(Shell *self, const char *cmd, const char *words) {
    if (!self || !cmd || !words) return false;
    for (int i = 0; i < self->compdef_count; i++) {
        if (_stricmp(self->compdefs[i].cmd, cmd) == 0) {
            strncpy(self->compdefs[i].words, words, sizeof(self->compdefs[i].words) - 1);
            self->compdefs[i].words[sizeof(self->compdefs[i].words) - 1] = '\0';
            return true;
        }
    }
    if (self->compdef_count == self->compdef_cap) {
        int new_cap = self->compdef_cap ? self->compdef_cap * 2 : 16;
        CustomCompletion *grown = (CustomCompletion *)realloc(
            self->compdefs, (size_t)new_cap * sizeof(CustomCompletion));
        if (!grown) return false;
        self->compdefs = grown;
        self->compdef_cap = new_cap;
    }
    CustomCompletion *slot = &self->compdefs[self->compdef_count++];
    memset(slot, 0, sizeof(*slot));
    strncpy(slot->cmd, cmd, sizeof(slot->cmd) - 1);
    strncpy(slot->words, words, sizeof(slot->words) - 1);
    return true;
}

static void shell_destroy_impl(Shell *self) {
    if (!self) return;
    if (self->trap_exit) {
        char *texit = self->trap_exit;
        self->trap_exit = NULL;
        self->vptr->execute_line(self, texit);
        free(texit);
    }
    if (self->trap_int) free(self->trap_int);
    if (self->trap_term) free(self->trap_term);
    if (self->trap_hup) free(self->trap_hup);
    if (self->trap_quit) free(self->trap_quit);
    if (self->trap_err) free(self->trap_err);
    if (self->trap_usr1) free(self->trap_usr1);
    if (self->trap_usr2) free(self->trap_usr2);
    if (self->trap_alrm) free(self->trap_alrm);
    if (self->trap_chld) free(self->trap_chld);
    free(self->argv0);
    if (self->script_argv_owned && self->script_argv) {
        for (int i = 0; i < self->script_argc; i++) free(self->script_argv[i]);
        free(self->script_argv);
    }
    shell_vars_destroy(self);
    zmodload_cleanup_all(self);
    if (self->reg_mgr) self->reg_mgr->vptr->destroy(self->reg_mgr);
    if (self->alias_mgr) self->alias_mgr->vptr->destroy(self->alias_mgr);
    if (self->history_mgr) self->history_mgr->vptr->destroy(self->history_mgr);
    if (self->job_mgr) job_mgr_destroy(self->job_mgr);
    func_table_destroy(self);
    shell_assoc_destroy(self);
    zsh_omz_destroy(self);
    free(self->keybindings);
    free(self->compdefs);
    for (int i = 0; i < self->procsub_out_count; i++) {
        if (self->procsub_out_files[i]) DeleteFileA(self->procsub_out_files[i]);
        free(self->procsub_out_files[i]);
        free(self->procsub_out_cmds[i]);
    }
    self->procsub_out_count = 0;
    while (self->call_stack) call_frame_pop(self);
    free(self);
}

static const IShell g_shell_vtable = {
    .destroy = shell_destroy_impl,
    .init = shell_init_impl,
    .run = shell_run_impl,
    .execute_line = shell_execute_line_impl,
    .render_prompt = shell_render_prompt_impl
};

Shell *Shell_Create(void) {
    Shell *obj = (Shell *)calloc(1, sizeof(Shell));
    if (!obj) return NULL;
    obj->vptr = &g_shell_vtable;
    obj->reg_mgr = RegistryManager_Create();
    obj->alias_mgr = AliasManager_Create();
    obj->history_mgr = HistoryManager_Create();
    obj->job_mgr = job_mgr_create();
    obj->loaded_modules = NULL;
    obj->call_stack = NULL;
    obj->func_table = NULL;
    obj->trap_exit = NULL;
    obj->trap_int = NULL;
    obj->trap_term = NULL;
    obj->umask_val = 0022;
    obj->compdef_count = 0;
    setlocale(LC_ALL, "");
    setlocale(LC_NUMERIC, "C");
    return obj;
}

/* ========================================================================= */
/*                                11. MAIN                                   */
/* ========================================================================= */

static void shell_create_default_rc(const char *rc_path, const char *filename) {
    FILE *fp = fopen(rc_path, "w");
    if (!fp) return;
    if (strcmp(filename, ".zprofile") == 0) {
        fprintf(fp, "# ntzsh login profile (.zprofile)\n");
        fprintf(fp, "# Executed on login / interactive startup before .zshrc.\n");
        fprintf(fp, "# Use this file for environment variables and PATH setup.\n\n");
        fprintf(fp, "# Example:\n");
        fprintf(fp, "# export EDITOR=notepad\n");
        fprintf(fp, "# export PATH=\"$HOME/bin:$PATH\"\n");
    } else if (strcmp(filename, ".zshrc") == 0) {
        fprintf(fp, "# ntzsh interactive configuration (.zshrc)\n");
        fprintf(fp, "# Executed for interactive shells after zsh.ini and .zprofile.\n");
        fprintf(fp, "# Use this file for functions, shell options, keybindings, and prompt tweaks.\n\n");
        fprintf(fp, "# Examples:\n");
        fprintf(fp, "# setopt autocd\n");
        fprintf(fp, "# alias ll='ls -la'\n");
        fprintf(fp, "# bindkey -e\n");
    }
    fclose(fp);
}

static void shell_source_startup_rc(Shell *self, const char *filename, bool create_if_missing) {
    char rc_path[MAX_PATH] = {0};
    char zdotdir[MAX_PATH] = {0};
    DWORD zn = GetEnvironmentVariableA("ZDOTDIR", zdotdir, sizeof(zdotdir));
    if (zn > 0 && zn < sizeof(zdotdir)) {
        char zdotdir_win[MAX_PATH];
        path_to_win32(zdotdir, zdotdir_win, sizeof(zdotdir_win));
        size_t len = strlen(zdotdir_win);
        if (len > 0 && (zdotdir_win[len - 1] == '\\' || zdotdir_win[len - 1] == '/')) {
            zdotdir_win[len - 1] = '\0';
        }
        snprintf(rc_path, sizeof(rc_path), "%s\\%s", zdotdir_win, filename);
    } else {
        path_get_config(filename, rc_path, sizeof(rc_path));
    }

    DWORD attr = GetFileAttributesA(rc_path);
    if (attr == INVALID_FILE_ATTRIBUTES && create_if_missing) {
        shell_create_default_rc(rc_path, filename);
        attr = GetFileAttributesA(rc_path);
    }
    if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
        char *src_args[3] = { "source", rc_path, NULL };
        builtin_source(self, 2, src_args);
    }
}

int main(int argc, char **argv) {
    /* Internal: child shell spawned by shell_fork_spawn with serialized Shell state. */
    if (argc >= 3 && strcmp(argv[1], "--fork-pipe") == 0) {
        SetConsoleOutputCP(CP_UTF8);
        Shell *fork_shell = Shell_Create();
        if (!fork_shell) return 1;
        int fork_status = shell_run_fork_child(fork_shell, argv[2]);
        fflush(stdout);
        fflush(stderr);
        fork_shell->vptr->destroy(fork_shell);
        return fork_status;
    }

    /* Internal: elevated worker spawned by doas for inline UAC execution. */
    if (argc >= 3 && strcmp(argv[1], "--doas-worker") == 0) {
        return doas_run_worker(argv[2]);
    }

    /* Check for --version and --help */
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--version") == 0 || strcmp(argv[i], "-v") == 0) {
            printf("zsh " NTZSH_VERSION " (x86_64-pc-windows-msvc) - ntzsh\n");
            printf("%s\n", NTZSH_COPYRIGHT);
            return 0;
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            printf("Usage: zsh [options] [script-file] [args...]\n\n"
                   "Native Z-Shell for Windows (x86_64).\n\n"
                   "Options:\n"
                   "  -c string       Execute specified command string and exit\n"
                   "  -l, --login     Run as a login shell (sources .zprofile, .zlogin, .zlogout)\n"
                   "  -i, --interactive Run as an interactive shell (sources .zshrc)\n"
                   "  -f, --no-rcs    Do not source .zprofile, .zshrc, .zlogin, or .zlogout\n"
                   "  --self-test     Run internal regression self-test suite\n"
                   "  --posix, --psox Enable strict POSIX compatibility mode\n"
                   "  --terminal, --wt Relaunch inside Windows Terminal (wt.exe)\n"
                   "  -v, --version   Display version and copyright information\n"
                   "  -h, --help      Display this help message and exit\n");
            return 0;
        }
    }

    /* Enable Virtual Terminal (ANSI Escape Codes) */
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut != INVALID_HANDLE_VALUE) {
        DWORD dwMode = 0;
        if (GetConsoleMode(hOut, &dwMode)) {
            SetConsoleMode(hOut, dwMode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
        }
    }
    SetConsoleOutputCP(CP_UTF8);
    if (_isatty(_fileno(stdout))) {
        setvbuf(stdout, NULL, _IONBF, 0);
    }

    Shell *shell = Shell_Create();
    if (!shell) {
        fprintf(stderr, "ntzsh: fatal error initializing shell\n");
        return 1;
    }
    shell->vptr->init(shell);

    /* Process CLI switches */
    int script_idx = 0;
    const char *command_str = NULL;
    bool opt_login = false;
    bool opt_no_rcs = false;
    bool opt_interactive = false;
    bool do_self_test = false;
    bool do_wt = false;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--self-test") == 0 || strcmp(argv[i], "--selftest") == 0) {
            do_self_test = true;
        } else if (strcmp(argv[i], "--wt") == 0 || strcmp(argv[i], "--terminal") == 0) {
            do_wt = true;
        } else if (strcmp(argv[i], "--posix") == 0 || strcmp(argv[i], "--psox") == 0) {
            shell->opt_posix = true;
        } else if (strcmp(argv[i], "-l") == 0 || strcmp(argv[i], "--login") == 0) {
            opt_login = true;
        } else if (strcmp(argv[i], "-f") == 0 || strcmp(argv[i], "--no-rcs") == 0) {
            opt_no_rcs = true;
        } else if (strcmp(argv[i], "-i") == 0 || strcmp(argv[i], "--interactive") == 0) {
            opt_interactive = true;
        } else if (strcmp(argv[i], "-c") == 0 && i + 1 < argc) {
            command_str = argv[++i];
        } else if (argv[i][0] == '-' && argv[i][1] != '-' && argv[i][1] != '\0') {
            /* Support combined short flags such as -li, -lf, -fi */
            bool valid_combo = true;
            for (const char *p = argv[i] + 1; *p; p++) {
                if (*p != 'l' && *p != 'f' && *p != 'i') {
                    valid_combo = false;
                    break;
                }
            }
            if (valid_combo) {
                for (const char *p = argv[i] + 1; *p; p++) {
                    if (*p == 'l') opt_login = true;
                    else if (*p == 'f') opt_no_rcs = true;
                    else if (*p == 'i') opt_interactive = true;
                }
            }
        } else if (argv[i][0] != '-') {
            script_idx = i;
            break;
        }
    }

    if (do_self_test) {
        int ret = run_self_tests(shell);
        shell->vptr->destroy(shell);
        return ret;
    }

    if (do_wt) {
        /* Re-launch within Windows Terminal */
        char self_exe[MAX_PATH];
        if (GetModuleFileNameA(NULL, self_exe, sizeof(self_exe)) == 0) {
            strcpy(self_exe, "zsh.exe");
        }
        char current_dir[MAX_PATH] = {0};
        DWORD cdn = GetCurrentDirectoryA(sizeof(current_dir), current_dir);
        if (cdn == 0 || cdn >= sizeof(current_dir)) {
            strcpy(current_dir, ".");
        }
        char wt_args[MAX_PATH * 2 + 32];
        snprintf(wt_args, sizeof(wt_args), "-d \"%s\" \"%s\"", current_dir, self_exe);
        HINSTANCE hInst = ShellExecuteA(NULL, "open", "wt.exe", wt_args, NULL, SW_SHOWNORMAL);
        if ((INT_PTR)hInst > 32) {
            shell->vptr->destroy(shell);
            return 0;
        } else {
            fprintf(stderr, "ntzsh: cannot launch Windows Terminal (wt.exe not found)\n");
        }
    }

    /* Source startup files (.zprofile / .zshrc / .zlogin) from %USERPROFILE% (or $ZDOTDIR) */
    bool tty_in = (_isatty(_fileno(stdin)) != 0);
    bool interactive_launch = (!command_str && script_idx == 0 && tty_in);
    bool is_interactive = opt_interactive || interactive_launch;
    bool is_login = opt_login || interactive_launch;
    if (!opt_no_rcs) {
        if (shell->opt_posix && is_interactive) {
            char env_raw[MAX_PATH] = {0};
            bool env_set = false;
            const char *ev = shell_var_get_scalar(shell, "ENV", env_raw, sizeof(env_raw), &env_set);
            if (env_set && ev && *ev) {
                char env_exp[MAX_PATH] = {0};
                shell_expand_variables(shell, ev, env_exp, sizeof(env_exp));
                char *src_argv[2] = { ".", env_exp };
                builtin_source(shell, 2, src_argv);
            }
        }
        if (is_login) {
            shell_source_startup_rc(shell, ".zprofile", interactive_launch);
        }
        if (is_interactive) {
            shell_source_startup_rc(shell, ".zshrc", interactive_launch);
        }
        if (is_login) {
            shell_source_startup_rc(shell, ".zlogin", false);
        }
    }

    int final_exit_code = 0;

    /* Execute -c string if specified */
    if (command_str) {
        final_exit_code = shell->vptr->execute_line(shell, command_str);
    } else if (script_idx > 0 && script_idx < argc) {
        if (has_batch_ext(argv[script_idx])) {
            final_exit_code = batch_engine_execute_file(shell, argv[script_idx], argc - script_idx - 1, argv + script_idx + 1);
        } else {
            /* Execute script file if passed as argument */
            char *src_args[NTZSH_MAX_ARGS];
            int s_argc = 0;
            src_args[s_argc++] = "source";
            for (int i = script_idx; i < argc && s_argc < NTZSH_MAX_ARGS - 1; i++) {
                src_args[s_argc++] = argv[i];
            }
            src_args[s_argc] = NULL;
            final_exit_code = builtin_source(shell, s_argc, src_args);
        }
    } else {
        if (is_interactive && _isatty(_fileno(stdout))) {
            /* Enable Bracketed Paste Mode only for interactive TTY sessions */
            printf("\x1b[?2004h");
            fflush(stdout);
        }
        shell->vptr->run(shell);
        final_exit_code = shell->exit_code;
    }

    if (!opt_no_rcs && is_login) {
        int saved_exit_code = final_exit_code;
        shell->running = true;
        shell_source_startup_rc(shell, ".zlogout", false);
        if (!shell->running) {
            final_exit_code = shell->exit_code;
        } else {
            final_exit_code = saved_exit_code;
        }
    }

    shell->vptr->destroy(shell);
    if (!command_str && script_idx == 0 && is_interactive && _isatty(_fileno(stdout))) {
        printf("\x1b[?2004l\x1b[0 q"); /* Disable bracketed paste & reset cursor */
        fflush(stdout);
    }
    return final_exit_code;
}
