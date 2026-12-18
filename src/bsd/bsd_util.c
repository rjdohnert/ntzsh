/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "bsd_builtins.h"
#include "bsd_regex.h"
#include "../core/shell.h"
#include "../core/zsh_omz.h"
#include "../path/path_utils.h"

#include <windows.h>
#include <wincrypt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdbool.h>
#include <time.h>

/* ========================================================================= */
/*                                1. MKTEMP                                  */
/* ========================================================================= */

int cmd_mktemp(Shell *self, int argc, char **argv) {
    (void)self;
    bool make_dir = false; /* -d */
    bool quiet = false;    /* -q */
    bool dry_run = false;  /* -u */
    const char *prefix = "tmp";
    const char *template_str = NULL;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-d") == 0) make_dir = true;
        else if (strcmp(arg, "-q") == 0) quiet = true;
        else if (strcmp(arg, "-u") == 0) dry_run = true;
        else if (strcmp(arg, "-t") == 0 && i + 1 < argc) prefix = argv[++i];
        else if (arg[0] != '-') template_str = arg;
    }

    char temp_dir[MAX_PATH];
    if (!GetTempPathA(sizeof(temp_dir), temp_dir)) {
        strcpy(temp_dir, ".");
    }

    char final_path[MAX_PATH];
    char win32_path[MAX_PATH];
    DWORD pid = GetCurrentProcessId();
    LARGE_INTEGER qpc;
    QueryPerformanceCounter(&qpc);
    unsigned long long rng = ((unsigned long long)qpc.QuadPart << 16) ^ GetTickCount64() ^ ((unsigned long long)pid << 32) ^ (uintptr_t)&pid;

    for (int attempt = 0; attempt < 100; attempt++) {
        rng ^= rng << 13;
        rng ^= rng >> 7;
        rng ^= rng << 17;
        unsigned int r = (unsigned int)(rng & 0xFFFFFFu);

        if (template_str) {
            snprintf(final_path, sizeof(final_path), "%s", template_str);
            char *xs = strstr(final_path, "XXXXXX");
            if (xs) {
                char hexbuf[7];
                snprintf(hexbuf, sizeof(hexbuf), "%06x", r);
                memcpy(xs, hexbuf, 6);
            }
        } else {
            snprintf(final_path, sizeof(final_path), "%s%s.%lu.%06x", temp_dir, prefix, pid, r);
        }

        path_to_win32(final_path, win32_path, sizeof(win32_path));
        if (dry_run) break;

        if (make_dir) {
            if (CreateDirectoryA(win32_path, NULL)) break;
            if (GetLastError() != ERROR_ALREADY_EXISTS || attempt == 99) {
                if (!quiet) fprintf(stderr, "mktemp: cannot create directory %s\n", final_path);
                return 1;
            }
        } else {
            HANDLE hFile = CreateFileA(win32_path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
            if (hFile != INVALID_HANDLE_VALUE) {
                CloseHandle(hFile);
                break;
            }
            if (GetLastError() != ERROR_FILE_EXISTS || attempt == 99) {
                if (!quiet) fprintf(stderr, "mktemp: cannot create file %s\n", final_path);
                return 1;
            }
        }
    }

    char posix_out[MAX_PATH];
    path_to_unix(final_path, posix_out, sizeof(posix_out));
    printf("%s\n", posix_out);
    fflush(stdout);
    return 0;
}


/* ========================================================================= */

/* ========================================================================= */
/*                               2. REALPATH                                 */
/* ========================================================================= */

int cmd_realpath(Shell *self, int argc, char **argv) {
    (void)self;
    bool quiet = false;
    char *paths[64];
    int path_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-q") == 0) quiet = true;
        else if (arg[0] != '-') {
            if (path_count < 64) paths[path_count++] = (char *)arg;
        }
    }

    if (path_count == 0) paths[path_count++] = ".";

    int ret = 0;
    for (int i = 0; i < path_count; i++) {
        char win32_path[MAX_PATH];
        path_to_win32(paths[i], win32_path, sizeof(win32_path));

        char full_win32[MAX_PATH];
        if (GetFullPathNameA(win32_path, sizeof(full_win32), full_win32, NULL) == 0) {
            if (!quiet) fprintf(stderr, "realpath: %s: No such file or directory\n", paths[i]);
            ret = 1;
            continue;
        }

        char posix[MAX_PATH];
        path_to_unix(full_win32, posix, sizeof(posix));
        printf("%s\n", posix);
    }

    fflush(stdout);
    return ret;
}

/* ========================================================================= */
/*                          3. WHICH & WHEREIS                               */
/* ========================================================================= */

static bool is_core_builtin(const char *name) {
    if (!name) return false;
    if (is_bsd_builtin_name(name)) return true;
    static const char *core[] = {
        "cd", "pwd", "echo", "cat", "export", "unset",
        "alias", "unalias", "which", "history",
        "source", ".", "setopt", "unsetopt", "emulate", "psox",
        "registry", "clear", "help", "exit",
        "jobs", "fg", "bg", "stop", "wait",
        "pushd", "popd", "dirs", "bindkey",
        "local", "typeset", "return", "break", "continue", "trap", "read", "getopts", "set",
        "dir", "copy", "del", "erase", "cls", "type", "move", "ren", "rename",
        "md", "mkdir", "rd", "rmdir", "ver", "vol", "assoc", "ftype", "attrib", NULL
    };
    for (int i = 0; core[i]; i++) {
        if (_stricmp(name, core[i]) == 0) return true;
    }
    return false;
}

int cmd_which(Shell *self, int argc, char **argv) {
    if (argc < 2) return 1;

    bool all = false;
    char *names[64];
    int name_count = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-a") == 0) all = true;
        else if (argv[i][0] != '-') {
            if (name_count < 64) names[name_count++] = argv[i];
        }
    }

    static const char *exts[] = { "", ".exe", ".cmd", ".bat", ".com", NULL };
    const char *path_env = getenv("PATH");

    int found_any = 0;
    for (int n = 0; n < name_count; n++) {
        const char *target = names[n];
        bool found = false;

        /* Check Alias */
        if (self) {
            const char *al = shell_resolve_alias(self, target);
            if (al) {
                printf("%s: aliased to %s\n", target, al);
                found = true;
                found_any++;
                if (!all) continue;
            }
        }

        /* Check Builtin */
        if (is_core_builtin(target)) {
            printf("%s: shell built-in command\n", target);
            found = true;
            found_any++;
            if (!all) continue;
        }

        /* Check current directory first */
        for (int e = 0; exts[e]; e++) {
            char candidate[MAX_PATH];
            snprintf(candidate, sizeof(candidate), "%s%s", target, exts[e]);
            DWORD attr = GetFileAttributesA(candidate);
            if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
                char full[MAX_PATH], posix[MAX_PATH];
                GetFullPathNameA(candidate, sizeof(full), full, NULL);
                path_to_unix(full, posix, sizeof(posix));
                printf("%s\n", posix);
                found = true;
                found_any++;
                if (!all) break;
            }
        }
        if (found && !all) continue;

        if (!path_env) continue;

        char path_copy[32768];
        strncpy(path_copy, path_env, sizeof(path_copy) - 1);
        path_copy[sizeof(path_copy) - 1] = '\0';

        char *token = strtok(path_copy, ";");
        while (token) {
            for (int e = 0; exts[e]; e++) {
                char candidate[MAX_PATH];
                snprintf(candidate, sizeof(candidate), "%s\\%s%s", token, target, exts[e]);
                DWORD attr = GetFileAttributesA(candidate);
                if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
                    char full[MAX_PATH], posix[MAX_PATH];
                    GetFullPathNameA(candidate, sizeof(full), full, NULL);
                    path_to_unix(full, posix, sizeof(posix));
                    printf("%s\n", posix);
                    found = true;
                    found_any++;
                    if (!all) break;
                }
            }
            if (found && !all) break;
            token = strtok(NULL, ";");
        }
    }

    fflush(stdout);
    return (found_any > 0) ? 0 : 1;
}

int cmd_whereis(Shell *self, int argc, char **argv) {
    return cmd_which(self, argc, argv);
}

/* ========================================================================= */
/*                                4. UUIDGEN                                 */
/* ========================================================================= */

int cmd_uuidgen(Shell *self, int argc, char **argv) {
    (void)self;
    int count = 1;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-n") == 0 && i + 1 < argc) count = atoi(argv[++i]);
        else if (strcmp(argv[i], "-1") == 0) count = 1;
    }
    if (count <= 0) count = 1;

    HCRYPTPROV hProv = 0;
    CryptAcquireContextA(&hProv, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT | CRYPT_SILENT);

    for (int i = 0; i < count; i++) {
        BYTE b[16];
        if (hProv) {
            CryptGenRandom(hProv, sizeof(b), b);
        } else {
            for (int j = 0; j < 16; j++) b[j] = (BYTE)(rand() & 0xFF);
        }
        b[6] = (BYTE)((b[6] & 0x0F) | 0x40); /* Version 4 */
        b[8] = (BYTE)((b[8] & 0x3F) | 0x80); /* RFC 4122 Variant */

        printf("%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x\n",
               b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7],
               b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
    }

    if (hProv) CryptReleaseContext(hProv, 0);
    fflush(stdout);
    return 0;
}


/* ========================================================================= */

/* ========================================================================= */
/*                                5. MKFIFO                                  */
/* ========================================================================= */

int cmd_mkfifo(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) {
        fprintf(stderr, "usage: mkfifo [-m mode] fifo_name ...\n");
        return 1;
    }

    int ret = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-m") == 0 && i + 1 < argc) { i++; continue; }
        if (argv[i][0] == '-') continue;

        const char *name = argv[i];
        char pipe_name[MAX_PATH];
        if (strncmp(name, "\\\\.\\pipe\\", 9) == 0) {
            strncpy(pipe_name, name, sizeof(pipe_name) - 1);
            pipe_name[sizeof(pipe_name) - 1] = '\0';
        } else {
            snprintf(pipe_name, sizeof(pipe_name), "\\\\.\\pipe\\%s", name);
        }

        HANDLE hPipe = CreateNamedPipeA(
            pipe_name,
            PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_NOWAIT,
            1, 4096, 4096, 0, NULL
        );

        if (hPipe == INVALID_HANDLE_VALUE) {
            /* Create filesystem node placeholder if pipe namespace isn't accessed directly */
            char win32_path[MAX_PATH];
            path_to_win32(name, win32_path, sizeof(win32_path));
            FILE *fp = fopen(win32_path, "wb");
            if (fp) fclose(fp);
            else {
                fprintf(stderr, "mkfifo: %s: Cannot create FIFO\n", name);
                ret = 1;
            }
        } else {
            /* Pipe created successfully */
            CloseHandle(hPipe);
        }
    }
    return ret;
}

/* ========================================================================= */
/*                                  6. NL                                    */
/* ========================================================================= */

int cmd_nl(Shell *self, int argc, char **argv) {
    (void)self;
    char body_style = 't'; /* 't' (non-empty), 'a' (all), 'n' (none) */
    int width = 6;
    const char *sep = "\t";
    int start_num = 1;
    const char *in_file = NULL;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-b") == 0 && i + 1 < argc) body_style = argv[++i][0];
        else if (strcmp(arg, "-w") == 0 && i + 1 < argc) width = atoi(argv[++i]);
        else if (strcmp(arg, "-s") == 0 && i + 1 < argc) sep = argv[++i];
        else if (strcmp(arg, "-v") == 0 && i + 1 < argc) start_num = atoi(argv[++i]);
        else if (arg[0] != '-') in_file = arg;
    }

    FILE *fp = stdin;
    if (in_file && strcmp(in_file, "-") != 0) {
        char win32_path[MAX_PATH];
        path_to_win32(in_file, win32_path, sizeof(win32_path));
        fp = fopen(win32_path, "r");
        if (!fp) {
            fprintf(stderr, "nl: %s: No such file or directory\n", in_file);
            return 1;
        }
    }

    int line_num = start_num;
    char line[NTZSH_MAX_INPUT];
    while (fgets(line, sizeof(line), fp)) {
        size_t len = strlen(line);
        if (len > 0 && line[len - 1] == '\n') line[--len] = '\0';
        if (len > 0 && line[len - 1] == '\r') line[--len] = '\0';

        bool number_it = false;
        if (body_style == 'a') number_it = true;
        else if (body_style == 't') number_it = (len > 0);

        if (number_it) {
            printf("%*d%s%s\n", width, line_num++, sep, line);
        } else {
            printf("%*s%s%s\n", width, "", sep, line);
        }
    }

    if (fp != stdin) fclose(fp);
    fflush(stdout);
    return 0;
}


/* ========================================================================= */

/* ========================================================================= */
/*                                 7. REV                                    */
/* ========================================================================= */

int cmd_rev(Shell *self, int argc, char **argv) {
    (void)self;
    char *files[64];
    int file_count = 0;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] != '-') {
            if (file_count < 64) files[file_count++] = argv[i];
        }
    }
    if (file_count == 0) files[file_count++] = "-";

    for (int f = 0; f < file_count; f++) {
        FILE *fp = (strcmp(files[f], "-") == 0) ? stdin : NULL;
        if (!fp) {
            char win32_path[MAX_PATH];
            path_to_win32(files[f], win32_path, sizeof(win32_path));
            fp = fopen(win32_path, "r");
            if (!fp) continue;
        }

        char line[NTZSH_MAX_INPUT];
        while (fgets(line, sizeof(line), fp)) {
            size_t len = strlen(line);
            if (len > 0 && line[len - 1] == '\n') line[--len] = '\0';
            if (len > 0 && line[len - 1] == '\r') line[--len] = '\0';
            for (size_t i = 0; i < len / 2; i++) {
                char tmp = line[i];
                line[i] = line[len - 1 - i];
                line[len - 1 - i] = tmp;
            }
            printf("%s\n", line);
        }
        if (fp != stdin) fclose(fp);
    }
    fflush(stdout);
    return 0;
}


/* ========================================================================= */

/* ========================================================================= */
/*                                 8. FMT                                    */
/* ========================================================================= */

int cmd_fmt(Shell *self, int argc, char **argv) {
    (void)self;
    int goal_width = 72;
    const char *in_file = NULL;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '-' && isdigit((unsigned char)arg[1])) goal_width = atoi(arg + 1);
        else if (strcmp(arg, "-w") == 0 && i + 1 < argc) goal_width = atoi(argv[++i]);
        else if (arg[0] != '-') in_file = arg;
    }

    FILE *fp = stdin;
    if (in_file && strcmp(in_file, "-") != 0) {
        char win32_path[MAX_PATH];
        path_to_win32(in_file, win32_path, sizeof(win32_path));
        fp = fopen(win32_path, "r");
        if (!fp) return 1;
    }

    char word[512];
    int col = 0;
    while (fscanf(fp, "%511s", word) == 1) {
        int wlen = (int)strlen(word);
        if (col == 0) {
            printf("%s", word);
            col = wlen;
        } else if (col + 1 + wlen <= goal_width) {
            printf(" %s", word);
            col += 1 + wlen;
        } else {
            printf("\n%s", word);
            col = wlen;
        }
    }
    if (col > 0) printf("\n");

    if (fp != stdin) fclose(fp);
    fflush(stdout);
    return 0;
}


/* ========================================================================= */

/* ========================================================================= */
/*                                9. LOOK                                    */
/* ========================================================================= */

int cmd_look(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) {
        fprintf(stderr, "usage: look [-f] string [file ...]\n");
        return 1;
    }

    bool ignore_case = false;
    const char *string = NULL;
    const char *file = NULL;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-f") == 0 || strcmp(arg, "-df") == 0) ignore_case = true;
        else if (!string) string = arg;
        else if (!file) file = arg;
    }

    if (!string) return 1;

    FILE *fp = NULL;
    if (file) {
        char win32_path[MAX_PATH];
        path_to_win32(file, win32_path, sizeof(win32_path));
        fp = fopen(win32_path, "r");
    } else {
        /* Standard wordlist or fallback */
        fp = fopen("C:\\Windows\\System32\\drivers\\etc\\hosts", "r");
    }

    if (!fp) return 1;

    size_t slen = strlen(string);
    char line[NTZSH_MAX_INPUT];
    int matches = 0;

    while (fgets(line, sizeof(line), fp)) {
        size_t len = strlen(line);
        if (len > 0 && line[len - 1] == '\n') line[--len] = '\0';
        if (len > 0 && line[len - 1] == '\r') line[--len] = '\0';

        bool hit = false;
        if (ignore_case) hit = (_strnicmp(line, string, slen) == 0);
        else hit = (strncmp(line, string, slen) == 0);

        if (hit) {
            printf("%s\n", line);
            matches++;
        }
    }

    fclose(fp);
    fflush(stdout);
    return (matches > 0) ? 0 : 1;
}

/* ========================================================================= */
/*                                10. JOT                                    */
/* ========================================================================= */

int cmd_jot(Shell *self, int argc, char **argv) {
    (void)self;
    bool random_gen = false;
    const char *sep = "\n";
    int reps = 100;
    double begin = 1.0;
    double end = 100.0;
    double step = 1.0;
    int pos_args[4];
    int pos_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-r") == 0) random_gen = true;
        else if (strcmp(arg, "-s") == 0 && i + 1 < argc) sep = argv[++i];
        else if (arg[0] != '-') {
            if (pos_count < 4) pos_args[pos_count++] = i;
        }
    }

    if (pos_count >= 1) reps = atoi(argv[pos_args[0]]);
    if (pos_count >= 2) begin = strtod(argv[pos_args[1]], NULL);
    if (pos_count >= 3) end = strtod(argv[pos_args[2]], NULL);
    if (pos_count >= 4) step = strtod(argv[pos_args[3]], NULL);
    else if (reps > 1) step = (end - begin) / (double)(reps - 1);

    if (random_gen) {
        for (int i = 0; i < reps; i++) {
            double range = (end - begin) + 1.0;
            double val = begin + ((double)rand() / (double)RAND_MAX) * range;
            if (i > 0) printf("%s", sep);
            printf("%.0f", val);
        }
    } else {
        double cur = begin;
        for (int i = 0; i < reps; i++) {
            if (i > 0) printf("%s", sep);
            if ((long long)cur == cur) printf("%.0f", cur);
            else printf("%g", cur);
            cur += step;
        }
    }
    printf("\n");
    fflush(stdout);
    return 0;
}


/* ========================================================================= */

/* ========================================================================= */
/*                                11. JOIN                                   */
/* ========================================================================= */

int cmd_join(Shell *self, int argc, char **argv) {
    (void)self;
    int f1_field = 1;
    int f2_field = 1;
    char delim = ' ';

    char *files[2] = {NULL, NULL};
    int file_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-1") == 0 && i + 1 < argc) f1_field = atoi(argv[++i]);
        else if (strcmp(arg, "-2") == 0 && i + 1 < argc) f2_field = atoi(argv[++i]);
        else if (strcmp(arg, "-t") == 0 && i + 1 < argc) delim = argv[++i][0];
        else if (arg[0] != '-') {
            if (file_count < 2) files[file_count++] = (char *)arg;
        }
    }

    if (file_count < 2) {
        fprintf(stderr, "usage: join [-1 field] [-2 field] [-t char] file1 file2\n");
        return 1;
    }

    char wpath1[MAX_PATH], wpath2[MAX_PATH];
    path_to_win32(files[0], wpath1, sizeof(wpath1));
    path_to_win32(files[1], wpath2, sizeof(wpath2));

    FILE *fp1 = fopen(wpath1, "r");
    FILE *fp2 = fopen(wpath2, "r");
    if (!fp1 || !fp2) {
        if (fp1) fclose(fp1);
        if (fp2) fclose(fp2);
        return 1;
    }

    /* Read lines from file2 into memory */
    char (*f2_lines)[256] = malloc(1024 * sizeof(*f2_lines));
    char *l1 = (char *)malloc(NTZSH_MAX_INPUT);
    char *l1_copy = (char *)malloc(NTZSH_MAX_INPUT);
    if (!f2_lines || !l1 || !l1_copy) {
        free(f2_lines);
        free(l1);
        free(l1_copy);
        fclose(fp1);
        fclose(fp2);
        return 1;
    }
    int f2_count = 0;
    char lbuf[256];
    while (f2_count < 1024 && fgets(lbuf, sizeof(lbuf), fp2)) {
        size_t len = strlen(lbuf);
        if (len > 0 && lbuf[len - 1] == '\n') lbuf[--len] = '\0';
        if (len > 0 && lbuf[len - 1] == '\r') lbuf[--len] = '\0';
        strncpy(f2_lines[f2_count], lbuf, sizeof(f2_lines[0]) - 1);
        f2_lines[f2_count][sizeof(f2_lines[0]) - 1] = '\0';
        f2_count++;
    }
    fclose(fp2);

    char dstr[2] = { delim, '\0' };
    const char *delims = (delim == ' ') ? " \t" : dstr;
    while (fgets(l1, NTZSH_MAX_INPUT, fp1)) {
        size_t len = strlen(l1);
        if (len > 0 && l1[len - 1] == '\n') l1[--len] = '\0';
        if (len > 0 && l1[len - 1] == '\r') l1[--len] = '\0';

        strncpy(l1_copy, l1, NTZSH_MAX_INPUT - 1);
        l1_copy[NTZSH_MAX_INPUT - 1] = '\0';
        char *tok1 = strtok(l1_copy, delims);
        char k1[128] = {0};
        int c = 1;
        while (tok1) {
            if (c == f1_field) { strncpy(k1, tok1, sizeof(k1) - 1); break; }
            tok1 = strtok(NULL, delims);
            c++;
        }

        for (int j = 0; j < f2_count; j++) {
            char l2_copy[256];
            strncpy(l2_copy, f2_lines[j], sizeof(l2_copy) - 1);
            l2_copy[sizeof(l2_copy) - 1] = '\0';
            char *tok2 = strtok(l2_copy, delims);
            char k2[128] = {0};
            int c2 = 1;
            while (tok2) {
                if (c2 == f2_field) { strncpy(k2, tok2, sizeof(k2) - 1); break; }
                tok2 = strtok(NULL, delims);
                c2++;
            }

            if (strcmp(k1, k2) == 0 && k1[0] != '\0') {
                printf("%s %s\n", l1, f2_lines[j]);
            }
        }
    }

    free(f2_lines);
    free(l1);
    free(l1_copy);
    fclose(fp1);
    fflush(stdout);
    return 0;
}


/* ========================================================================= */

/* ========================================================================= */
/*                                8. TSORT                                   */
/* ========================================================================= */

#define MAX_TSORT_NODES 1024

typedef struct TSortNode {
    char name[128];
    int in_degree;
} TSortNode;

typedef struct TSortEdge {
    int from;
    int to;
} TSortEdge;

static int tsort_find_node(TSortNode *nodes, int *node_count, const char *name) {
    for (int i = 0; i < *node_count; i++) {
        if (strcmp(nodes[i].name, name) == 0) return i;
    }
    if (*node_count < MAX_TSORT_NODES) {
        int idx = (*node_count)++;
        strncpy(nodes[idx].name, name, sizeof(nodes[idx].name) - 1);
        nodes[idx].name[sizeof(nodes[idx].name) - 1] = '\0';
        nodes[idx].in_degree = 0;
        return idx;
    }
    return -1;
}

int cmd_tsort(Shell *self, int argc, char **argv) {
    (void)self;
    FILE *fp = stdin;
    if (argc > 1 && strcmp(argv[1], "-") != 0) {
        char win32_path[MAX_PATH];
        path_to_win32(argv[1], win32_path, sizeof(win32_path));
        fp = fopen(win32_path, "r");
        if (!fp) {
            fprintf(stderr, "tsort: cannot open %s\n", argv[1]);
            return 1;
        }
    }

    TSortNode *nodes = (TSortNode *)calloc(MAX_TSORT_NODES, sizeof(TSortNode));
    int node_count = 0;
    TSortEdge *edges = (TSortEdge *)calloc(MAX_TSORT_NODES * 4, sizeof(TSortEdge));
    int edge_count = 0;
    bool *removed = (bool *)calloc(MAX_TSORT_NODES, sizeof(bool));
    if (!nodes || !edges || !removed) {
        free(nodes);
        free(edges);
        free(removed);
        if (fp != stdin) fclose(fp);
        return 1;
    }

    char tok1[128], tok2[128];
    while (fscanf(fp, "%127s", tok1) == 1) {
        if (fscanf(fp, "%127s", tok2) != 1) {
            fprintf(stderr, "tsort: odd number of tokens in input\n");
            free(nodes);
            free(edges);
            free(removed);
            if (fp != stdin) fclose(fp);
            return 1;
        }
        int u = tsort_find_node(nodes, &node_count, tok1);
        int v = tsort_find_node(nodes, &node_count, tok2);
        if (u >= 0 && v >= 0 && u != v) {
            if (edge_count < MAX_TSORT_NODES * 4) {
                edges[edge_count].from = u;
                edges[edge_count].to = v;
                edge_count++;
                nodes[v].in_degree++;
            }
        }
    }
    if (fp != stdin) fclose(fp);

    /* Kahn's topological sort */
    int outputted = 0;

    while (outputted < node_count) {
        int found = -1;
        for (int i = 0; i < node_count; i++) {
            if (!removed[i] && nodes[i].in_degree == 0) {
                found = i;
                break;
            }
        }
        if (found == -1) {
            /* Cycle detected; pick first unremoved node to make forward progress */
            for (int i = 0; i < node_count; i++) {
                if (!removed[i]) {
                    fprintf(stderr, "tsort: cycle in data: %s\n", nodes[i].name);
                    found = i;
                    break;
                }
            }
        }

        printf("%s\n", nodes[found].name);
        removed[found] = true;
        outputted++;

        for (int e = 0; e < edge_count; e++) {
            if (edges[e].from == found) {
                nodes[edges[e].to].in_degree--;
            }
        }
    }

    free(nodes);
    free(edges);
    free(removed);
    fflush(stdout);
    return 0;
}


/* ========================================================================= */

/* ========================================================================= */
/*                                9. COLRM                                   */
/* ========================================================================= */

int cmd_colrm(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) {
        fprintf(stderr, "colrm: usage: colrm start [stop]\n");
        return 1;
    }
    int start = atoi(argv[1]);
    int stop = (argc > 2) ? atoi(argv[2]) : -1;

    char line[NTZSH_MAX_INPUT];
    while (fgets(line, sizeof(line), stdin)) {
        int col = 1;
        for (const char *p = line; *p; p++) {
            if (*p == '\n' || *p == '\r') {
                putchar(*p);
                continue;
            }
            if (col >= start && (stop == -1 || col <= stop)) {
                /* remove / skip character */
            } else {
                putchar(*p);
            }
            if (*p == '\t') {
                col = (col + 8) & ~7;
            } else {
                col++;
            }
        }
    }
    fflush(stdout);
    return 0;
}


/* ========================================================================= */

/* ========================================================================= */
/*                                10. LAM                                    */
/* ========================================================================= */

int cmd_lam(Shell *self, int argc, char **argv) {
    (void)self;
    const char *sep = "\t";
    char *files[64];
    int file_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-s") == 0 && i + 1 < argc) {
            sep = argv[++i];
        } else if (arg[0] != '-') {
            if (file_count < 64) files[file_count++] = (char *)arg;
        }
    }

    if (file_count == 0) {
        fprintf(stderr, "lam: usage: lam [-s sep] file ...\n");
        return 1;
    }

    FILE *fps[64];
    for (int i = 0; i < file_count; i++) {
        if (strcmp(files[i], "-") == 0) {
            fps[i] = stdin;
        } else {
            char win32_path[MAX_PATH];
            path_to_win32(files[i], win32_path, sizeof(win32_path));
            fps[i] = fopen(win32_path, "r");
            if (!fps[i]) {
                fprintf(stderr, "lam: cannot open %s\n", files[i]);
                for (int j = 0; j < i; j++) if (fps[j] != stdin) fclose(fps[j]);
                return 1;
            }
        }
    }

    bool active = true;
    char (*lines)[NTZSH_MAX_INPUT] = calloc((size_t)file_count, NTZSH_MAX_INPUT);
    if (!lines) {
        for (int i = 0; i < file_count; i++) {
            if (fps[i] && fps[i] != stdin) fclose(fps[i]);
        }
        return 1;
    }

    while (active) {
        active = false;
        for (int i = 0; i < file_count; i++) {
            lines[i][0] = '\0';
            if (fps[i] && fgets(lines[i], NTZSH_MAX_INPUT, fps[i])) {
                active = true;
                size_t l = strlen(lines[i]);
                while (l > 0 && (lines[i][l - 1] == '\r' || lines[i][l - 1] == '\n')) {
                    lines[i][--l] = '\0';
                }
            }
        }
        if (!active) break;

        for (int i = 0; i < file_count; i++) {
            printf("%s", lines[i]);
            if (i < file_count - 1) printf("%s", sep);
        }
        printf("\n");
    }

    free(lines);
    for (int i = 0; i < file_count; i++) {
        if (fps[i] && fps[i] != stdin) fclose(fps[i]);
    }
    fflush(stdout);
    return 0;
}


/* ========================================================================= */

/* ========================================================================= */
/*                                11. LOCKF                                  */
/* ========================================================================= */

int cmd_lockf(Shell *self, int argc, char **argv) {
    bool wait_lock = true;   /* default blocks */
    bool silent = false;
    int timeout_sec = 0;
    int arg_idx = 1;

    while (arg_idx < argc && argv[arg_idx][0] == '-') {
        if (strcmp(argv[arg_idx], "-k") == 0) wait_lock = true;
        else if (strcmp(argv[arg_idx], "-s") == 0) silent = true;
        else if (strcmp(argv[arg_idx], "-t") == 0 && arg_idx + 1 < argc) {
            timeout_sec = atoi(argv[++arg_idx]);
            wait_lock = false;
        }
        arg_idx++;
    }

    if (arg_idx + 1 >= argc) {
        fprintf(stderr, "lockf: usage: lockf [-k] [-s] [-t secs] lockfile utility [args ...]\n");
        return 1;
    }

    const char *lock_file = argv[arg_idx++];
    char win32_lock[MAX_PATH];
    path_to_win32(lock_file, win32_lock, sizeof(win32_lock));

    HANDLE hFile = CreateFileA(win32_lock, GENERIC_READ | GENERIC_WRITE,
                               FILE_SHARE_READ | FILE_SHARE_WRITE,
                               NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) {
        if (!silent) fprintf(stderr, "lockf: cannot open lockfile: %s\n", lock_file);
        return 1;
    }

    OVERLAPPED ov;
    memset(&ov, 0, sizeof(ov));

    DWORD flags = LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY;

    ULONGLONG start_t = GetTickCount64();
    bool locked = false;

    while (!self || self->running) {
        if (LockFileEx(hFile, flags, 0, 1, 0, &ov)) {
            locked = true;
            break;
        }
        if (wait_lock) {
            Sleep(50);
            continue;
        }
        if (timeout_sec > 0 && (GetTickCount64() - start_t) < (ULONGLONG)timeout_sec * 1000) {
            Sleep(50);
            continue;
        }
        break;
    }

    if (!locked) {
        if (!silent) fprintf(stderr, "lockf: %s: already locked\n", lock_file);
        CloseHandle(hFile);
        return 1;
    }

    /* Execute the protected command */
    char cmdline[NTZSH_MAX_INPUT * 2] = {0};
    size_t clen = 0;
    for (int i = arg_idx; i < argc; i++) {
        if (!bsd_append_shell_arg(cmdline, sizeof(cmdline), &clen, argv[i], i > arg_idx)) break;
    }

    int ret = (self && self->vptr) ? self->vptr->execute_line(self, cmdline) : 1;

    UnlockFile(hFile, 0, 0, 1, 0);
    CloseHandle(hFile);
    return ret;
}

/* ========================================================================= */
/*                                12. BANNER                                 */
/* ========================================================================= */

int cmd_banner(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) {
        fprintf(stderr, "banner: usage: banner string ...\n");
        return 1;
    }

    char message[256] = {0};
    for (int i = 1; i < argc; i++) {
        if (i > 1) strncat(message, " ", sizeof(message) - strlen(message) - 1);
        strncat(message, argv[i], sizeof(message) - strlen(message) - 1);
    }

    /* High-impact 5x7 block font for uppercase ASCII letters & digits */
    static const char *font5x7[][7] = {
        [' '] = { "     ", "     ", "     ", "     ", "     ", "     ", "     " },
        ['A'] = { "  #  ", " # # ", "#   #", "#####", "#   #", "#   #", "#   #" },
        ['B'] = { "#### ", "#   #", "#### ", "#   #", "#   #", "#   #", "#### " },
        ['C'] = { " ####", "#    ", "#    ", "#    ", "#    ", "#    ", " ####" },
        ['D'] = { "#### ", "#   #", "#   #", "#   #", "#   #", "#   #", "#### " },
        ['E'] = { "#####", "#    ", "#### ", "#    ", "#    ", "#    ", "#####" },
        ['F'] = { "#####", "#    ", "#### ", "#    ", "#    ", "#    ", "#    " },
        ['G'] = { " ####", "#    ", "#    ", "#####", "#   #", "#   #", " ####" },
        ['H'] = { "#   #", "#   #", "#####", "#   #", "#   #", "#   #", "#   #" },
        ['I'] = { "#####", "  #  ", "  #  ", "  #  ", "  #  ", "  #  ", "#####" },
        ['J'] = { "  ###", "    #", "    #", "    #", "#   #", "#   #", " ### " },
        ['K'] = { "#   #", "#  # ", "###  ", "#  # ", "#   #", "#   #", "#   #" },
        ['L'] = { "#    ", "#    ", "#    ", "#    ", "#    ", "#    ", "#####" },
        ['M'] = { "#   #", "## ##", "# # #", "#   #", "#   #", "#   #", "#   #" },
        ['N'] = { "#   #", "##  #", "# # #", "#  ##", "#   #", "#   #", "#   #" },
        ['O'] = { " ### ", "#   #", "#   #", "#   #", "#   #", "#   #", " ### " },
        ['P'] = { "#### ", "#   #", "#### ", "#    ", "#    ", "#    ", "#    " },
        ['Q'] = { " ### ", "#   #", "#   #", "# # #", "#  ##", " ####", "    #" },
        ['R'] = { "#### ", "#   #", "#### ", "#  # ", "#   #", "#   #", "#   #" },
        ['S'] = { " ####", "#    ", " ### ", "    #", "    #", "#   #", "#### " },
        ['T'] = { "#####", "  #  ", "  #  ", "  #  ", "  #  ", "  #  ", "  #  " },
        ['U'] = { "#   #", "#   #", "#   #", "#   #", "#   #", "#   #", " ### " },
        ['V'] = { "#   #", "#   #", "#   #", "#   #", " # # ", " # # ", "  #  " },
        ['W'] = { "#   #", "#   #", "#   #", "# # #", "# # #", "## ##", "#   #" },
        ['X'] = { "#   #", " # # ", "  #  ", "  #  ", " # # ", "#   #", "#   #" },
        ['Y'] = { "#   #", " # # ", "  #  ", "  #  ", "  #  ", "  #  ", "  #  " },
        ['Z'] = { "#####", "    #", "   # ", "  #  ", " #   ", "#    ", "#####" },
        ['0'] = { " ### ", "#  ##", "# # #", "##  #", "#   #", "#   #", " ### " },
        ['1'] = { "  #  ", " ##  ", "  #  ", "  #  ", "  #  ", "  #  ", " ### " },
        ['2'] = { " ### ", "#   #", "    #", "  ## ", " #   ", "#    ", "#####" },
        ['3'] = { "#### ", "    #", "  ## ", "    #", "    #", "#   #", "#### " },
        ['4'] = { "   # ", "  ## ", " # # ", "#  # ", "#####", "   # ", "   # " },
        ['5'] = { "#####", "#    ", "#### ", "    #", "    #", "#   #", "#### " },
        ['6'] = { " ### ", "#    ", "#### ", "#   #", "#   #", "#   #", " ### " },
        ['7'] = { "#####", "    #", "   # ", "  #  ", "  #  ", "  #  ", "  #  " },
        ['8'] = { " ### ", "#   #", " ### ", "#   #", "#   #", "#   #", " ### " },
        ['9'] = { " ### ", "#   #", "#   #", " ####", "    #", "    #", " ### " },
        ['!'] = { "  #  ", "  #  ", "  #  ", "  #  ", "  #  ", "     ", "  #  " },
        ['-'] = { "     ", "     ", "     ", "#####", "     ", "     ", "     " },
        ['.'] = { "     ", "     ", "     ", "     ", "     ", "  ## ", "  ## " },
        [':'] = { "     ", "  ## ", "  ## ", "     ", "  ## ", "  ## ", "     " }
    };

    size_t mlen = strlen(message);
    for (int row = 0; row < 7; row++) {
        for (size_t i = 0; i < mlen; i++) {
            unsigned char c = (unsigned char)toupper((unsigned char)message[i]);
            if (c < sizeof(font5x7) / sizeof(font5x7[0]) && font5x7[c][row]) {
                printf("%s  ", font5x7[c][row]);
            } else {
                printf("       ");
            }
        }
        printf("\n");
    }

    fflush(stdout);
    return 0;
}


/* ========================================================================= */
/*                    12. PBCOPY & PBPASTE (BSD DARWIN)                      */
/* ========================================================================= */

/*
 * Named secondary pasteboards emulated in memory.
 * 'general' maps directly to the global Windows Clipboard (CF_UNICODETEXT).
 * When running in restricted security contexts (e.g. headless sandbox) where
 * OpenClipboard/SetClipboardData returns ERROR_ACCESS_DENIED, a persistent
 * user temporary clipboard backing file is seamlessly used as fallback.
 * 'ruler', 'find', 'font' store specific named buffers in process memory.
 */
static char *g_pboard_ruler = NULL;
static char *g_pboard_find = NULL;
static char *g_pboard_font = NULL;

static void set_named_pboard(const char *name, const char *data) {
    char **target = NULL;
    if (_stricmp(name, "ruler") == 0) target = &g_pboard_ruler;
    else if (_stricmp(name, "find") == 0) target = &g_pboard_find;
    else if (_stricmp(name, "font") == 0) target = &g_pboard_font;

    if (target) {
        if (*target) free(*target);
        *target = _strdup(data ? data : "");
    }
}

static const char *get_named_pboard(const char *name) {
    if (_stricmp(name, "ruler") == 0) return g_pboard_ruler ? g_pboard_ruler : "";
    if (_stricmp(name, "find") == 0) return g_pboard_find ? g_pboard_find : "";
    if (_stricmp(name, "font") == 0) return g_pboard_font ? g_pboard_font : "";
    return "";
}

static void get_shared_fallback_clip_path(char *out_path, size_t max_len) {
    char tmp[MAX_PATH];
    DWORD len = GetTempPathA(sizeof(tmp), tmp);
    if (len == 0 || len >= sizeof(tmp)) {
        strcpy(tmp, "C:\\Temp\\");
    }
    const char *user = getenv("USERNAME");
    if (!user || !*user) user = "default";
    snprintf(out_path, max_len, "%sntzsh_shared_clipboard_%s.txt", tmp, user);
}

int cmd_pbcopy(Shell *self, int argc, char **argv) {
    (void)self;
    const char *pboard = "general";

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-help") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("Usage: pbcopy [-help] [-pboard {general | ruler | find | font}]\n");
            return 0;
        } else if (strcmp(argv[i], "-pboard") == 0) {
            if (i + 1 < argc) {
                pboard = argv[++i];
                if (_stricmp(pboard, "general") != 0 &&
                    _stricmp(pboard, "ruler") != 0 &&
                    _stricmp(pboard, "find") != 0 &&
                    _stricmp(pboard, "font") != 0) {
                    fprintf(stderr, "pbcopy: unknown pasteboard '%s'\n", pboard);
                    return 1;
                }
            } else {
                fprintf(stderr, "pbcopy: option requires an argument -- pboard\n");
                return 1;
            }
        } else {
            fprintf(stderr, "pbcopy: invalid option -- '%s'\n", argv[i]);
            return 1;
        }
    }

    /* Read all data from standard input */
    size_t cap = 4096;
    size_t len = 0;
    char *buf = (char *)malloc(cap);
    if (!buf) return 1;

    size_t nread = 0;
    while ((nread = fread(buf + len, 1, cap - len - 1, stdin)) > 0) {
        len += nread;
        if (cap - len <= 1024) {
            if (cap > SIZE_MAX / 2) { free(buf); return 1; }
            cap *= 2;
            char *newbuf = (char *)realloc(buf, cap);
            if (!newbuf) {
                free(buf);
                return 1;
            }
            buf = newbuf;
        }
    }
    buf[len] = '\0';

    if (_stricmp(pboard, "general") != 0) {
        set_named_pboard(pboard, buf);
        free(buf);
        return 0;
    }

    /* Target is the Windows System Clipboard (CF_UNICODETEXT) */
    int wlen = MultiByteToWideChar(CP_UTF8, 0, buf, (int)len, NULL, 0);
    if (wlen <= 0) {
        wlen = MultiByteToWideChar(CP_ACP, 0, buf, (int)len, NULL, 0);
    }

    HGLOBAL hGlobal = GlobalAlloc(GMEM_MOVEABLE, (wlen + 1) * sizeof(WCHAR));
    if (hGlobal) {
        WCHAR *wbuf = (WCHAR *)GlobalLock(hGlobal);
        if (wbuf) {
            if (MultiByteToWideChar(CP_UTF8, 0, buf, (int)len, wbuf, wlen) <= 0) {
                MultiByteToWideChar(CP_ACP, 0, buf, (int)len, wbuf, wlen);
            }
            wbuf[wlen] = L'\0';
            GlobalUnlock(hGlobal);

            bool opened = false;
            for (int retry = 0; retry < 5; retry++) {
                if (OpenClipboard(NULL)) {
                    opened = true;
                    break;
                }
                Sleep(10);
            }

            if (opened) {
                EmptyClipboard();
                if (SetClipboardData(CF_UNICODETEXT, hGlobal)) {
                    CloseClipboard();
                    free(buf);
                    return 0;
                }
                CloseClipboard();
            }
            GlobalFree(hGlobal);
        } else {
            GlobalFree(hGlobal);
        }
    }

    /* Fallback: persistent shared temporary file for restricted/headless sandbox environments */
    char fpath[MAX_PATH];
    get_shared_fallback_clip_path(fpath, sizeof(fpath));
    FILE *fp = fopen(fpath, "wb");
    if (fp) {
        fwrite(buf, 1, len, fp);
        fclose(fp);
        free(buf);
        return 0;
    }

    free(buf);
    fprintf(stderr, "pbcopy: unable to set clipboard data\n");
    return 1;
}

int cmd_pbpaste(Shell *self, int argc, char **argv) {
    (void)self;
    const char *pboard = "general";
    const char *prefer = "txt";

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-help") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("Usage: pbpaste [-help] [-pboard {general | ruler | find | font}] [-Prefer {txt | rtf | ps}]\n");
            return 0;
        } else if (strcmp(argv[i], "-pboard") == 0) {
            if (i + 1 < argc) {
                pboard = argv[++i];
                if (_stricmp(pboard, "general") != 0 &&
                    _stricmp(pboard, "ruler") != 0 &&
                    _stricmp(pboard, "find") != 0 &&
                    _stricmp(pboard, "font") != 0) {
                    fprintf(stderr, "pbpaste: unknown pasteboard '%s'\n", pboard);
                    return 1;
                }
            } else {
                fprintf(stderr, "pbpaste: option requires an argument -- pboard\n");
                return 1;
            }
        } else if (strcmp(argv[i], "-Prefer") == 0 || strcmp(argv[i], "-prefer") == 0) {
            if (i + 1 < argc) {
                prefer = argv[++i];
                if (_stricmp(prefer, "txt") != 0 &&
                    _stricmp(prefer, "ascii") != 0 &&
                    _stricmp(prefer, "rtf") != 0 &&
                    _stricmp(prefer, "ps") != 0) {
                    fprintf(stderr, "pbpaste: unknown format preference '%s'\n", prefer);
                    return 1;
                }
            } else {
                fprintf(stderr, "pbpaste: option requires an argument -- Prefer\n");
                return 1;
            }
        } else {
            fprintf(stderr, "pbpaste: invalid option -- '%s'\n", argv[i]);
            return 1;
        }
    }

    if (_stricmp(pboard, "general") != 0) {
        const char *val = get_named_pboard(pboard);
        if (val && *val) {
            fputs(val, stdout);
            fflush(stdout);
        }
        return 0;
    }

    bool opened = false;
    for (int retry = 0; retry < 5; retry++) {
        if (OpenClipboard(NULL)) {
            opened = true;
            break;
        }
        Sleep(10);
    }

    if (opened) {
        if (_stricmp(prefer, "rtf") == 0) {
            UINT cf_rtf = RegisterClipboardFormatA("Rich Text Format");
            if (cf_rtf && IsClipboardFormatAvailable(cf_rtf)) {
                HANDLE hData = GetClipboardData(cf_rtf);
                if (hData) {
                    const char *rtf_data = (const char *)GlobalLock(hData);
                    if (rtf_data) {
                        fputs(rtf_data, stdout);
                        GlobalUnlock(hData);
                        CloseClipboard();
                        fflush(stdout);
                        return 0;
                    }
                }
            }
        }

        if (IsClipboardFormatAvailable(CF_UNICODETEXT)) {
            HANDLE hData = GetClipboardData(CF_UNICODETEXT);
            if (hData) {
                const WCHAR *wdata = (const WCHAR *)GlobalLock(hData);
                if (wdata) {
                    int u8len = WideCharToMultiByte(CP_UTF8, 0, wdata, -1, NULL, 0, NULL, NULL);
                    if (u8len > 0) {
                        char *u8buf = (char *)malloc(u8len);
                        if (u8buf) {
                            WideCharToMultiByte(CP_UTF8, 0, wdata, -1, u8buf, u8len, NULL, NULL);
                            fputs(u8buf, stdout);
                            free(u8buf);
                            GlobalUnlock(hData);
                            CloseClipboard();
                            fflush(stdout);
                            return 0;
                        }
                    }
                    GlobalUnlock(hData);
                }
            }
        } else if (IsClipboardFormatAvailable(CF_TEXT)) {
            HANDLE hData = GetClipboardData(CF_TEXT);
            if (hData) {
                const char *cdata = (const char *)GlobalLock(hData);
                if (cdata) {
                    fputs(cdata, stdout);
                    GlobalUnlock(hData);
                    CloseClipboard();
                    fflush(stdout);
                    return 0;
                }
            }
        }

        CloseClipboard();
    }

    /* Fallback: check shared fallback clipboard file */
    char fpath[MAX_PATH];
    get_shared_fallback_clip_path(fpath, sizeof(fpath));
    FILE *fp = fopen(fpath, "rb");
    if (fp) {
        char chunk[4096];
        size_t n = 0;
        while ((n = fread(chunk, 1, sizeof(chunk), fp)) > 0) {
            fwrite(chunk, 1, n, stdout);
        }
        fclose(fp);
        fflush(stdout);
        return 0;
    }

    fflush(stdout);
    return 0;
}


/* ========================================================================= */
/*                              16. TEST & [ & [[                            */
/* ========================================================================= */

static bool eval_test_range(Shell *self, char **argv, int start, int end, bool is_double_bracket) {
    if (start > end) return false;

    /* Handle lowest-precedence logical OR (-o / ||) */
    for (int i = start + 1; i < end; i++) {
        if (strcmp(argv[i], "-o") == 0 || (is_double_bracket && strcmp(argv[i], "||") == 0)) {
            return eval_test_range(self, argv, start, i - 1, is_double_bracket) ||
                   eval_test_range(self, argv, i + 1, end, is_double_bracket);
        }
    }
    /* Handle logical AND (-a / &&) */
    for (int i = start + 1; i < end; i++) {
        if (strcmp(argv[i], "-a") == 0 || (is_double_bracket && strcmp(argv[i], "&&") == 0)) {
            return eval_test_range(self, argv, start, i - 1, is_double_bracket) &&
                   eval_test_range(self, argv, i + 1, end, is_double_bracket);
        }
    }

    int idx = start;
    bool invert = false;
    if (idx <= end && strcmp(argv[idx], "!") == 0) {
        invert = true;
        idx++;
    }

    int remaining = end - idx + 1;
    if (remaining <= 0) return invert ? true : false;

    bool result = false;

    if (remaining == 1) {
        /* Single arg: true if non-empty */
        result = (argv[idx] && argv[idx][0] != '\0');
    } else if (remaining == 2) {
        const char *op = argv[idx];
        const char *target = argv[idx + 1];
        char win32_path[MAX_PATH];
        path_to_win32(target, win32_path, sizeof(win32_path));
        DWORD attr = GetFileAttributesA(win32_path);

        if (strcmp(op, "-f") == 0) {
            result = (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY));
        } else if (strcmp(op, "-d") == 0) {
            result = (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY));
        } else if (strcmp(op, "-e") == 0 || strcmp(op, "-a") == 0) {
            result = (attr != INVALID_FILE_ATTRIBUTES);
        } else if (strcmp(op, "-s") == 0) {
            WIN32_FILE_ATTRIBUTE_DATA fad;
            if (GetFileAttributesExA(win32_path, GetFileExInfoStandard, &fad)) {
                result = (fad.nFileSizeLow > 0 || fad.nFileSizeHigh > 0);
            }
        } else if (strcmp(op, "-z") == 0) {
            result = (target == NULL || target[0] == '\0');
        } else if (strcmp(op, "-n") == 0) {
            result = (target != NULL && target[0] != '\0');
        } else if (strcmp(op, "-L") == 0 || strcmp(op, "-h") == 0) {
            result = (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_REPARSE_POINT));
        } else if (strcmp(op, "-r") == 0) {
            result = (attr != INVALID_FILE_ATTRIBUTES);
        } else if (strcmp(op, "-w") == 0) {
            result = (attr != INVALID_FILE_ATTRIBUTES &&
                      ((attr & FILE_ATTRIBUTE_DIRECTORY) || !(attr & FILE_ATTRIBUTE_READONLY)));
        } else if (strcmp(op, "-x") == 0) {
            if (attr != INVALID_FILE_ATTRIBUTES) {
                if (attr & FILE_ATTRIBUTE_DIRECTORY) {
                    result = true;
                } else {
                    const char *dot = strrchr(win32_path, '.');
                    if (dot && (_stricmp(dot, ".exe") == 0 || _stricmp(dot, ".com") == 0 ||
                                _stricmp(dot, ".bat") == 0 || _stricmp(dot, ".cmd") == 0 ||
                                _stricmp(dot, ".ps1") == 0)) {
                        result = true;
                    } else {
                        wchar_t wpath[MAX_PATH];
                        if (path_utf8_to_wide(win32_path, wpath, MAX_PATH)) {
                            FILE *xf = _wfopen(wpath, L"rb");
                            if (xf) {
                                unsigned char hdr[5] = {0};
                                size_t n = fread(hdr, 1, 5, xf);
                                if (n >= 2 && ((hdr[0] == 'M' && hdr[1] == 'Z') ||
                                               (hdr[0] == '#' && hdr[1] == '!'))) {
                                    result = true;
                                } else if (n == 5 && hdr[0] == 0xEF && hdr[1] == 0xBB &&
                                           hdr[2] == 0xBF && hdr[3] == '#' && hdr[4] == '!') {
                                    result = true;
                                }
                                fclose(xf);
                            }
                        }
                    }
                }
            }
        }
    } else if (remaining >= 3) {
        const char *left = argv[idx];
        const char *op = argv[idx + 1];
        const char *right = argv[idx + 2];

        if (strcmp(op, "=") == 0 || strcmp(op, "==") == 0) {
            if (is_double_bracket && (strchr(right, '*') || strchr(right, '?'))) {
                /* Pattern / glob matching */
                result = zsh_glob_match_pattern(right, left);
            } else {
                result = (strcmp(left, right) == 0);
            }
        } else if (strcmp(op, "!=") == 0) {
            result = (strcmp(left, right) != 0);
        } else if (strcmp(op, "-eq") == 0) {
            result = (atoll(left) == atoll(right));
        } else if (strcmp(op, "-ne") == 0) {
            result = (atoll(left) != atoll(right));
        } else if (strcmp(op, "-lt") == 0) {
            result = (atoll(left) < atoll(right));
        } else if (strcmp(op, "-le") == 0) {
            result = (atoll(left) <= atoll(right));
        } else if (strcmp(op, "-gt") == 0) {
            result = (atoll(left) > atoll(right));
        } else if (strcmp(op, "-ge") == 0) {
            result = (atoll(left) >= atoll(right));
        } else if (is_double_bracket && strcmp(op, "=~") == 0) {
            regex_t rx;
            regmatch_t pm[10];
            if (bsd_regcomp(&rx, right, REG_EXTENDED) == 0) {
                if (bsd_regexec(&rx, left, 10, pm, 0) == 0) {
                    result = true;
                    if (pm[0].rm_so >= 0 && pm[0].rm_eo >= pm[0].rm_so) {
                        size_t mlen = (size_t)(pm[0].rm_eo - pm[0].rm_so);
                        char *mbuf = (char *)malloc(mlen + 1);
                        if (mbuf) {
                            memcpy(mbuf, left + pm[0].rm_so, mlen);
                            mbuf[mlen] = '\0';
                            SetEnvironmentVariableA("MATCH", mbuf);
                            free(mbuf);
                        }
                    }
                    char *groups[9] = {0};
                    int gcnt = 0;
                    for (int g = 1; g < 10 && g <= (int)rx.re_nsub; g++) {
                        if (pm[g].rm_so >= 0 && pm[g].rm_eo >= pm[g].rm_so) {
                            size_t glen = (size_t)(pm[g].rm_eo - pm[g].rm_so);
                            groups[gcnt] = (char *)malloc(glen + 1);
                            if (groups[gcnt]) {
                                memcpy(groups[gcnt], left + pm[g].rm_so, glen);
                                groups[gcnt][glen] = '\0';
                                gcnt++;
                            }
                        } else {
                            groups[gcnt++] = _strdup("");
                        }
                    }
                    if (self) zsh_array_set(self, "match", gcnt, groups, false);
                    for (int g = 0; g < gcnt; g++) free(groups[g]);
                } else {
                    result = false;
                }
                bsd_regfree(&rx);
            } else {
                result = (strstr(left, right) != NULL);
            }
        }
    }

    return invert ? !result : result;
}

static bool eval_test_expr(Shell *self, int argc, char **argv, bool is_double_bracket) {
    if (argc <= 1) return false;
    int end = argc - 1;
    if (is_double_bracket) {
        if (strcmp(argv[end], "]]") == 0) end--;
    } else {
        if (strcmp(argv[end], "]") == 0) end--;
    }
    return eval_test_range(self, argv, 1, end, is_double_bracket);
}

int cmd_test(Shell *self, int argc, char **argv) {
    bool ok = eval_test_expr(self, argc, argv, false);
    return ok ? 0 : 1;
}

int cmd_bracket(Shell *self, int argc, char **argv) {
    bool ok = eval_test_expr(self, argc, argv, false);
    return ok ? 0 : 1;
}

int cmd_double_bracket(Shell *self, int argc, char **argv) {
    bool ok = eval_test_expr(self, argc, argv, true);
    return ok ? 0 : 1;
}
