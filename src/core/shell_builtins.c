/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "shell_builtins.h"
#include "prompt.h"
#include "zsh_omz.h"
#include "shell.h"
#include "shell_utils.h"
#include "zle.h"
#include "../path/path_utils.h"

#include <windows.h>
#include <conio.h>
#include <ctype.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <locale.h>

#define trim_whitespace shell_trim_whitespace
#define option_matches shell_option_matches

static void dirstack_push_dir(Shell *self, const char *dir) {
    if (!dir || !*dir) return;
    if (self->dirstack_count > 0 && strcmp(self->dirstack[0], dir) == 0) return;
    int shift_limit = (self->dirstack_count < NTZSH_DIRSTACK_CAP) ? self->dirstack_count : (NTZSH_DIRSTACK_CAP - 1);
    for (int i = shift_limit; i > 0; i--) {
        strncpy(self->dirstack[i], self->dirstack[i - 1], sizeof(self->dirstack[i]) - 1);
        self->dirstack[i][sizeof(self->dirstack[i]) - 1] = '\0';
    }
    strncpy(self->dirstack[0], dir, sizeof(self->dirstack[0]) - 1);
    self->dirstack[0][sizeof(self->dirstack[0]) - 1] = '\0';
    if (self->dirstack_count < NTZSH_DIRSTACK_CAP) self->dirstack_count++;
}

int builtin_dirs(Shell *self, int argc, char **argv) {
    bool verbose = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-v") == 0) verbose = true;
        else if (strcmp(argv[i], "-c") == 0) {
            self->dirstack_count = 0;
            return 0;
        }
    }
    if (verbose) {
        printf("0\t%s\n", self->cwd);
        for (int i = 0; i < self->dirstack_count; i++) {
            printf("%d\t%s\n", i + 1, self->dirstack[i]);
        }
    } else {
        printf("%s", self->cwd);
        for (int i = 0; i < self->dirstack_count; i++) {
            printf(" %s", self->dirstack[i]);
        }
        printf("\n");
    }
    return 0;
}

int builtin_pushd(Shell *self, int argc, char **argv) {
    char cur[MAX_PATH];
    GetCurrentDirectoryA(MAX_PATH, cur);
    if (argc < 2) {
        if (self->dirstack_count == 0) {
            fprintf(stderr, "pushd: no other directory\n");
            return 1;
        }
        char target[MAX_PATH];
        strncpy(target, self->dirstack[0], sizeof(target) - 1);
        target[sizeof(target) - 1] = '\0';
        char win32_t[MAX_PATH];
        path_to_win32(target, win32_t, sizeof(win32_t));
        if (SetCurrentDirectoryA(win32_t)) {
            strncpy(self->oldpwd, cur, sizeof(self->oldpwd) - 1);
            GetCurrentDirectoryA(MAX_PATH, self->cwd);
            SetEnvironmentVariableA("PWD", self->cwd);
            SetEnvironmentVariableA("OLDPWD", self->oldpwd);
            strncpy(self->dirstack[0], cur, sizeof(self->dirstack[0]) - 1);
            builtin_dirs(self, 1, argv);
            return 0;
        } else {
            fprintf(stderr, "pushd: %s: No such directory\n", target);
            return 1;
        }
    }

    const char *target = argv[1];
    char win32_t[MAX_PATH];
    path_to_win32(target, win32_t, sizeof(win32_t));

    /* Check for UNC network path: \\server\share */
    char mapped_drive[4] = {0};
    if (win32_t[0] == '\\' && win32_t[1] == '\\') {
        DWORD drives = GetLogicalDrives();
        char dletter = 0;
        for (char d = 'Z'; d >= 'D'; d--) {
            if (!(drives & (1 << (d - 'A')))) {
                dletter = d;
                break;
            }
        }
        if (dletter != 0) {
            snprintf(mapped_drive, sizeof(mapped_drive), "%c:", dletter);
            if (DefineDosDeviceA(0, mapped_drive, win32_t)) {
                snprintf(win32_t, sizeof(win32_t), "%s\\", mapped_drive);
            }
        }
    }

    if (SetCurrentDirectoryA(win32_t)) {
        /* If leaving a temporary mapped UNC drive, unmap it */
        if (cur[1] == ':' && (cur[2] == '\\' || cur[2] == '\0')) {
            char drive_name[3] = { cur[0], ':', '\0' };
            char dev_target[MAX_PATH];
            if (QueryDosDeviceA(drive_name, dev_target, sizeof(dev_target))) {
                if (strstr(dev_target, "LanmanRedirector") || strstr(dev_target, "Mup") || strstr(dev_target, "UNC")) {
                    DefineDosDeviceA(DDD_REMOVE_DEFINITION, drive_name, NULL);
                }
            }
        }
        strncpy(self->oldpwd, cur, sizeof(self->oldpwd) - 1);
        GetCurrentDirectoryA(MAX_PATH, self->cwd);
        SetEnvironmentVariableA("PWD", self->cwd);
        SetEnvironmentVariableA("OLDPWD", self->oldpwd);
        dirstack_push_dir(self, cur);
        builtin_dirs(self, 1, argv);
        return 0;
    } else {
        if (mapped_drive[0] != '\0') {
            DefineDosDeviceA(DDD_REMOVE_DEFINITION, mapped_drive, NULL);
        }
        fprintf(stderr, "pushd: %s: No such directory\n", target);
        return 1;
    }
}

int builtin_popd(Shell *self, int argc, char **argv) {
    (void)argc;
    (void)argv;
    if (self->dirstack_count == 0) {
        fprintf(stderr, "popd: directory stack empty\n");
        return 1;
    }
    char cur[MAX_PATH];
    GetCurrentDirectoryA(MAX_PATH, cur);
    char target[MAX_PATH];
    strncpy(target, self->dirstack[0], sizeof(target) - 1);
    target[sizeof(target) - 1] = '\0';
    for (int i = 0; i < self->dirstack_count - 1; i++) {
        strncpy(self->dirstack[i], self->dirstack[i + 1], sizeof(self->dirstack[i]) - 1);
        self->dirstack[i][sizeof(self->dirstack[i]) - 1] = '\0';
    }
    self->dirstack_count--;

    char win32_t[MAX_PATH];
    path_to_win32(target, win32_t, sizeof(win32_t));
    if (SetCurrentDirectoryA(win32_t)) {
        /* If leaving a temporary mapped UNC drive, unmap it */
        if (cur[1] == ':' && (cur[2] == '\\' || cur[2] == '\0')) {
            char drive_name[3] = { cur[0], ':', '\0' };
            char dev_target[MAX_PATH];
            if (QueryDosDeviceA(drive_name, dev_target, sizeof(dev_target))) {
                if (strstr(dev_target, "LanmanRedirector") || strstr(dev_target, "Mup") || strstr(dev_target, "UNC")) {
                    DefineDosDeviceA(DDD_REMOVE_DEFINITION, drive_name, NULL);
                }
            }
        }
        strncpy(self->oldpwd, cur, sizeof(self->oldpwd) - 1);
        GetCurrentDirectoryA(MAX_PATH, self->cwd);
        SetEnvironmentVariableA("PWD", self->cwd);
        SetEnvironmentVariableA("OLDPWD", self->oldpwd);
        builtin_dirs(self, 1, argv);
        return 0;
    } else {
        fprintf(stderr, "popd: %s: No such directory\n", target);
        return 1;
    }
}

int builtin_bindkey(Shell *self, int argc, char **argv) {
    if (argc == 1) {
        printf("Current keymap: %s\n", self->keymap_vi ? "vi" : "emacs");
        printf("Custom bindings:\n");
        for (int i = 0; i < self->keybinding_count; i++) {
            printf("  \"%s\" -> \"%s\"\n", self->keybindings[i].seq, self->keybindings[i].macro);
        }
        return 0;
    }
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-v") == 0) {
            self->keymap_vi = true;
            self->vi_insert_mode = true;
            printf("\x1b[6 q"); /* Beam cursor */
            fflush(stdout);
            return 0;
        } else if (strcmp(argv[i], "-e") == 0) {
            self->keymap_vi = false;
            printf("\x1b[6 q"); /* Beam cursor */
            fflush(stdout);
            return 0;
        } else if (strcmp(argv[i], "-s") == 0 && i + 2 < argc) {
            const char *seq = argv[i + 1];
            const char *macro = argv[i + 2];
            int slot = -1;
            for (int k = 0; k < self->keybinding_count; k++) {
                if (strcmp(self->keybindings[k].seq, seq) == 0) {
                    slot = k;
                    break;
                }
            }
            if (slot == -1) {
                if (self->keybinding_count == self->keybinding_cap) {
                    int new_cap = self->keybinding_cap ? self->keybinding_cap * 2 : 16;
                    KeyBinding *grown = (KeyBinding *)realloc(self->keybindings, (size_t)new_cap * sizeof(KeyBinding));
                    if (!grown) {
                        fprintf(stderr, "bindkey: out of memory\n");
                        return 1;
                    }
                    self->keybindings = grown;
                    self->keybinding_cap = new_cap;
                }
                slot = self->keybinding_count++;
                memset(&self->keybindings[slot], 0, sizeof(KeyBinding));
            }
            strncpy(self->keybindings[slot].seq, seq, sizeof(self->keybindings[slot].seq) - 1);
            self->keybindings[slot].seq[sizeof(self->keybindings[slot].seq) - 1] = '\0';
            strncpy(self->keybindings[slot].macro, macro, sizeof(self->keybindings[slot].macro) - 1);
            self->keybindings[slot].macro[sizeof(self->keybindings[slot].macro) - 1] = '\0';
            return 0;
        } else if (strcmp(argv[i], "-r") == 0 && i + 1 < argc) {
            const char *seq = argv[i + 1];
            for (int k = 0; k < self->keybinding_count; k++) {
                if (strcmp(self->keybindings[k].seq, seq) == 0) {
                    for (int j = k; j < self->keybinding_count - 1; j++) {
                        self->keybindings[j] = self->keybindings[j + 1];
                    }
                    self->keybinding_count--;
                    break;
                }
            }
            return 0;
        }
    }
    return 0;
}

int builtin_cd(Shell *self, int argc, char **argv) {
    bool physical = false;
    bool quiet = false;
    int arg_idx = 1;

    while (arg_idx < argc && argv[arg_idx][0] == '-' && argv[arg_idx][1] != '\0' && strcmp(argv[arg_idx], "-") != 0 && !isdigit((unsigned char)argv[arg_idx][1])) {
        if (strcmp(argv[arg_idx], "-P") == 0) physical = true;
        else if (strcmp(argv[arg_idx], "-L") == 0) physical = false;
        else if (strcmp(argv[arg_idx], "-q") == 0) quiet = true;
        else if (strcmp(argv[arg_idx], "--") == 0) { arg_idx++; break; }
        else {
            printf("\x1b[31mcd: bad option: %s\x1b[0m\n", argv[arg_idx]);
            return 1;
        }
        arg_idx++;
    }

    const char *target = NULL;
    char path_buf[MAX_PATH];
    char win32_target[MAX_PATH];

    int remaining = argc - arg_idx;
    if (remaining == 0) {
        target = getenv("USERPROFILE");
        if (!target) target = getenv("HOME");
        if (!target) {
            printf("\x1b[31mntzsh: cd: USERPROFILE not set\x1b[0m\n");
            return 1;
        }
    } else if (remaining == 2) {
        const char *old_str = argv[arg_idx];
        const char *new_str = argv[arg_idx + 1];
        char *found = strstr(self->cwd, old_str);
        if (!found) {
            printf("\x1b[31mntzsh: cd: string not in pwd: %s\x1b[0m\n", old_str);
            return 1;
        }
        size_t prefix_len = found - self->cwd;
        snprintf(path_buf, sizeof(path_buf), "%.*s%s%s", (int)prefix_len, self->cwd, new_str, found + strlen(old_str));
        target = path_buf;
        if (!quiet) printf("%s\n", target);
    } else if (remaining == 1) {
        target = argv[arg_idx];
        if (strcmp(target, "-") == 0) {
            if (self->oldpwd[0] == '\0') {
                printf("\x1b[31mntzsh: cd: OLDPWD not set\x1b[0m\n");
                return 1;
            }
            strncpy(path_buf, self->oldpwd, sizeof(path_buf) - 1);
            path_buf[sizeof(path_buf) - 1] = '\0';
            target = path_buf;
            if (!quiet) printf("%s\n", target);
        } else if (target[0] == '-' && isdigit((unsigned char)target[1])) {
            int idx = atoi(target + 1);
            if (idx == 0) {
                target = self->cwd;
            } else if (idx >= 1 && idx <= self->dirstack_count) {
                strncpy(path_buf, self->dirstack[idx - 1], sizeof(path_buf) - 1);
                path_buf[sizeof(path_buf) - 1] = '\0';
                target = path_buf;
                if (!quiet) printf("%s\n", target);
            } else {
                printf("\x1b[31mntzsh: cd: %s: directory stack not that deep\x1b[0m\n", target);
                return 1;
            }
        }
    } else {
        printf("\x1b[31mntzsh: cd: too many arguments\x1b[0m\n");
        return 1;
    }

    path_to_win32(target, win32_target, sizeof(win32_target));

    char prev[MAX_PATH];
    GetCurrentDirectoryA(MAX_PATH, prev);

    if (SetCurrentDirectoryA(win32_target)) {
        strncpy(self->oldpwd, prev, sizeof(self->oldpwd) - 1);
        self->oldpwd[sizeof(self->oldpwd) - 1] = '\0';
        GetCurrentDirectoryA(MAX_PATH, self->cwd);

        if (physical) {
            HANDLE hDir = CreateFileA(self->cwd, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
            if (hDir != INVALID_HANDLE_VALUE) {
                char final_path[MAX_PATH];
                DWORD len = GetFinalPathNameByHandleA(hDir, final_path, sizeof(final_path), FILE_NAME_NORMALIZED);
                CloseHandle(hDir);
                if (len > 0 && len < sizeof(final_path)) {
                    const char *p = final_path;
                    if (strncmp(p, "\\\\?\\", 4) == 0) p += 4;
                    strncpy(self->cwd, p, sizeof(self->cwd) - 1);
                    SetCurrentDirectoryA(self->cwd);
                }
            }
        }

        SetEnvironmentVariableA("PWD", self->cwd);
        SetEnvironmentVariableA("OLDPWD", self->oldpwd);
        dirstack_push_dir(self, prev);
        zsh_run_hook_array(self, "chpwd_functions", self->cwd);
        return 0;
    } else {
        printf("\x1b[31mntzsh: cd: no such directory: %s\x1b[0m\n", target);
        return 1;
    }
}

int builtin_pwd(Shell *self, int argc, char **argv) {
    bool physical = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-P") == 0) physical = true;
        else if (strcmp(argv[i], "-L") == 0) physical = false;
        else if (argv[i][0] == '-') {
            printf("\x1b[31mpwd: bad option: %s\x1b[0m\n", argv[i]);
            return 1;
        }
    }

    if (physical) {
        HANDLE hDir = CreateFileA(self->cwd, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                  NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
        if (hDir != INVALID_HANDLE_VALUE) {
            char final_path[MAX_PATH];
            DWORD len = GetFinalPathNameByHandleA(hDir, final_path, sizeof(final_path), FILE_NAME_NORMALIZED);
            CloseHandle(hDir);
            if (len > 0 && len < sizeof(final_path)) {
                const char *p = final_path;
                if (strncmp(p, "\\\\?\\", 4) == 0) p += 4;
                printf("%s\n", p);
                return 0;
            }
        }
    }
    printf("%s\n", self->cwd);
    return 0;
}

int builtin_read(Shell *self, int argc, char **argv) {
    bool silent = false;        /* -s */
    int nchars = -1;            /* -n */
    int timeout_sec = -1;       /* -t */
    const char *prompt = NULL;  /* -p */
    const char *array_var = NULL; /* -a / -A */
    bool has_delim = false;     /* -d */
    char delim_char = '\n';

    int idx = 1;
    while (idx < argc && argv[idx][0] == '-' && argv[idx][1] != '\0') {
        const char *opt = argv[idx];
        if (strcmp(opt, "--") == 0) { idx++; break; }
        for (int c = 1; opt[c]; c++) {
            if (opt[c] == 'r') { /* raw mode - ignore */ }
            else if (opt[c] == 's') silent = true;
            else if (opt[c] == 'd') {
                has_delim = true;
                if (opt[c + 1] != '\0') { delim_char = opt[c + 1]; }
                else if (idx + 1 < argc) { delim_char = argv[++idx][0]; }
                break;
            } else if (opt[c] == 'p') {
                if (opt[c + 1] != '\0') { prompt = opt + c + 1; }
                else if (idx + 1 < argc) { prompt = argv[++idx]; }
                break;
            } else if (opt[c] == 'n') {
                if (opt[c + 1] != '\0') { nchars = atoi(opt + c + 1); }
                else if (idx + 1 < argc) { nchars = atoi(argv[++idx]); }
                break;
            } else if (opt[c] == 't') {
                if (opt[c + 1] != '\0') { timeout_sec = atoi(opt + c + 1); }
                else if (idx + 1 < argc) { timeout_sec = atoi(argv[++idx]); }
                break;
            } else if (opt[c] == 'a' || opt[c] == 'A') {
                if (opt[c + 1] != '\0') { array_var = opt + c + 1; }
                else if (idx + 1 < argc) { array_var = argv[++idx]; }
                break;
            }
        }
        idx++;
    }

    if (prompt) {
        printf("%s", prompt);
        fflush(stdout);
    }

    HANDLE hStdin = GetStdHandle(STD_INPUT_HANDLE);
    DWORD orig_mode = 0;
    bool is_console = GetConsoleMode(hStdin, &orig_mode);

    if (is_console) {
        DWORD new_mode = orig_mode;
        if (silent) new_mode &= ~ENABLE_ECHO_INPUT;
        if (nchars > 0) new_mode &= ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT);
        SetConsoleMode(hStdin, new_mode);
    }

    if (timeout_sec > 0) {
        DWORD wait_ms = (timeout_sec > 2147483) ? 2147483000UL : (DWORD)timeout_sec * 1000UL;
        DWORD wait_res = WaitForSingleObject(hStdin, wait_ms);
        if (wait_res != WAIT_OBJECT_0) {
            if (is_console) SetConsoleMode(hStdin, orig_mode);
            return 1;
        }
    }

    char line_buf[NTZSH_MAX_INPUT] = {0};
    size_t line_len = 0;

    if (has_delim) {
        int ch;
        bool got_any = false;
        while (line_len < sizeof(line_buf) - 1 && (ch = fgetc(stdin)) != EOF) {
            got_any = true;
            if ((char)ch == delim_char) break;
            line_buf[line_len++] = (char)ch;
        }
        line_buf[line_len] = '\0';
        if (!got_any && ch == EOF) {
            if (is_console) SetConsoleMode(hStdin, orig_mode);
            return 1;
        }
    } else if (nchars > 0) {
        while (line_len < (size_t)nchars && line_len < sizeof(line_buf) - 1) {
            char ch;
            DWORD bytes_read = 0;
            if (!ReadFile(hStdin, &ch, 1, &bytes_read, NULL) || bytes_read == 0) break;
            if (ch == '\r' || ch == '\n') break;
            line_buf[line_len++] = ch;
            if (!silent && is_console) { putchar(ch); fflush(stdout); }
        }
        if (silent && is_console) { printf("\n"); fflush(stdout); }
    } else {
        if (!fgets(line_buf, sizeof(line_buf), stdin)) {
            if (is_console) SetConsoleMode(hStdin, orig_mode);
            return 1;
        }
        line_len = strlen(line_buf);
        while (line_len > 0 && (line_buf[line_len - 1] == '\r' || line_buf[line_len - 1] == '\n')) {
            line_buf[--line_len] = '\0';
        }
        if (silent && is_console) { printf("\n"); fflush(stdout); }
    }

    if (is_console) SetConsoleMode(hStdin, orig_mode);

    int var_count = argc - idx;
    char ifs_buf[64] = " \t\n";
    DWORD ifs_len = GetEnvironmentVariableA("IFS", ifs_buf, sizeof(ifs_buf));
    if (ifs_len == 0 || ifs_len >= sizeof(ifs_buf)) {
        strcpy(ifs_buf, " \t\n");
    }

    if (array_var) {
        char *arr_items[NTZSH_MAX_ARGS];
        int arr_cnt = 0;
        char *ap = line_buf;
        while (*ap && arr_cnt < NTZSH_MAX_ARGS - 1) {
            while (*ap && strchr(ifs_buf, *ap) != NULL) ap++;
            if (!*ap) break;
            arr_items[arr_cnt++] = ap;
            while (*ap && strchr(ifs_buf, *ap) == NULL) ap++;
            if (*ap) *ap++ = '\0';
        }
        zsh_array_set(self, array_var, arr_cnt, arr_items, false);
        return 0;
    }

    if (var_count <= 0) {
        local_var_set(self, "REPLY", line_buf);
        SetEnvironmentVariableA("REPLY", line_buf);
        return 0;
    }

    char *p = line_buf;
    for (int v = 0; v < var_count; v++) {
        const char *vname = argv[idx + v];
        while (*p && strchr(ifs_buf, *p) != NULL) p++;
        if (*p == '\0') {
            local_var_set(self, vname, "");
            SetEnvironmentVariableA(vname, "");
            continue;
        }
        if (v == var_count - 1) {
            char *tail = p + strlen(p) - 1;
            while (tail > p && strchr(ifs_buf, *tail) != NULL) *tail-- = '\0';
            local_var_set(self, vname, p);
            SetEnvironmentVariableA(vname, p);
            break;
        }

        char word[NTZSH_MAX_INPUT];
        size_t wi = 0;
        while (*p && strchr(ifs_buf, *p) == NULL && wi < sizeof(word) - 1) {
            word[wi++] = *p++;
        }
        word[wi] = '\0';
        local_var_set(self, vname, word);
        SetEnvironmentVariableA(vname, word);
    }

    return 0;
}

int builtin_getopts(Shell *self, int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "getopts: usage: getopts optstring name [args ...]\n");
        return 1;
    }

    const char *optstring = argv[1];
    const char *varname = argv[2];

    int target_argc = 0;
    char **target_argv = NULL;

    if (argc > 3) {
        target_argc = argc - 3;
        target_argv = argv + 3;
    } else if (self->call_stack) {
        target_argc = self->call_stack->argc;
        target_argv = self->call_stack->argv;
    } else {
        target_argc = self->script_argc;
        target_argv = self->script_argv;
    }

    char optind_env[32] = {0};
    DWORD olen = GetEnvironmentVariableA("OPTIND", optind_env, sizeof(optind_env));
    if (olen > 0 && olen < sizeof(optind_env)) {
        int env_idx = atoi(optind_env);
        if (env_idx > 0 && env_idx != self->optind) {
            self->optind = env_idx;
            self->optpos = 1;
        }
    }

    if (self->optind <= 0) self->optind = 1;
    if (self->optpos <= 0) self->optpos = 1;

    bool silent_errors = (optstring[0] == ':');
    const char *actual_opts = silent_errors ? optstring + 1 : optstring;

    if (self->optind > target_argc || !target_argv || !target_argv[self->optind - 1]) {
        return 1;
    }

    char *cur_arg = target_argv[self->optind - 1];

    if (cur_arg[0] != '-' || cur_arg[1] == '\0') {
        return 1;
    }

    if (strcmp(cur_arg, "--") == 0) {
        self->optind++;
        self->optpos = 1;
        char buf[16];
        snprintf(buf, sizeof(buf), "%d", self->optind);
        SetEnvironmentVariableA("OPTIND", buf);
        return 1;
    }

    size_t cur_len = strlen(cur_arg);
    if ((size_t)self->optpos >= cur_len) {
        self->optind++;
        self->optpos = 1;
        return builtin_getopts(self, argc, argv);
    }
    char c = cur_arg[self->optpos];

    const char *match = strchr(actual_opts, c);
    if (!match) {
        char c_str[2] = { c, '\0' };
        if (silent_errors) {
            local_var_set(self, varname, "?");
            SetEnvironmentVariableA(varname, "?");
            local_var_set(self, "OPTARG", c_str);
            SetEnvironmentVariableA("OPTARG", c_str);
        } else {
            fprintf(stderr, "ntzsh: illegal option -- %c\n", c);
            local_var_set(self, varname, "?");
            SetEnvironmentVariableA(varname, "?");
            local_var_set(self, "OPTARG", "");
        SetEnvironmentVariableA("OPTARG", "");
        }
        self->optpos++;
        if (cur_arg[self->optpos] == '\0') {
            self->optind++;
            self->optpos = 1;
        }
        char buf[16];
        snprintf(buf, sizeof(buf), "%d", self->optind);
        SetEnvironmentVariableA("OPTIND", buf);
        return 0;
    }

    if (*(match + 1) == ':') {
        char val_str[2] = { c, '\0' };
        local_var_set(self, varname, val_str);
        SetEnvironmentVariableA(varname, val_str);

        if (cur_arg[self->optpos + 1] != '\0') {
            const char *arg_val = cur_arg + self->optpos + 1;
            local_var_set(self, "OPTARG", arg_val);
            SetEnvironmentVariableA("OPTARG", arg_val);
            self->optind++;
            self->optpos = 1;
        } else if (self->optind < target_argc && target_argv[self->optind]) {
            const char *arg_val = target_argv[self->optind];
            local_var_set(self, "OPTARG", arg_val);
            SetEnvironmentVariableA("OPTARG", arg_val);
            self->optind += 2;
            self->optpos = 1;
        } else {
            char c_str[2] = { c, '\0' };
            if (silent_errors) {
                local_var_set(self, varname, ":");
                SetEnvironmentVariableA(varname, ":");
                local_var_set(self, "OPTARG", c_str);
                SetEnvironmentVariableA("OPTARG", c_str);
            } else {
                fprintf(stderr, "ntzsh: option requires an argument -- %c\n", c);
                local_var_set(self, varname, "?");
                SetEnvironmentVariableA(varname, "?");
                local_var_set(self, "OPTARG", "");
        SetEnvironmentVariableA("OPTARG", "");
            }
            self->optind++;
            self->optpos = 1;
            char buf[16];
            snprintf(buf, sizeof(buf), "%d", self->optind);
            SetEnvironmentVariableA("OPTIND", buf);
            return 0;
        }
    } else {
        char val_str[2] = { c, '\0' };
        local_var_set(self, varname, val_str);
        SetEnvironmentVariableA(varname, val_str);
        local_var_set(self, "OPTARG", "");
        SetEnvironmentVariableA("OPTARG", "");

        self->optpos++;
        if (cur_arg[self->optpos] == '\0') {
            self->optind++;
            self->optpos = 1;
        }
    }

    char buf[16];
    snprintf(buf, sizeof(buf), "%d", self->optind);
    SetEnvironmentVariableA("OPTIND", buf);
    return 0;
}

int builtin_print(Shell *self, int argc, char **argv) {
    bool prompt_exp = false; /* -P */
    bool raw_mode = false;   /* -r */
    bool newline = true;     /* -n disables */
    bool per_line = false;   /* -l */
    FILE *out = stdout;      /* -u2 */

    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0 || strcmp(argv[i], "-") == 0) { i++; break; }
        const char *opt = argv[i] + 1;
        bool valid = true;
        for (const char *c = opt; *c; c++) {
            if (*c == 'P') prompt_exp = true;
            else if (*c == 'r') raw_mode = true;
            else if (*c == 'n') newline = false;
            else if (*c == 'l') per_line = true;
            else if (*c == 'u' && c[1] == '2') { out = stderr; c++; }
            else if (*c == 'u' && c[1] == '1') { out = stdout; c++; }
            else { valid = false; break; }
        }
        if (!valid) break;
        i++;
    }

    for (int k = i; k < argc; k++) {
        char formatted[NTZSH_MAX_INPUT];
        const char *src = argv[k];
        if (prompt_exp && self) {
            shell_format_prompt_str(self, src, formatted, sizeof(formatted));
            src = formatted;
        }
        if (raw_mode) {
            fputs(src, out);
        } else {
            for (const char *p = src; *p; p++) {
                if (*p == '\\' && *(p + 1)) {
                    p++;
                    if (*p == 'n') fputc('\n', out);
                    else if (*p == 't') fputc('\t', out);
                    else if (*p == 'r') fputc('\r', out);
                    else if (*p == '\\') fputc('\\', out);
                    else if (*p == 'e' || *p == 'E') fputc('\x1b', out);
                    else { fputc('\\', out); fputc(*p, out); }
                } else {
                    fputc(*p, out);
                }
            }
        }
        if (k + 1 < argc) fputc(per_line ? '\n' : ' ', out);
    }
    if (newline) fputc('\n', out);
    fflush(out);
    return 0;
}

int builtin_echo(Shell *self, int argc, char **argv) {
    (void)self;
    bool newline = true;
    bool escapes = false;
    int start_idx = 1;

    while (start_idx < argc && argv[start_idx][0] == '-' && argv[start_idx][1] != '\0') {
        const char *opt = argv[start_idx] + 1;
        bool valid_opt = true;
        for (const char *c = opt; *c; c++) {
            if (*c != 'n' && *c != 'e' && *c != 'E') { valid_opt = false; break; }
        }
        if (!valid_opt) break;

        for (const char *c = opt; *c; c++) {
            if (*c == 'n') newline = false;
            else if (*c == 'e') escapes = true;
            else if (*c == 'E') escapes = false;
        }
        start_idx++;
    }

    bool suppress_all = false;
    for (int i = start_idx; i < argc && !suppress_all; i++) {
        const char *p = argv[i];
        while (*p && !suppress_all) {
            if (escapes && *p == '\\' && *(p + 1)) {
                p++;
                switch (*p) {
                    case 'a': putchar('\a'); break;
                    case 'b': putchar('\b'); break;
                    case 'e':
                    case 'E': printf("\x1b"); break;
                    case 'f': putchar('\f'); break;
                    case 'n': putchar('\n'); break;
                    case 'r': putchar('\r'); break;
                    case 't': putchar('\t'); break;
                    case 'v': putchar('\v'); break;
                    case '\\': putchar('\\'); break;
                    case '\'': putchar('\''); break;
                    case '"': putchar('"'); break;
                    case 'c': suppress_all = true; newline = false; break;
                    case '0': {
                        int octal = 0;
                        for (int k = 0; k < 3 && *(p + 1) >= '0' && *(p + 1) <= '7'; k++) {
                            octal = (octal << 3) | (*(++p) - '0');
                        }
                        putchar((char)octal);
                        break;
                    }
                    case 'x': {
                        int hex = 0;
                        for (int k = 0; k < 2 && isxdigit((unsigned char)*(p + 1)); k++) {
                            p++;
                            int digit = isdigit((unsigned char)*p) ? (*p - '0') : (tolower((unsigned char)*p) - 'a' + 10);
                            hex = (hex << 4) | digit;
                        }
                        putchar((char)hex);
                        break;
                    }
                    default: putchar('\\'); putchar(*p); break;
                }
            } else {
                putchar(*p);
            }
            p++;
        }
        if (i < argc - 1 && !suppress_all) putchar(' ');
    }
    if (newline) putchar('\n');
    fflush(stdout);
    return 0;
}

int builtin_cat(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc <= 1) {
        char buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), stdin)) > 0) {
            fwrite(buf, 1, n, stdout);
        }
        fflush(stdout);
        return 0;
    }
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-") == 0) {
            char buf[4096];
            size_t n;
            while ((n = fread(buf, 1, sizeof(buf), stdin)) > 0) {
                fwrite(buf, 1, n, stdout);
            }
            continue;
        }
        char win32_path[MAX_PATH];
        path_to_win32(argv[i], win32_path, sizeof(win32_path));
        FILE *fp = fopen(win32_path, "rb");
        if (!fp) {
            fprintf(stderr, "ntzsh: cat: %s: No such file or directory\n", argv[i]);
            continue;
        }
        char buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
            fwrite(buf, 1, n, stdout);
        }
        fclose(fp);
    }
    fflush(stdout);
    return 0;
}

int builtin_export(Shell *self, int argc, char **argv) {
    bool unexport = false;
    int arg_idx = 1;

    while (arg_idx < argc && argv[arg_idx][0] == '-' && argv[arg_idx][1] != '\0') {
        if (strcmp(argv[arg_idx], "-p") == 0) { /* Handled below */ }
        else if (strcmp(argv[arg_idx], "-n") == 0) unexport = true;
        else if (strcmp(argv[arg_idx], "--") == 0) { arg_idx++; break; }
        else {
            printf("\x1b[31mexport: bad option: %s\x1b[0m\n", argv[arg_idx]);
            return 1;
        }
        arg_idx++;
    }

    if (arg_idx >= argc && !unexport) {
        char *env = GetEnvironmentStringsA();
        if (!env) return 0;
        for (char *p = env; *p; p += strlen(p) + 1) {
            if (*p != '=') printf("export %s\n", p);
        }
        FreeEnvironmentStringsA(env);
        return 0;
    }

    int ret = 0;
    for (int i = arg_idx; i < argc; i++) {
        char *arg = argv[i];
        if (unexport) {
            char *eq = strchr(arg, '=');
            if (eq) *eq = '\0';
            char cur[NTZSH_MAX_INPUT];
            bool is_set = false;
            const char *val = shell_var_get_scalar(self, arg, cur, sizeof(cur), &is_set);
            if (is_set && val) {
                char *saved = _strdup(val);
                SetEnvironmentVariableA(arg, NULL);
                if (saved) {
                    shell_var_set_scalar(self, arg, saved, false);
                    free(saved);
                }
            } else {
                SetEnvironmentVariableA(arg, NULL);
            }
            if (eq) *eq = '=';
        } else {
            char *eq = strchr(arg, '=');
            if (eq) {
                *eq = '\0';
                if (!shell_var_set_scalar(self, arg, eq + 1, true)) ret = 1;
                *eq = '=';
            } else {
                char cur[NTZSH_MAX_INPUT];
                bool is_set = false;
                const char *val = shell_var_get_scalar(self, arg, cur, sizeof(cur), &is_set);
                if (!shell_var_set_scalar(self, arg, is_set && val ? val : "", true)) ret = 1;
            }
        }
    }
    return ret;
}

int builtin_unset(Shell *self, int argc, char **argv) {
    int arg_idx = 1;
    bool is_func = false;

    while (arg_idx < argc && argv[arg_idx][0] == '-' && argv[arg_idx][1] != '\0') {
        if (strcmp(argv[arg_idx], "-v") == 0) is_func = false;
        else if (strcmp(argv[arg_idx], "-f") == 0) is_func = true;
        else if (strcmp(argv[arg_idx], "--") == 0) { arg_idx++; break; }
        else {
            printf("\x1b[31munset: bad option: %s\x1b[0m\n", argv[arg_idx]);
            return 1;
        }
        arg_idx++;
    }

    int ret = 0;
    if (is_func && self) {
        for (int i = arg_idx; i < argc; i++) {
            UserFunc **pp = &self->func_table;
            while (*pp) {
                if (strcmp((*pp)->name, argv[i]) == 0) {
                    UserFunc *dead = *pp;
                    *pp = dead->next;
                    free(dead->name);
                    ast_destroy(dead->body);
                    free(dead);
                    break;
                }
                pp = &(*pp)->next;
            }
        }
    } else if (!is_func) {
        for (int i = arg_idx; i < argc; i++) {
            if (!shell_var_unset_scalar(self, argv[i])) ret = 1;
        }
    }
    return ret;
}

int builtin_alias(Shell *self, int argc, char **argv) {
    bool prefix = false;
    int arg_idx = 1;

    while (arg_idx < argc && argv[arg_idx][0] == '-' && argv[arg_idx][1] != '\0') {
        if (strcmp(argv[arg_idx], "-p") == 0 || strcmp(argv[arg_idx], "-L") == 0) prefix = true;
        else if (strcmp(argv[arg_idx], "--") == 0) { arg_idx++; break; }
        else {
            printf("\x1b[31malias: bad option: %s\x1b[0m\n", argv[arg_idx]);
            return 1;
        }
        arg_idx++;
    }

    if (arg_idx >= argc) {
        self->alias_mgr->vptr->print_all(self->alias_mgr, prefix);
        return 0;
    }

    int ret = 0;
    for (int i = arg_idx; i < argc; i++) {
        char *arg = argv[i];
        char *eq = strchr(arg, '=');
        if (eq) {
            *eq = '\0';
            self->alias_mgr->vptr->set(self->alias_mgr, arg, eq + 1);
            *eq = '=';
        } else {
            if (!self->alias_mgr->vptr->print_one(self->alias_mgr, arg, prefix)) {
                printf("\x1b[31mntzsh: alias: %s not found\x1b[0m\n", arg);
                ret = 1;
            }
        }
    }
    return ret;
}

int builtin_unalias(Shell *self, int argc, char **argv) {
    if (argc < 2) {
        printf("ntzsh: unalias: usage: unalias [-a] name [name ...]\n");
        return 1;
    }

    if (strcmp(argv[1], "-a") == 0) {
        self->alias_mgr->vptr->unset_all(self->alias_mgr);
        return 0;
    }

    int ret = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--") == 0) continue;
        if (!self->alias_mgr->vptr->unset(self->alias_mgr, argv[i])) {
            printf("\x1b[31mntzsh: unalias: no such alias: %s\x1b[0m\n", argv[i]);
            ret = 1;
        }
    }
    return ret;
}

int builtin_which(Shell *self, int argc, char **argv) {
    bool all = false;
    bool silent = false;
    bool path_only = false;
    int arg_idx = 1;

    while (arg_idx < argc && argv[arg_idx][0] == '-' && argv[arg_idx][1] != '\0') {
        const char *opt = argv[arg_idx] + 1;
        bool valid = true;
        for (const char *c = opt; *c; c++) {
            if (*c == 'a') all = true;
            else if (*c == 's') silent = true;
            else if (*c == 'p') path_only = true;
            else { valid = false; break; }
        }
        if (!valid) {
            if (strcmp(argv[arg_idx], "--") == 0) { arg_idx++; break; }
            printf("\x1b[31mwhich: bad option: %s\x1b[0m\n", argv[arg_idx]);
            return 1;
        }
        arg_idx++;
    }

    if (arg_idx >= argc) {
        if (!silent) printf("which: usage: which [-a] [-s] [-p] command ...\n");
        return 1;
    }

    int ret = 0;
    for (int i = arg_idx; i < argc; i++) {
        const char *name = argv[i];
        bool found = false;

        if (!path_only) {
            const char *al = self->alias_mgr->vptr->resolve(self->alias_mgr, name);
            if (al) {
                found = true;
                if (!silent) printf("%s: aliased to %s\n", name, al);
                if (!all) continue;
            }

            if (is_builtin(name)) {
                found = true;
                if (!silent) printf("%s: shell built-in command\n", name);
                if (!all) continue;
            }

            if (func_table_get(self, name)) {
                found = true;
                if (!silent) printf("%s: shell function\n", name);
                if (!all) continue;
            }
        }

        char path_env[32768];
        DWORD plen = GetEnvironmentVariableA("PATH", path_env, sizeof(path_env));
        if (plen > 0 && plen < sizeof(path_env)) {
            static const char *exts[] = { "", ".exe", ".cmd", ".bat", ".com" };
            char *token = strtok(path_env, ";");
            while (token) {
                for (int e = 0; e < 5; e++) {
                    char full[MAX_PATH];
                    snprintf(full, sizeof(full), "%s\\%s%s", token, name, exts[e]);
                    DWORD attr = GetFileAttributesA(full);
                    if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
                        found = true;
                        if (!silent) printf("%s\n", full);
                        if (!all) goto next_cmd;
                    }
                }
                token = strtok(NULL, ";");
            }
        }

next_cmd:
        if (!found) {
            if (!silent) printf("\x1b[31m%s not found\x1b[0m\n", name);
            ret = 1;
        }
    }
    return ret;
}

int builtin_history(Shell *self, int argc, char **argv) {
    bool reverse = false;
    bool timestamps = false;
    int limit = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-c") == 0) {
            self->history_mgr->vptr->clear(self->history_mgr);
            return 0;
        } else if (strcmp(argv[i], "-r") == 0) reverse = true;
        else if (strcmp(argv[i], "-t") == 0) timestamps = true;
        else if (strcmp(argv[i], "-d") == 0) {
            if (i + 1 < argc) {
                int offset = atoi(argv[i + 1]);
                if (offset > 0 && (size_t)offset <= self->history_mgr->count) {
                    self->history_mgr->vptr->delete_entry(self->history_mgr, (size_t)offset - 1);
                    return 0;
                } else {
                    printf("\x1b[31mhistory: bad history offset: %s\x1b[0m\n", argv[i + 1]);
                    return 1;
                }
            } else {
                printf("\x1b[31mhistory: -d requires an argument\x1b[0m\n");
                return 1;
            }
        } else if (strcmp(argv[i], "-w") == 0) {
            const char *file = (i + 1 < argc) ? argv[i + 1] : NULL;
            char def_path[MAX_PATH];
            if (!file) {
                path_get_config("zsh.history", def_path, sizeof(def_path));
                file = def_path;
            }
            FILE *fp = fopen(file, "w");
            if (fp) {
                for (size_t k = 0; k < self->history_mgr->count; k++) {
                    fprintf(fp, ": %lld:0;%s\n", (long long)self->history_mgr->entries[k].timestamp, self->history_mgr->entries[k].line);
                }
                fclose(fp);
                return 0;
            }
            printf("\x1b[31mhistory: failed to write to %s\x1b[0m\n", file);
            return 1;
        } else if (isdigit((unsigned char)argv[i][0])) {
            limit = atoi(argv[i]);
        } else {
            printf("\x1b[31mhistory: bad option: %s\x1b[0m\n", argv[i]);
            return 1;
        }
    }

    self->history_mgr->vptr->display(self->history_mgr, limit, reverse, timestamps);
    return 0;
}

int builtin_source(Shell *self, int argc, char **argv) {
    if (argc < 2) {
        printf("\x1b[31mntzsh: source: filename argument required\x1b[0m\n");
        return 1;
    }

    char target[MAX_PATH];
    path_to_win32(argv[1], target, sizeof(target));

    FILE *fp = fopen(target, "rb");
    if (!fp) {
        printf("\x1b[31mntzsh: source: no such file: %s\x1b[0m\n", target);
        return 1;
    }

    if (fseek(fp, 0, SEEK_END) != 0) { fclose(fp); return 1; }
    long fsize = ftell(fp);
    if (fsize < 0 || fsize > 64 * 1024 * 1024L || fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return 1;
    }

    char *script_text = (char *)malloc((size_t)fsize + 1);
    if (!script_text) { fclose(fp); return 1; }
    size_t nread = fread(script_text, 1, (size_t)fsize, fp);
    script_text[nread] = '\0';
    fclose(fp);

    int prev_argc = self->script_argc;
    char **prev_argv = self->script_argv;

    self->script_argc = (argc > 2) ? (argc - 2) : 0;
    self->script_argv = (argc > 2) ? (argv + 2) : NULL;

    int last_code = ast_execute_script(self, script_text);

    free(script_text);
    self->script_argc = prev_argc;
    self->script_argv = prev_argv;

    return last_code;
}

int builtin_setopt(Shell *self, int argc, char **argv) {
    if (argc < 2) {
        printf("autocd       %s\n", self->opt_autocd ? "on" : "off");
        printf("autopair     %s\n", self->opt_autopair ? "on" : "off");
        printf("correct      %s\n", self->opt_correct ? "on" : "off");
        printf("transient    %s\n", self->opt_transient ? "on" : "off");
        printf("twoline      %s\n", self->prompt_twoline ? "on" : "off");
        printf("vi           %s\n", self->keymap_vi ? "on" : "off");
        printf("posix (psox) %s\n", self->opt_posix ? "on" : "off");
        printf("errexit      %s\n", self->opt_errexit ? "on" : "off");
        printf("pipefail     %s\n", self->opt_pipefail ? "on" : "off");
        printf("prompt_subst %s\n", self->opt_prompt_subst ? "on" : "off");
        printf("interactive  on\n");
        return 0;
    }

    int ret = 0;
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        bool turn_off = false;

        if (arg[0] == '+') {
            turn_off = true;
            arg++;
            if (arg[0] == 'o' && arg[1] == '\0' && i + 1 < argc) arg = argv[++i];
        } else if (arg[0] == '-') {
            arg++;
            if (arg[0] == 'o' && arg[1] == '\0' && i + 1 < argc) arg = argv[++i];
        }

        if (option_matches(arg, "autocd")) self->opt_autocd = !turn_off;
        else if (option_matches(arg, "autopair")) self->opt_autopair = !turn_off;
        else if (option_matches(arg, "correct")) self->opt_correct = !turn_off;
        else if (option_matches(arg, "transient")) self->opt_transient = !turn_off;
        else if (option_matches(arg, "twoline")) self->prompt_twoline = !turn_off;
        else if (option_matches(arg, "vi")) {
            self->keymap_vi = !turn_off;
            self->vi_insert_mode = true;
            printf("\x1b[6 q");
            fflush(stdout);
        }
        else if (option_matches(arg, "posix") || option_matches(arg, "psox")) self->opt_posix = !turn_off;
        else if (option_matches(arg, "errexit") || strcmp(arg, "e") == 0) self->opt_errexit = !turn_off;
        else if (option_matches(arg, "pipefail")) self->opt_pipefail = !turn_off;
        else if (option_matches(arg, "nounset") || strcmp(arg, "u") == 0) self->opt_nounset = !turn_off;
        else if (option_matches(arg, "noglob") || strcmp(arg, "f") == 0) self->opt_noglob = !turn_off;
        else if (option_matches(arg, "xtrace") || strcmp(arg, "x") == 0) self->opt_xtrace = !turn_off;
        else if (option_matches(arg, "allexport") || strcmp(arg, "a") == 0) self->opt_allexport = !turn_off;
        else if (option_matches(arg, "noclobber") || strcmp(arg, "C") == 0) self->opt_noclobber = !turn_off;
        else if (option_matches(arg, "sh_word_split") || option_matches(arg, "shwordsplit")) self->opt_sh_word_split = !turn_off;
        else if (option_matches(arg, "extended_glob") || option_matches(arg, "extendedglob")) self->opt_extended_glob = !turn_off;
        else if (option_matches(arg, "ksh_arrays") || option_matches(arg, "ksharrays")) self->opt_ksh_arrays = !turn_off;
        else if (option_matches(arg, "prompt_subst") || option_matches(arg, "promptsubst")) self->opt_prompt_subst = !turn_off;
        else if (option_matches(arg, "interactive") ||
                 option_matches(arg, "glob_dots") || option_matches(arg, "globdots") ||
                 option_matches(arg, "null_glob") || option_matches(arg, "nullglob") ||
                 option_matches(arg, "nomatch") || option_matches(arg, "no_nomatch") ||
                 option_matches(arg, "interactive_comments") || option_matches(arg, "interactivecomments") ||
                 option_matches(arg, "auto_menu") || option_matches(arg, "automenu") ||
                 option_matches(arg, "complete_in_word") || option_matches(arg, "always_to_end") ||
                 option_matches(arg, "append_history") || option_matches(arg, "share_history") ||
                 option_matches(arg, "hist_ignore_dups") || option_matches(arg, "hist_ignore_space") ||
                 option_matches(arg, "prompt_cr") || option_matches(arg, "prompt_sp")) { /* Accepted OMZ/Zsh compat */ }
        else {
            printf("\x1b[33mntzsh: unrecognized option: %s\x1b[0m\n", argv[i]);
            ret = 1;
        }
    }
    return ret;
}

int builtin_unsetopt(Shell *self, int argc, char **argv) {
    if (argc < 2) {
        if (!self->opt_autocd)      printf("autocd\n");
        if (!self->opt_autopair)    printf("autopair\n");
        if (!self->opt_correct)     printf("correct\n");
        if (!self->opt_transient)   printf("transient\n");
        if (!self->prompt_twoline)  printf("twoline\n");
        if (!self->keymap_vi)       printf("vi\n");
        if (!self->opt_posix)       printf("posix (psox)\n");
        if (!self->opt_errexit)     printf("errexit\n");
        if (!self->opt_pipefail)    printf("pipefail\n");
        return 0;
    }

    int ret = 0;
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '-') arg++;

        if (option_matches(arg, "autocd")) self->opt_autocd = false;
        else if (option_matches(arg, "autopair")) self->opt_autopair = false;
        else if (option_matches(arg, "correct")) self->opt_correct = false;
        else if (option_matches(arg, "transient")) self->opt_transient = false;
        else if (option_matches(arg, "twoline")) self->prompt_twoline = false;
        else if (option_matches(arg, "vi")) {
            self->keymap_vi = false;
            printf("\x1b[6 q");
            fflush(stdout);
        }
        else if (option_matches(arg, "posix") || option_matches(arg, "psox")) self->opt_posix = false;
        else if (option_matches(arg, "errexit") || strcmp(arg, "e") == 0) self->opt_errexit = false;
        else if (option_matches(arg, "pipefail")) self->opt_pipefail = false;
        else if (option_matches(arg, "nounset") || strcmp(arg, "u") == 0) self->opt_nounset = false;
        else if (option_matches(arg, "noglob") || strcmp(arg, "f") == 0) self->opt_noglob = false;
        else if (option_matches(arg, "xtrace") || strcmp(arg, "x") == 0) self->opt_xtrace = false;
        else if (option_matches(arg, "allexport") || strcmp(arg, "a") == 0) self->opt_allexport = false;
        else if (option_matches(arg, "noclobber") || strcmp(arg, "C") == 0) self->opt_noclobber = false;
        else if (option_matches(arg, "sh_word_split") || option_matches(arg, "shwordsplit")) self->opt_sh_word_split = false;
        else if (option_matches(arg, "extended_glob") || option_matches(arg, "extendedglob")) self->opt_extended_glob = false;
        else if (option_matches(arg, "ksh_arrays") || option_matches(arg, "ksharrays")) self->opt_ksh_arrays = false;
        else if (option_matches(arg, "prompt_subst") || option_matches(arg, "promptsubst")) self->opt_prompt_subst = false;
        else {
            printf("\x1b[33mntzsh: unrecognized option: %s\x1b[0m\n", argv[i]);
            ret = 1;
        }
    }
    return ret;
}

int builtin_emulate(Shell *self, int argc, char **argv) {
    bool local_opts = false;
    const char *mode = NULL;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-') {
            if (strchr(argv[i], 'L') != NULL) local_opts = true;
        } else {
            mode = argv[i];
        }
    }
    if (local_opts && self->call_stack) {
        self->call_stack->saved_opts = true;
    }
    if (!mode) {
        if (!local_opts) {
            printf("emulate: mode is %s\n", self->opt_posix ? "sh (posix)" : "zsh");
        }
        return 0;
    }

    if (_stricmp(mode, "sh") == 0 || _stricmp(mode, "posix") == 0 || _stricmp(mode, "psox") == 0) {
        self->opt_posix = true;
        if (!local_opts) printf("\x1b[32m[emulate] POSIX (PSOX) mode enabled\x1b[0m\n");
    } else if (_stricmp(mode, "zsh") == 0) {
        self->opt_posix = false;
        self->opt_ksh_arrays = false;
        if (!local_opts) printf("\x1b[32m[emulate] Zsh mode enabled\x1b[0m\n");
    } else if (_stricmp(mode, "ksh") == 0 || _stricmp(mode, "bash") == 0) {
        self->opt_posix = false;
        self->opt_ksh_arrays = true;
        if (!local_opts) printf("\x1b[32m[emulate] %s mode enabled (0-based arrays)\x1b[0m\n", mode);
    } else {
        printf("\x1b[31memulate: unknown mode '%s'. Use 'sh' or 'zsh'.\x1b[0m\n", mode);
        return 1;
    }
    return 0;
}

int builtin_psox(Shell *self, int argc, char **argv) {
    if (argc < 2) {
        printf("PSOX (POSIX) mode is: %s\n", self->opt_posix ? "ON" : "OFF");
        return 0;
    }
    if (_stricmp(argv[1], "on") == 0 || strcmp(argv[1], "1") == 0) {
        self->opt_posix = true;
        printf("\x1b[32mPSOX mode: ON\x1b[0m\n");
    } else if (_stricmp(argv[1], "off") == 0 || strcmp(argv[1], "0") == 0) {
        self->opt_posix = false;
        printf("\x1b[32mPSOX mode: OFF\x1b[0m\n");
    } else {
        printf("Usage: psox [on | off]\n");
        return 1;
    }
    return 0;
}

int builtin_wt(Shell *self, int argc, char **argv) {
    (void)self;
    char wt_sess[64] = {0};
    DWORD has_wt = GetEnvironmentVariableA("WT_SESSION", wt_sess, sizeof(wt_sess));

    if (argc >= 2 && (strcmp(argv[1], "-s") == 0 || strcmp(argv[1], "--status") == 0)) {
        if (has_wt > 0 && has_wt < sizeof(wt_sess)) printf("Windows Terminal: ACTIVE (WT_SESSION=%s)\n", wt_sess);
        else printf("Windows Terminal: NOT DETECTED (Running in classic conhost or mintty)\n");
        return 0;
    }

    /* Launch in Windows Terminal */
    char self_exe[MAX_PATH];
    if (GetModuleFileNameA(NULL, self_exe, sizeof(self_exe)) == 0) {
        strcpy(self_exe, "zsh.exe");
    }

    char profile_param[MAX_PATH * 2 + 128];
    if (argc >= 2 && argv[1][0] != '-') {
        if (strchr(argv[1], '"') || strchr(self->cwd, '"')) {
            fprintf(stderr, "wt: invalid quote in profile or directory\n");
            return 1;
        }
        snprintf(profile_param, sizeof(profile_param), "-p \"%s\" -d \"%s\"", argv[1], self->cwd);
    } else {
        if (strchr(self->cwd, '"')) {
            fprintf(stderr, "wt: invalid quote in directory\n");
            return 1;
        }
        snprintf(profile_param, sizeof(profile_param), "-d \"%s\" \"%s\"", self->cwd, self_exe);
    }

    HINSTANCE hInst = ShellExecuteA(NULL, "open", "wt.exe", profile_param, NULL, SW_SHOWNORMAL);
    if ((INT_PTR)hInst <= 32) {
        /* Fallback: try wt without parameters */
        hInst = ShellExecuteA(NULL, "open", "wt.exe", NULL, NULL, SW_SHOWNORMAL);
        if ((INT_PTR)hInst <= 32) {
            fprintf(stderr, "wt: failed to launch Windows Terminal (wt.exe not found in PATH)\n");
            return 1;
        }
    }
    return 0;
}

int builtin_compdef(Shell *self, int argc, char **argv) {
    if (argc < 2) {
        printf("Defined completions (%d):\n", self->compdef_count);
        for (int i = 0; i < self->compdef_count; i++) {
            printf("  compdef %s: %s\n", self->compdefs[i].cmd, self->compdefs[i].words);
        }
        return 0;
    }

    if (strcmp(argv[1], "-d") == 0 && argc >= 3) {
        /* Delete completion */
        for (int i = 0; i < self->compdef_count; i++) {
            if (_stricmp(self->compdefs[i].cmd, argv[2]) == 0) {
                for (int j = i; j < self->compdef_count - 1; j++) {
                    self->compdefs[j] = self->compdefs[j + 1];
                }
                self->compdef_count--;
                return 0;
            }
        }
        return 0;
    }

    if (argc < 3) {
        /* Query completion for cmd */
        for (int i = 0; i < self->compdef_count; i++) {
            if (_stricmp(self->compdefs[i].cmd, argv[1]) == 0) {
                printf("%s\n", self->compdefs[i].words);
                return 0;
            }
        }
        fprintf(stderr, "compdef: no completions defined for %s\n", argv[1]);
        return 1;
    }

    if (argv[1][0] == '_') {
        char fn_spec[512];
        snprintf(fn_spec, sizeof(fn_spec), ":%s", argv[1]);
        for (int c = 2; c < argc; c++) {
            shell_set_compdef(self, argv[c], fn_spec);
        }
        return 0;
    }

    const char *target_cmd = argv[1];
    char word_list[512] = {0};
    for (int i = 2; i < argc; i++) {
        if (i > 2) strncat(word_list, " ", sizeof(word_list) - strlen(word_list) - 1);
        strncat(word_list, argv[i], sizeof(word_list) - strlen(word_list) - 1);
    }

    if (!shell_set_compdef(self, target_cmd, word_list)) {
        fprintf(stderr, "compdef: out of memory\n");
        return 1;
    }
    return 0;
}

int builtin_clear(Shell *self, int argc, char **argv) {
    (void)self;
    bool keep_scrollback = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-x") == 0) keep_scrollback = true;
        else if (strcmp(argv[i], "-T") == 0 && i + 1 < argc) i++;
    }
    if (keep_scrollback) printf("\x1b[2J\x1b[H");
    else printf("\x1b[2J\x1b[3J\x1b[H");
    fflush(stdout);
    return 0;
}

int builtin_registry(Shell *self, int argc, char **argv) {
    if (argc < 2) {
        printf("\x1b[31mUsage:\n"
               "  registry read <Hive\\Key> [ValueName]\n"
               "  registry write <Hive\\Key> <ValueName> <SZ|EXPAND_SZ|DWORD|QWORD|BINARY> <Data>\n"
               "  registry delete <Hive\\Key> <ValueName>\n"
               "  registry deletekey <Hive\\Key>\n"
               "  registry list <Hive\\Key>\x1b[0m\n");
        return 1;
    }

    const char *action = argv[1];
    if (strcmp(action, "read") == 0 && argc >= 3) {
        const char *val_name = (argc >= 4) ? argv[3] : NULL;
        return self->reg_mgr->vptr->read_value(self->reg_mgr, argv[2], val_name) ? 0 : 1;
    } else if (strcmp(action, "write") == 0 && argc >= 6) {
        char data_buf[NTZSH_MAX_INPUT] = {0};
        for (int i = 5; i < argc; i++) {
            strncat(data_buf, argv[i], sizeof(data_buf) - strlen(data_buf) - 1);
            if (i < argc - 1) strncat(data_buf, " ", sizeof(data_buf) - strlen(data_buf) - 1);
        }
        return self->reg_mgr->vptr->write_value(self->reg_mgr, argv[2], argv[3], argv[4], data_buf) ? 0 : 1;
    } else if (strcmp(action, "delete") == 0 && argc >= 4) {
        return self->reg_mgr->vptr->delete_value(self->reg_mgr, argv[2], argv[3]) ? 0 : 1;
    } else if (strcmp(action, "deletekey") == 0 && argc >= 3) {
        return self->reg_mgr->vptr->delete_key(self->reg_mgr, argv[2]) ? 0 : 1;
    } else if (strcmp(action, "list") == 0 && argc >= 3) {
        return self->reg_mgr->vptr->list_keys(self->reg_mgr, argv[2]) ? 0 : 1;
    }

    printf("\x1b[31mntzsh: invalid registry arguments. Run 'help registry'.\x1b[0m\n");
    return 1;
}

int builtin_trap(Shell *self, int argc, char **argv) {
    if (!self) return 1;
    if (argc == 1) {
        if (self->trap_exit) printf("trap -- '%s' EXIT\n", self->trap_exit);
        if (self->trap_int)  printf("trap -- '%s' INT\n", self->trap_int);
        if (self->trap_term) printf("trap -- '%s' TERM\n", self->trap_term);
        if (self->trap_hup)  printf("trap -- '%s' HUP\n", self->trap_hup);
        if (self->trap_quit) printf("trap -- '%s' QUIT\n", self->trap_quit);
        if (self->trap_err)  printf("trap -- '%s' ERR\n", self->trap_err);
        if (self->trap_usr1) printf("trap -- '%s' USR1\n", self->trap_usr1);
        if (self->trap_usr2) printf("trap -- '%s' USR2\n", self->trap_usr2);
        if (self->trap_alrm) printf("trap -- '%s' ALRM\n", self->trap_alrm);
        if (self->trap_chld) printf("trap -- '%s' CHLD\n", self->trap_chld);
        fflush(stdout);
        return 0;
    }

    const char *action = argv[1];
    bool is_reset = (strcmp(action, "-") == 0);

    for (int i = 2; i < argc; i++) {
        const char *sig = argv[i];
        if (_stricmp(sig, "EXIT") == 0 || strcmp(sig, "0") == 0) {
            free(self->trap_exit);
            self->trap_exit = is_reset ? NULL : _strdup(action);
        } else if (_stricmp(sig, "INT") == 0 || _stricmp(sig, "SIGINT") == 0 || strcmp(sig, "2") == 0) {
            free(self->trap_int);
            self->trap_int = is_reset ? NULL : _strdup(action);
        } else if (_stricmp(sig, "TERM") == 0 || _stricmp(sig, "SIGTERM") == 0 || strcmp(sig, "15") == 0) {
            free(self->trap_term);
            self->trap_term = is_reset ? NULL : _strdup(action);
        } else if (_stricmp(sig, "HUP") == 0 || _stricmp(sig, "SIGHUP") == 0 || strcmp(sig, "1") == 0) {
            free(self->trap_hup);
            self->trap_hup = is_reset ? NULL : _strdup(action);
        } else if (_stricmp(sig, "QUIT") == 0 || _stricmp(sig, "SIGQUIT") == 0 || strcmp(sig, "3") == 0) {
            free(self->trap_quit);
            self->trap_quit = is_reset ? NULL : _strdup(action);
        } else if (_stricmp(sig, "ERR") == 0) {
            free(self->trap_err);
            self->trap_err = is_reset ? NULL : _strdup(action);
        } else if (_stricmp(sig, "USR1") == 0 || _stricmp(sig, "SIGUSR1") == 0 || strcmp(sig, "10") == 0) {
            free(self->trap_usr1);
            self->trap_usr1 = is_reset ? NULL : _strdup(action);
        } else if (_stricmp(sig, "USR2") == 0 || _stricmp(sig, "SIGUSR2") == 0 || strcmp(sig, "12") == 0) {
            free(self->trap_usr2);
            self->trap_usr2 = is_reset ? NULL : _strdup(action);
        } else if (_stricmp(sig, "ALRM") == 0 || _stricmp(sig, "SIGALRM") == 0 || strcmp(sig, "14") == 0) {
            free(self->trap_alrm);
            self->trap_alrm = is_reset ? NULL : _strdup(action);
        } else if (_stricmp(sig, "CHLD") == 0 || _stricmp(sig, "SIGCHLD") == 0 || strcmp(sig, "20") == 0) {
            free(self->trap_chld);
            self->trap_chld = is_reset ? NULL : _strdup(action);
        }
    }
    return 0;
}


/* ========================================================================= */
/*                  POSIX VARIABLE & BUILTIN EXTENSIONS                      */
/* ========================================================================= */

static ShellVar *shell_var_find(Shell *self, const char *name) {
    if (!self || !name) return NULL;
    for (ShellVar *v = self->shell_vars; v; v = v->next) {
        if (strcmp(v->name, name) == 0) return v;
    }
    return NULL;
}

bool shell_var_is_readonly(Shell *self, const char *name) {
    ShellVar *v = shell_var_find(self, name);
    return v ? v->readonly : false;
}

bool shell_var_set_readonly(Shell *self, const char *name, const char *val) {
    if (!self || !name || !*name) return false;
    ShellVar *v = shell_var_find(self, name);
    if (v) {
        if (v->readonly && val != NULL) {
            fprintf(stderr, "ntzsh: %s: readonly variable\n", name);
            return false;
        }
        v->readonly = true;
        if (val != NULL) {
            free(v->val);
            v->val = _strdup(val);
            if (v->exported || self->opt_allexport) {
                v->exported = true;
                SetEnvironmentVariableA(name, val);
            }
        }
        return true;
    }
    char cur_buf[NTZSH_MAX_INPUT];
    const char *init_val = val;
    bool already_env = false;
    if (!init_val) {
        DWORD len = GetEnvironmentVariableA(name, cur_buf, sizeof(cur_buf));
        if (len > 0 && len < sizeof(cur_buf)) {
            init_val = cur_buf;
            already_env = true;
        } else if (GetLastError() == ERROR_SUCCESS) {
            init_val = "";
            already_env = true;
        }
    }
    v = (ShellVar *)calloc(1, sizeof(ShellVar));
    if (!v) return false;
    v->name = _strdup(name);
    v->val = init_val ? _strdup(init_val) : NULL;
    v->readonly = true;
    v->exported = already_env || self->opt_allexport;
    v->next = self->shell_vars;
    self->shell_vars = v;
    if (v->exported && init_val) SetEnvironmentVariableA(name, init_val);
    return true;
}

bool shell_var_set_scalar(Shell *self, const char *name, const char *val, bool force_export) {
    if (!self || !name || !*name) return false;
    ShellVar *v = shell_var_find(self, name);
    if (v && v->readonly) {
        fprintf(stderr, "ntzsh: %s: readonly variable\n", name);
        return false;
    }
    const char *sval = val ? val : "";
    /* If already in Win32 env, keep it exported per POSIX */
    char probe[4];
    bool in_env = (GetEnvironmentVariableA(name, probe, sizeof(probe)) > 0 || GetLastError() != ERROR_ENVVAR_NOT_FOUND);
    bool should_export = force_export || self->opt_allexport || (v && v->exported) || in_env;

    if (!v) {
        v = (ShellVar *)calloc(1, sizeof(ShellVar));
        if (!v) return false;
        v->name = _strdup(name);
        v->next = self->shell_vars;
        self->shell_vars = v;
    } else {
        free(v->val);
    }
    v->val = _strdup(sval);
    v->exported = should_export;
    if (should_export) {
        SetEnvironmentVariableA(name, sval);
    }
    if (strcmp(name, "LC_ALL") == 0 || strcmp(name, "LANG") == 0 ||
        strcmp(name, "LC_CTYPE") == 0 || strcmp(name, "LC_COLLATE") == 0 ||
        strcmp(name, "LC_NUMERIC") == 0) {
        const char *loc = (strcmp(sval, "C") == 0 || strcmp(sval, "POSIX") == 0) ? "C" : sval;
        if (strcmp(name, "LC_NUMERIC") == 0) {
            setlocale(LC_NUMERIC, loc);
        } else {
            int cat = (strcmp(name, "LC_CTYPE") == 0) ? LC_CTYPE :
                      (strcmp(name, "LC_COLLATE") == 0) ? LC_COLLATE : LC_ALL;
            setlocale(cat, loc);
            if (cat == LC_ALL) {
                char num_buf[64] = {0};
                if (GetEnvironmentVariableA("LC_NUMERIC", num_buf, sizeof(num_buf)) == 0) {
                    setlocale(LC_NUMERIC, "C");
                }
            }
        }
    }
    return true;
}

const char *shell_var_get_scalar(Shell *self, const char *name, char *buf, size_t buf_sz, bool *out_is_set) {
    if (out_is_set) *out_is_set = false;
    if (!name || !*name) return NULL;
    if (self) {
        const char *lval = local_var_get(self, name);
        if (lval) {
            if (out_is_set) *out_is_set = true;
            return lval;
        }
        ShellVar *v = shell_var_find(self, name);
        if (v && !v->exported && v->val) {
            if (out_is_set) *out_is_set = true;
            return v->val;
        }
    }
    if (buf && buf_sz > 0) {
        DWORD len = GetEnvironmentVariableA(name, buf, (DWORD)buf_sz);
        if (len > 0 && len < buf_sz) {
            if (out_is_set) *out_is_set = true;
            return buf;
        }
        if (len == 0 && GetLastError() == ERROR_SUCCESS) {
            buf[0] = '\0';
            if (out_is_set) *out_is_set = true;
            return buf;
        }
    }
    if (self) {
        ShellVar *v = shell_var_find(self, name);
        if (v && v->val) {
            if (out_is_set) *out_is_set = true;
            return v->val;
        }
    }
    return NULL;
}

bool shell_var_unset_scalar(Shell *self, const char *name) {
    if (!name || !*name) return false;
    if (self) {
        ShellVar *v = shell_var_find(self, name);
        if (v && v->readonly) {
            fprintf(stderr, "ntzsh: %s: readonly variable\n", name);
            return false;
        }
        ShellVar **pp = &self->shell_vars;
        while (*pp) {
            if (strcmp((*pp)->name, name) == 0) {
                ShellVar *dead = *pp;
                *pp = dead->next;
                free(dead->name);
                free(dead->val);
                free(dead);
                break;
            }
            pp = &(*pp)->next;
        }
    }
    SetEnvironmentVariableA(name, NULL);
    return true;
}

void shell_vars_destroy(Shell *self) {
    if (!self) return;
    ShellVar *v = self->shell_vars;
    while (v) {
        ShellVar *next = v->next;
        free(v->name);
        free(v->val);
        free(v);
        v = next;
    }
    self->shell_vars = NULL;
}

ShellVar *shell_vars_snapshot(Shell *self) {
    if (!self) return NULL;
    ShellVar *head = NULL, **tail = &head;
    for (ShellVar *v = self->shell_vars; v; v = v->next) {
        ShellVar *c = (ShellVar *)calloc(1, sizeof(ShellVar));
        if (!c) break;
        c->name = v->name ? _strdup(v->name) : NULL;
        c->val = v->val ? _strdup(v->val) : NULL;
        c->readonly = v->readonly;
        c->exported = v->exported;
        *tail = c;
        tail = &c->next;
    }
    return head;
}

void shell_vars_restore(Shell *self, ShellVar *snap) {
    if (!self) return;
    shell_vars_destroy(self);
    self->shell_vars = snap;
}

void shell_vars_print_posix(Shell *self, bool readonly_only) {
    if (self) {
        for (ShellVar *v = self->shell_vars; v; v = v->next) {
            if (readonly_only && !v->readonly) continue;
            if (!v->val) continue;
            if (readonly_only) printf("readonly %s='%s'\n", v->name, v->val);
            else printf("%s='%s'\n", v->name, v->val);
        }
    }
    if (!readonly_only) {
        char *env = GetEnvironmentStringsA();
        if (env) {
            for (char *p = env; *p; p += strlen(p) + 1) {
                if (*p == '=') continue;
                char *eq = strchr(p, '=');
                if (!eq) continue;
                *eq = '\0';
                if (!shell_var_find(self, p)) {
                    printf("%s='%s'\n", p, eq + 1);
                }
                *eq = '=';
            }
            FreeEnvironmentStringsA(env);
        }
    }
}

int builtin_shift(Shell *self, int argc, char **argv) {
    if (!self) return 1;
    int n = 1;
    if (argc > 1) {
        char *endp = NULL;
        long v = strtol(argv[1], &endp, 10);
        if (!argv[1][0] || (endp && *endp != '\0') || v < 0) {
            fprintf(stderr, "ntzsh: shift: %s: numeric argument required\n", argv[1]);
            return 1;
        }
        n = (int)v;
    }
    if (self->call_stack) {
        CallFrame *cf = self->call_stack;
        if (n > cf->argc) {
            fprintf(stderr, "ntzsh: shift: shift count out of range\n");
            return 1;
        }
        for (int i = 0; i < n; i++) free(cf->argv[i]);
        for (int i = 0; i < cf->argc - n; i++) cf->argv[i] = cf->argv[i + n];
        cf->argc -= n;
        if (cf->argv) cf->argv[cf->argc] = NULL;
        return 0;
    }
    if (n > self->script_argc) {
        fprintf(stderr, "ntzsh: shift: shift count out of range\n");
        return 1;
    }
    for (int i = 0; i < self->script_argc - n; i++) {
        if (self->script_argv_owned && i < n) free(self->script_argv[i]);
        self->script_argv[i] = self->script_argv[i + n];
    }
    self->script_argc -= n;
    if (self->script_argv) self->script_argv[self->script_argc] = NULL;
    return 0;
}

int builtin_readonly(Shell *self, int argc, char **argv) {
    if (!self) return 1;
    int idx = 1;
    if (idx < argc && strcmp(argv[idx], "-p") == 0) idx++;
    if (idx < argc && strcmp(argv[idx], "--") == 0) idx++;
    if (idx >= argc) {
        shell_vars_print_posix(self, true);
        return 0;
    }
    int ret = 0;
    for (int i = idx; i < argc; i++) {
        char *eq = strchr(argv[i], '=');
        if (eq) {
            *eq = '\0';
            if (!shell_var_set_readonly(self, argv[i], eq + 1)) ret = 1;
            *eq = '=';
        } else {
            if (!shell_var_set_readonly(self, argv[i], NULL)) ret = 1;
        }
    }
    return ret;
}

int builtin_umask(Shell *self, int argc, char **argv) {
    if (!self) return 1;
    bool symbolic = false;
    int idx = 1;
    if (idx < argc && strcmp(argv[idx], "-S") == 0) { symbolic = true; idx++; }
    if (idx >= argc) {
        int m = self->umask_val & 0777;
        if (symbolic) {
            int p = (~m) & 0777;
            printf("u=%s%s%s,g=%s%s%s,o=%s%s%s\n",
                   (p & 0400) ? "r" : "", (p & 0200) ? "w" : "", (p & 0100) ? "x" : "",
                   (p & 0040) ? "r" : "", (p & 0020) ? "w" : "", (p & 0010) ? "x" : "",
                   (p & 0004) ? "r" : "", (p & 0002) ? "w" : "", (p & 0001) ? "x" : "");
        } else {
            printf("%04o\n", m);
        }
        return 0;
    }
    char *endp = NULL;
    long val = strtol(argv[idx], &endp, 8);
    if (!argv[idx][0] || (endp && *endp != '\0') || val < 0 || val > 0777) {
        fprintf(stderr, "ntzsh: umask: %s: invalid octal mode\n", argv[idx]);
        return 1;
    }
    self->umask_val = (int)val;
    _umask((int)(val & 0600));
    return 0;
}

int builtin_times(Shell *self, int argc, char **argv) {
    (void)self; (void)argc; (void)argv;
    FILETIME ft_create, ft_exit, ft_kernel, ft_user;
    double user_s = 0.0, sys_s = 0.0;
    if (GetProcessTimes(GetCurrentProcess(), &ft_create, &ft_exit, &ft_kernel, &ft_user)) {
        ULARGE_INTEGER u, k;
        u.LowPart = ft_user.dwLowDateTime;   u.HighPart = ft_user.dwHighDateTime;
        k.LowPart = ft_kernel.dwLowDateTime; k.HighPart = ft_kernel.dwHighDateTime;
        user_s = (double)u.QuadPart / 10000000.0;
        sys_s  = (double)k.QuadPart / 10000000.0;
    }
    int um = (int)(user_s / 60.0), sm = (int)(sys_s / 60.0);
    printf("%dm%.3fs %dm%.3fs\n0m0.000s 0m0.000s\n",
           um, user_s - um * 60.0, sm, sys_s - sm * 60.0);
    return 0;
}

int builtin_hash(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc <= 1 || strcmp(argv[1], "-r") == 0) return 0;
    int ret = 0;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-') continue;
        if (!is_builtin(argv[i])) {
            char found[MAX_PATH];
            if (SearchPathA(NULL, argv[i], ".exe", sizeof(found), found, NULL) == 0 &&
                SearchPathA(NULL, argv[i], NULL, sizeof(found), found, NULL) == 0) {
                fprintf(stderr, "ntzsh: hash: %s: not found\n", argv[i]);
                ret = 1;
            }
        }
    }
    return ret;
}

int builtin_set(Shell *self, int argc, char **argv) {
    if (!self) return 1;
    if (argc == 1) {
        shell_vars_print_posix(self, false);
        return 0;
    }
    int idx = 1;
    bool set_pos = false;
    while (idx < argc) {
        const char *a = argv[idx];
        if (strcmp(a, "--") == 0) {
            set_pos = true;
            idx++;
            break;
        }
        if (strcmp(a, "-") == 0) {
            self->opt_xtrace = false;
            idx++;
            break;
        }
        if (a[0] == '-' || a[0] == '+') {
            bool val = (a[0] == '-');
            if (a[1] == 'o' && a[2] == '\0') {
                if (idx + 1 >= argc) {
                    return builtin_setopt(self, 1, argv);
                }
                char *one_arg[2] = { argv[0], NULL };
                char opt_buf[128];
                snprintf(opt_buf, sizeof(opt_buf), "%c%s", val ? '-' : '+', argv[++idx]);
                one_arg[1] = opt_buf;
                if (builtin_setopt(self, 2, one_arg) != 0) return 1;
                idx++;
                continue;
            }
            for (const char *p = a + 1; *p; p++) {
                if (*p == 'e') self->opt_errexit = val;
                else if (*p == 'u') self->opt_nounset = val;
                else if (*p == 'f') self->opt_noglob = val;
                else if (*p == 'x') self->opt_xtrace = val;
                else if (*p == 'a') self->opt_allexport = val;
                else if (*p == 'C') self->opt_noclobber = val;
                else {
                    fprintf(stderr, "ntzsh: set: %c%c: invalid option\n", a[0], *p);
                    return 1;
                }
            }
            idx++;
        } else {
            set_pos = true;
            break;
        }
    }
    if (set_pos) {
        int new_argc = argc - idx;
        if (self->call_stack) {
            CallFrame *cf = self->call_stack;
            for (int i = 0; i < cf->argc; i++) free(cf->argv[i]);
            free(cf->argv);
            cf->argv = new_argc > 0 ? (char **)calloc((size_t)(new_argc + 1), sizeof(char *)) : NULL;
            if (new_argc > 0 && !cf->argv) {
                cf->argc = 0;
                return 1;
            }
            cf->argc = new_argc;
            if (cf->argv) {
                for (int i = 0; i < new_argc; i++) cf->argv[i] = _strdup(argv[idx + i]);
            }
        } else {
            if (self->script_argv_owned && self->script_argv) {
                for (int i = 0; i < self->script_argc; i++) free(self->script_argv[i]);
                free(self->script_argv);
            }
            self->script_argv = new_argc > 0 ? (char **)calloc((size_t)(new_argc + 1), sizeof(char *)) : NULL;
            if (new_argc > 0 && !self->script_argv) {
                self->script_argc = 0;
                self->script_argv_owned = false;
                return 1;
            }
            self->script_argc = new_argc;
            self->script_argv_owned = (self->script_argv != NULL);
            if (self->script_argv) {
                for (int i = 0; i < new_argc; i++) self->script_argv[i] = _strdup(argv[idx + i]);
            }
        }
    }
    return 0;
}

int builtin_type(Shell *self, int argc, char **argv) {
    return builtin_which(self, argc, argv);
}

static int fc_resolve_index(HistoryManager *hm, const char *spec, int default_idx) {
    if (!hm || hm->count == 0) return -1;
    if (!spec || !*spec) return default_idx;
    char *endp = NULL;
    long v = strtol(spec, &endp, 10);
    if (endp && *endp == '\0') {
        if (v < 0) {
            long idx = (long)hm->count + v;
            if (idx < 0) idx = 0;
            if (idx >= (long)hm->count) idx = (long)hm->count - 1;
            return (int)idx;
        }
        long idx = (v > 0) ? (v - 1) : 0;
        if (idx >= (long)hm->count) idx = (long)hm->count - 1;
        return (int)idx;
    }
    size_t slen = strlen(spec);
    for (int i = (int)hm->count - 1; i >= 0; i--) {
        if (strncmp(hm->entries[i].line, spec, slen) == 0) return i;
    }
    return -1;
}

int builtin_fc(Shell *self, int argc, char **argv) {
    if (!self || !self->history_mgr) return 1;
    HistoryManager *hm = self->history_mgr;
    bool list_mode = false;
    bool no_nums = false;
    bool reverse = false;
    bool subst_mode = false;
    const char *editor = NULL;

    int idx = 1;
    while (idx < argc && argv[idx][0] == '-' && argv[idx][1] != '\0' && !isdigit((unsigned char)argv[idx][1])) {
        if (strcmp(argv[idx], "--") == 0) { idx++; break; }
        for (const char *p = argv[idx] + 1; *p; p++) {
            if (*p == 'l') list_mode = true;
            else if (*p == 'n') no_nums = true;
            else if (*p == 'r') reverse = true;
            else if (*p == 's') subst_mode = true;
            else if (*p == 'e' && idx + 1 < argc) { editor = argv[++idx]; break; }
            else {
                fprintf(stderr, "ntzsh: fc: invalid option: -%c\n", *p);
                return 1;
            }
        }
        idx++;
    }

    if (hm->count == 0) {
        fprintf(stderr, "ntzsh: fc: no history entries\n");
        return 1;
    }

    if (subst_mode) {
        const char *old_pat = NULL;
        const char *new_pat = NULL;
        char old_buf[256] = {0};
        if (idx < argc && strchr(argv[idx], '=') != NULL) {
            const char *eq = strchr(argv[idx], '=');
            size_t olen = (size_t)(eq - argv[idx]);
            if (olen >= sizeof(old_buf)) olen = sizeof(old_buf) - 1;
            memcpy(old_buf, argv[idx], olen);
            old_buf[olen] = '\0';
            old_pat = old_buf;
            new_pat = eq + 1;
            idx++;
        }
        int target = fc_resolve_index(hm, (idx < argc) ? argv[idx] : NULL, (int)hm->count - 1);
        if (target < 0 || target >= (int)hm->count) {
            fprintf(stderr, "ntzsh: fc: history specification out of range\n");
            return 1;
        }
        const char *cmd = hm->entries[target].line;
        char rewritten[NTZSH_MAX_INPUT];
        if (old_pat && old_pat[0]) {
            const char *hit = strstr(cmd, old_pat);
            if (hit) {
                size_t pre = (size_t)(hit - cmd);
                snprintf(rewritten, sizeof(rewritten), "%.*s%s%s", (int)pre, cmd, new_pat ? new_pat : "", hit + strlen(old_pat));
                cmd = rewritten;
            }
        }
        fprintf(stderr, "%s\n", cmd);
        return self->vptr->execute_line(self, cmd);
    }

    int def_first = list_mode ? ((hm->count > 16) ? (int)hm->count - 16 : 0) : (int)hm->count - 1;
    int first = fc_resolve_index(hm, (idx < argc) ? argv[idx] : NULL, def_first);
    int last = fc_resolve_index(hm, (idx + 1 < argc) ? argv[idx + 1] : NULL, (int)hm->count - 1);
    if (first < 0 || last < 0) {
        fprintf(stderr, "ntzsh: fc: history specification out of range\n");
        return 1;
    }
    if (first > last) { int tmp = first; first = last; last = tmp; reverse = !reverse; }

    if (list_mode) {
        if (!reverse) {
            for (int i = first; i <= last; i++) {
                if (no_nums) printf("\t%s\n", hm->entries[i].line);
                else printf("%d\t%s\n", i + 1, hm->entries[i].line);
            }
        } else {
            for (int i = last; i >= first; i--) {
                if (no_nums) printf("\t%s\n", hm->entries[i].line);
                else printf("%d\t%s\n", i + 1, hm->entries[i].line);
            }
        }
        return 0;
    }

    char tdir[MAX_PATH], tfile[MAX_PATH];
    if (GetTempPathA(sizeof(tdir), tdir) == 0 || GetTempFileNameA(tdir, "nfc", 0, tfile) == 0) return 1;
    FILE *fp = fopen(tfile, "w");
    if (!fp) { DeleteFileA(tfile); return 1; }
    for (int i = first; i <= last; i++) fprintf(fp, "%s\n", hm->entries[i].line);
    fclose(fp);

    char ed_buf[MAX_PATH] = {0};
    if (!editor) {
        bool is_set = false;
        const char *ev = shell_var_get_scalar(self, "FCEDIT", ed_buf, sizeof(ed_buf), &is_set);
        if (!is_set || !ev || !*ev) ev = shell_var_get_scalar(self, "EDITOR", ed_buf, sizeof(ed_buf), &is_set);
        editor = (is_set && ev && *ev) ? ev : "notepad.exe";
    }
    char ed_cmd[NTZSH_MAX_INPUT];
    snprintf(ed_cmd, sizeof(ed_cmd), "%s \"%s\"", editor, tfile);
    int rc = self->vptr->execute_line(self, ed_cmd);
    if (rc == 0) {
        FILE *rf = fopen(tfile, "r");
        if (rf) {
            char line[NTZSH_MAX_INPUT];
            while (fgets(line, sizeof(line), rf)) {
                size_t ll = strlen(line);
                while (ll > 0 && (line[ll - 1] == '\n' || line[ll - 1] == '\r')) line[--ll] = '\0';
                if (line[0]) rc = self->vptr->execute_line(self, line);
            }
            fclose(rf);
        }
    }
    DeleteFileA(tfile);
    return rc;
}

int builtin_newgrp(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc > 1 && strcmp(argv[1], "-l") != 0 && strcmp(argv[1], "-") != 0) {
        fprintf(stderr, "ntzsh: newgrp: Windows has no POSIX group switching (requested '%s')\n", argv[1]);
        return 1;
    }
    return 0;
}
