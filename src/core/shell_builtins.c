/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "shell_builtins.h"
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
        DWORD wait_res = WaitForSingleObject(hStdin, timeout_sec * 1000);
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
    if (array_var) {
        local_var_set(self, array_var, line_buf);
        SetEnvironmentVariableA(array_var, line_buf);
        return 0;
    }

    if (var_count <= 0) {
        local_var_set(self, "REPLY", line_buf);
        SetEnvironmentVariableA("REPLY", line_buf);
        return 0;
    }

    char ifs_buf[64] = " \t\n";
    DWORD ifs_len = GetEnvironmentVariableA("IFS", ifs_buf, sizeof(ifs_buf));
    if (ifs_len == 0 || ifs_len >= sizeof(ifs_buf)) {
        strcpy(ifs_buf, " \t\n");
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

    char optind_env[32];
    if (GetEnvironmentVariableA("OPTIND", optind_env, sizeof(optind_env)) > 0) {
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

    char c = cur_arg[self->optpos];
    if (c == '\0') {
        self->optind++;
        self->optpos = 1;
        return builtin_getopts(self, argc, argv);
    }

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
            char saved_fmt[256];
            strncpy(saved_fmt, self->prompt_format, sizeof(saved_fmt) - 1);
            saved_fmt[sizeof(saved_fmt) - 1] = '\0';
            strncpy(self->prompt_format, src, sizeof(self->prompt_format) - 1);
            self->prompt_format[sizeof(self->prompt_format) - 1] = '\0';
            shell_format_prompt(self, formatted, sizeof(formatted));
            strncpy(self->prompt_format, saved_fmt, sizeof(self->prompt_format) - 1);
            size_t flen = strlen(formatted);
            if (flen > 0 && formatted[flen - 1] == ' ') formatted[flen - 1] = '\0';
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
    (void)self;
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

    for (int i = arg_idx; i < argc; i++) {
        char *arg = argv[i];
        if (unexport) {
            char *eq = strchr(arg, '=');
            if (eq) *eq = '\0';
            SetEnvironmentVariableA(arg, NULL);
        } else {
            char *eq = strchr(arg, '=');
            if (eq) {
                *eq = '\0';
                SetEnvironmentVariableA(arg, eq + 1);
                *eq = '=';
            } else if (i + 1 < argc && strchr(argv[i + 1], '=') == NULL) {
                SetEnvironmentVariableA(arg, argv[i + 1]);
                i++;
            } else {
                char check_buf[4];
                if (GetEnvironmentVariableA(arg, check_buf, sizeof(check_buf)) == 0) {
                    SetEnvironmentVariableA(arg, "");
                }
            }
        }
    }
    return 0;
}

int builtin_unset(Shell *self, int argc, char **argv) {
    (void)self;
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

    if (!is_func) {
        for (int i = arg_idx; i < argc; i++) SetEnvironmentVariableA(argv[i], NULL);
    }
    return 0;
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

    fseek(fp, 0, SEEK_END);
    long fsize = ftell(fp);
    fseek(fp, 0, SEEK_SET);

    char *script_text = (char *)malloc(fsize + 1);
    if (!script_text) { fclose(fp); return 1; }
    fread(script_text, 1, fsize, fp);
    script_text[fsize] = '\0';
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
        else if (option_matches(arg, "extended_glob") || option_matches(arg, "extendedglob")) self->opt_extended_glob = !turn_off;
        else if (option_matches(arg, "ksh_arrays") || option_matches(arg, "ksharrays")) self->opt_ksh_arrays = !turn_off;
        else if (option_matches(arg, "prompt_subst") || option_matches(arg, "promptsubst")) self->opt_prompt_subst = !turn_off;
        else if (option_matches(arg, "interactive")) { /* Always interactive */ }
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
    char wt_sess[64];
    DWORD has_wt = GetEnvironmentVariableA("WT_SESSION", wt_sess, sizeof(wt_sess));

    if (argc >= 2 && (strcmp(argv[1], "-s") == 0 || strcmp(argv[1], "--status") == 0)) {
        if (has_wt > 0) printf("Windows Terminal: ACTIVE (WT_SESSION=%s)\n", wt_sess);
        else printf("Windows Terminal: NOT DETECTED (Running in classic conhost or mintty)\n");
        return 0;
    }

    /* Launch in Windows Terminal */
    char self_exe[MAX_PATH];
    if (GetModuleFileNameA(NULL, self_exe, sizeof(self_exe)) == 0) {
        strcpy(self_exe, "zsh.exe");
    }

    char profile_param[MAX_PATH + 64];
    if (argc >= 2 && argv[1][0] != '-') {
        /* Profile name or command specified */
        snprintf(profile_param, sizeof(profile_param), "-p \"%s\" -d \"%s\"", argv[1], self->cwd);
    } else {
        /* Launch ntzsh profile or default in cwd */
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
        }
    }
    return 0;
}
