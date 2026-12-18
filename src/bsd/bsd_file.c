/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "bsd_builtins.h"
#include "../core/shell.h"
#include "../core/shell_utils.h"
#include "../path/path_utils.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include <stdbool.h>

/* ========================================================================= */
/*                                1. LS                                      */
/* ========================================================================= */

typedef struct LsEntry {
    char name[MAX_PATH];
    unsigned long long size;
    DWORD attr;
    FILETIME mtime;
    bool is_dir;
    bool is_exe;
    bool is_link;
    bool is_archive;
    bool is_media;
    bool is_doc;
} LsEntry;

typedef struct LsOptions {
    bool long_fmt;      /* -l */
    bool all;           /* -a */
    bool almost_all;    /* -A */
    bool human_readable;/* -h */
    bool one_per_line;  /* -1 */
    bool classify;      /* -F */
    bool slash_dir;     /* -p */
    bool recursive;     /* -R */
    bool dir_only;      /* -d */
    bool sort_time;     /* -t */
    bool sort_size;     /* -S */
    bool reverse;       /* -r */
    bool color;         /* -G / --color */
} LsOptions;

static const LsOptions *g_ls_opt = NULL;

static int get_ls_terminal_width(void) {
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (GetConsoleScreenBufferInfo(hOut, &csbi)) {
        int w = csbi.srWindow.Right - csbi.srWindow.Left + 1;
        if (w > 10) return w;
        if (csbi.dwSize.X > 10) return csbi.dwSize.X;
    }
    return 80;
}

static int ls_compare(const void *a, const void *b) {
    const LsEntry *ea = (const LsEntry *)a;
    const LsEntry *eb = (const LsEntry *)b;

    int res = 0;
    if (g_ls_opt->sort_size) {
        if (ea->size < eb->size) res = 1;
        else if (ea->size > eb->size) res = -1;
        else res = 0;
    } else if (g_ls_opt->sort_time) {
        res = CompareFileTime(&eb->mtime, &ea->mtime);
    } else {
        res = _stricmp(ea->name, eb->name);
    }

    return g_ls_opt->reverse ? -res : res;
}

static void format_human_size(unsigned long long sz, char *out, size_t max_len) {
    if (sz < 1024) snprintf(out, max_len, "%lluB", sz);
    else if (sz < 1024 * 1024) snprintf(out, max_len, "%.1fK", (double)sz / 1024.0);
    else if (sz < 1024ULL * 1024 * 1024) snprintf(out, max_len, "%.1fM", (double)sz / (1024.0 * 1024.0));
    else snprintf(out, max_len, "%.1fG", (double)sz / (1024.0 * 1024.0 * 1024.0));
}

static void print_entry_colored(const LsEntry *e, const char *suffix, bool color) {
    if (!color) {
        printf("%s%s", e->name, suffix);
        return;
    }

    if (e->is_dir) {
        printf("\x1b[1;34m%s%s\x1b[0m", e->name, suffix); /* Bold Blue */
    } else if (e->is_link) {
        printf("\x1b[1;36m%s%s\x1b[0m", e->name, suffix); /* Bold Cyan */
    } else if (e->is_exe) {
        printf("\x1b[1;32m%s%s\x1b[0m", e->name, suffix); /* Bold Green */
    } else if (e->is_archive) {
        printf("\x1b[1;31m%s%s\x1b[0m", e->name, suffix); /* Bold Red */
    } else if (e->is_media) {
        printf("\x1b[1;35m%s%s\x1b[0m", e->name, suffix); /* Bold Magenta */
    } else if (e->is_doc) {
        printf("\x1b[33m%s%s\x1b[0m", e->name, suffix);   /* Yellow */
    } else {
        printf("%s%s", e->name, suffix);
    }
}

static void ls_print_dir(const char *dir_path, const LsOptions *opt, int depth) {
    if (depth > 64) return;
    char search[MAX_PATH];
    snprintf(search, sizeof(search), "%s\\*.*", dir_path);

    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(search, &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;

    int cap = 256;
    LsEntry *entries = (LsEntry *)malloc(cap * sizeof(LsEntry));
    if (!entries) {
        FindClose(hFind);
        return;
    }
    int count = 0;
    unsigned long long total_blocks = 0;

    do {
        bool is_dot = (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0);
        bool is_hidden = (fd.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) || (fd.cFileName[0] == '.');

        if (is_dot && !opt->all) continue;
        if (is_hidden && !opt->all && !opt->almost_all) continue;
        if (is_dot && opt->almost_all && !opt->all) continue;

        if (count >= cap) {
            cap *= 2;
            LsEntry *ne = (LsEntry *)realloc(entries, cap * sizeof(LsEntry));
            if (!ne) break;
            entries = ne;
        }

        LsEntry *e = &entries[count++];
        memset(e, 0, sizeof(*e));
        strncpy(e->name, fd.cFileName, sizeof(e->name) - 1);
        e->attr = fd.dwFileAttributes;
        e->mtime = fd.ftLastWriteTime;
        e->is_dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        e->is_link = (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
        e->size = ((unsigned long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;

        /* Total blocks calculation (512-byte blocks per BSD ls standard) */
        total_blocks += (e->size + 511) / 512;

        const char *dot = strrchr(e->name, '.');
        if (dot) {
            if (_stricmp(dot, ".exe") == 0 || _stricmp(dot, ".cmd") == 0 ||
                _stricmp(dot, ".bat") == 0 || _stricmp(dot, ".com") == 0 ||
                _stricmp(dot, ".ps1") == 0 || _stricmp(dot, ".sh") == 0) {
                e->is_exe = true;
            } else if (_stricmp(dot, ".zip") == 0 || _stricmp(dot, ".tar") == 0 ||
                       _stricmp(dot, ".gz") == 0 || _stricmp(dot, ".bz2") == 0 ||
                       _stricmp(dot, ".xz") == 0 || _stricmp(dot, ".7z") == 0 ||
                       _stricmp(dot, ".rar") == 0) {
                e->is_archive = true;
            } else if (_stricmp(dot, ".png") == 0 || _stricmp(dot, ".jpg") == 0 ||
                       _stricmp(dot, ".jpeg") == 0 || _stricmp(dot, ".gif") == 0 ||
                       _stricmp(dot, ".mp4") == 0 || _stricmp(dot, ".mkv") == 0 ||
                       _stricmp(dot, ".mp3") == 0 || _stricmp(dot, ".wav") == 0 ||
                       _stricmp(dot, ".svg") == 0 || _stricmp(dot, ".ico") == 0) {
                e->is_media = true;
            } else if (_stricmp(dot, ".md") == 0 || _stricmp(dot, ".txt") == 0 ||
                       _stricmp(dot, ".pdf") == 0 || _stricmp(dot, ".json") == 0 ||
                       _stricmp(dot, ".xml") == 0 || _stricmp(dot, ".yaml") == 0 ||
                       _stricmp(dot, ".yml") == 0) {
                e->is_doc = true;
            }
        }
    } while (FindNextFileA(hFind, &fd));
    FindClose(hFind);

    g_ls_opt = opt;
    qsort(entries, count, sizeof(LsEntry), ls_compare);

    if (count == 0) {
        free(entries);
        return;
    }

    if (opt->long_fmt) {
        /* Print BSD total summary line */
        if (opt->human_readable) {
            char total_sz_str[32];
            format_human_size(total_blocks * 512, total_sz_str, sizeof(total_sz_str));
            printf("total %s\n", total_sz_str);
        } else {
            printf("total %llu\n", total_blocks);
        }

        for (int i = 0; i < count; i++) {
            LsEntry *e = &entries[i];

            char suffix[4] = "";
            if (opt->classify) {
                if (e->is_dir) strcpy(suffix, "/");
                else if (e->is_link) strcpy(suffix, "@");
                else if (e->is_exe) strcpy(suffix, "*");
            } else if (opt->slash_dir && e->is_dir) {
                strcpy(suffix, "/");
            }

            /* Mode string */
            char mode[12] = "-rw-r--r--";
            if (e->is_dir) mode[0] = 'd';
            else if (e->is_link) mode[0] = 'l';
            if (e->is_dir) { mode[3] = 'x'; mode[6] = 'x'; mode[9] = 'x'; }
            if (e->is_exe) { mode[3] = 'x'; mode[6] = 'x'; mode[9] = 'x'; }
            if (e->attr & FILE_ATTRIBUTE_READONLY) { mode[2] = '-'; mode[5] = '-'; mode[8] = '-'; }

            /* Time formatting */
            FILETIME lft;
            SYSTEMTIME st;
            memset(&st, 0, sizeof(st));
            if (FileTimeToLocalFileTime(&e->mtime, &lft)) {
                FileTimeToSystemTime(&lft, &st);
            }
            static const char *months[] = { "", "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
            char time_str[32];
            snprintf(time_str, sizeof(time_str), "%s %2d %02d:%02d",
                     months[st.wMonth % 13], st.wDay, st.wHour, st.wMinute);

            char sz_str[32];
            if (opt->human_readable) {
                format_human_size(e->size, sz_str, sizeof(sz_str));
            } else {
                snprintf(sz_str, sizeof(sz_str), "%llu", e->size);
            }

            printf("%s  1 %-8s %-8s %8s %s ", mode, "user", "staff", sz_str, time_str);
            print_entry_colored(e, suffix, opt->color);
            printf("\n");
        }
    } else if (opt->one_per_line) {
        for (int i = 0; i < count; i++) {
            LsEntry *e = &entries[i];
            char suffix[4] = "";
            if (opt->classify) {
                if (e->is_dir) strcpy(suffix, "/");
                else if (e->is_link) strcpy(suffix, "@");
                else if (e->is_exe) strcpy(suffix, "*");
            } else if (opt->slash_dir && e->is_dir) {
                strcpy(suffix, "/");
            }
            print_entry_colored(e, suffix, opt->color);
            printf("\n");
        }
    } else {
        /* Organized Vertical Multi-Column Layout (BSD/GNU columnation standard) */
        int term_width = get_ls_terminal_width();
        int max_len = 0;
        for (int i = 0; i < count; i++) {
            int len = (int)strlen(entries[i].name) + (opt->classify ? 1 : 0);
            if (len > max_len) max_len = len;
        }

        int col_width = max_len + 2; /* 2 spaces between columns */
        if (col_width > term_width) col_width = term_width;
        int num_cols = term_width / col_width;
        if (num_cols < 1) num_cols = 1;
        int num_rows = (count + num_cols - 1) / num_cols;

        for (int r = 0; r < num_rows; r++) {
            for (int c = 0; c < num_cols; c++) {
                int idx = c * num_rows + r;
                if (idx < count) {
                    LsEntry *e = &entries[idx];
                    char suffix[4] = "";
                    if (opt->classify) {
                        if (e->is_dir) strcpy(suffix, "/");
                        else if (e->is_link) strcpy(suffix, "@");
                        else if (e->is_exe) strcpy(suffix, "*");
                    } else if (opt->slash_dir && e->is_dir) {
                        strcpy(suffix, "/");
                    }

                    int item_len = (int)strlen(e->name) + (int)strlen(suffix);
                    print_entry_colored(e, suffix, opt->color);

                    /* Pad remaining width if not the last column */
                    if (c < num_cols - 1 && (c + 1) * num_rows + r < count) {
                        int pad = col_width - item_len;
                        if (pad > 0) {
                            for (int k = 0; k < pad; k++) putchar(' ');
                        }
                    }
                }
            }
            printf("\n");
        }
    }

    if (opt->recursive) {
        for (int i = 0; i < count; i++) {
            if (entries[i].is_dir && !entries[i].is_link &&
                strcmp(entries[i].name, ".") != 0 && strcmp(entries[i].name, "..") != 0) {
                char next_dir[MAX_PATH];
                snprintf(next_dir, sizeof(next_dir), "%s\\%s", dir_path, entries[i].name);
                printf("\n%s:\n", next_dir);
                ls_print_dir(next_dir, opt, depth + 1);
            }
        }
    }

    free(entries);
}

int cmd_ls(Shell *self, int argc, char **argv) {
    (void)self;
    LsOptions opt;
    memset(&opt, 0, sizeof(opt));
    opt.color = true;

    char *targets[128];
    int target_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '-' && arg[1] != '\0') {
            if (strcmp(arg, "--color") == 0 || strcmp(arg, "--color=always") == 0 || strcmp(arg, "--color=auto") == 0) {
                opt.color = true;
                continue;
            }
            if (strcmp(arg, "--color=never") == 0) {
                opt.color = false;
                continue;
            }
            for (const char *c = arg + 1; *c; c++) {
                if (*c == 'l') opt.long_fmt = true;
                else if (*c == 'a') opt.all = true;
                else if (*c == 'A') opt.almost_all = true;
                else if (*c == 'h') opt.human_readable = true;
                else if (*c == '1') opt.one_per_line = true;
                else if (*c == 'F') opt.classify = true;
                else if (*c == 'p') opt.slash_dir = true;
                else if (*c == 'R') opt.recursive = true;
                else if (*c == 'd') opt.dir_only = true;
                else if (*c == 't') opt.sort_time = true;
                else if (*c == 'S') opt.sort_size = true;
                else if (*c == 'r') opt.reverse = true;
                else if (*c == 'G') opt.color = true;
            }
        } else {
            if (target_count < 128) targets[target_count++] = (char *)arg;
        }
    }

    if (target_count == 0) targets[target_count++] = ".";

    for (int t = 0; t < target_count; t++) {
        char win32_path[MAX_PATH];
        path_to_win32(targets[t], win32_path, sizeof(win32_path));

        DWORD attr = GetFileAttributesA(win32_path);
        if (attr == INVALID_FILE_ATTRIBUTES) {
            fprintf(stderr, "ls: %s: No such file or directory\n", targets[t]);
            continue;
        }

        if (target_count > 1 && (attr & FILE_ATTRIBUTE_DIRECTORY) && !opt.dir_only) {
            printf("%s:\n", targets[t]);
        }

        if ((attr & FILE_ATTRIBUTE_DIRECTORY) && !opt.dir_only) {
            ls_print_dir(win32_path, &opt, 0);
        } else {
            /* Single file */
            WIN32_FILE_ATTRIBUTE_DATA fad;
            unsigned long long sz = 0;
            FILETIME mtime = {0};
            if (GetFileAttributesExA(win32_path, GetFileExInfoStandard, &fad)) {
                sz = ((unsigned long long)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
                mtime = fad.ftLastWriteTime;
            }

            LsEntry se;
            memset(&se, 0, sizeof(se));
            strncpy(se.name, targets[t], sizeof(se.name) - 1);
            se.attr = attr;
            se.mtime = mtime;
            se.size = sz;
            se.is_dir = (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
            se.is_link = (attr & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
            const char *dot = strrchr(se.name, '.');
            if (dot) {
                if (_stricmp(dot, ".exe") == 0 || _stricmp(dot, ".cmd") == 0 ||
                    _stricmp(dot, ".bat") == 0 || _stricmp(dot, ".com") == 0 ||
                    _stricmp(dot, ".ps1") == 0 || _stricmp(dot, ".sh") == 0) {
                    se.is_exe = true;
                } else if (_stricmp(dot, ".zip") == 0 || _stricmp(dot, ".tar") == 0 ||
                           _stricmp(dot, ".gz") == 0 || _stricmp(dot, ".bz2") == 0 ||
                           _stricmp(dot, ".xz") == 0 || _stricmp(dot, ".7z") == 0) {
                    se.is_archive = true;
                } else if (_stricmp(dot, ".png") == 0 || _stricmp(dot, ".jpg") == 0 ||
                           _stricmp(dot, ".jpeg") == 0 || _stricmp(dot, ".gif") == 0 ||
                           _stricmp(dot, ".mp4") == 0 || _stricmp(dot, ".mp3") == 0) {
                    se.is_media = true;
                } else if (_stricmp(dot, ".md") == 0 || _stricmp(dot, ".txt") == 0 ||
                           _stricmp(dot, ".pdf") == 0 || _stricmp(dot, ".json") == 0) {
                    se.is_doc = true;
                }
            }

            char suffix[4] = "";
            if (opt.classify) {
                if (se.is_dir) strcpy(suffix, "/");
                else if (se.is_link) strcpy(suffix, "@");
                else if (se.is_exe) strcpy(suffix, "*");
            }

            if (opt.long_fmt) {
                char mode[12] = "-rw-r--r--";
                if (se.is_dir) mode[0] = 'd';
                else if (se.is_link) mode[0] = 'l';
                if (se.is_exe) { mode[3] = 'x'; mode[6] = 'x'; mode[9] = 'x'; }

                FILETIME lft;
                SYSTEMTIME st;
                memset(&st, 0, sizeof(st));
                if (FileTimeToLocalFileTime(&mtime, &lft)) {
                    FileTimeToSystemTime(&lft, &st);
                }
                static const char *months[] = { "", "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
                char time_str[32];
                snprintf(time_str, sizeof(time_str), "%s %2d %02d:%02d",
                         months[st.wMonth % 13], st.wDay, st.wHour, st.wMinute);

                char hsz[32];
                if (opt.human_readable) {
                    format_human_size(sz, hsz, sizeof(hsz));
                } else {
                    snprintf(hsz, sizeof(hsz), "%llu", sz);
                }
                printf("%s  1 %-8s %-8s %8s %s ", mode, "user", "staff", hsz, time_str);
                print_entry_colored(&se, suffix, opt.color);
                printf("\n");
            } else {
                print_entry_colored(&se, suffix, opt.color);
                printf("\n");
            }
        }
    }

    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                                2. FIND                                    */
/* ========================================================================= */

static bool bsd_fnmatch(const char *pat, const char *str, bool ignore_case) {
    const char *star_pat = NULL;
    const char *star_str = NULL;
    while (*str) {
        if (*pat == '*') {
            while (*pat == '*') pat++;
            if (!*pat) return true;
            star_pat = pat;
            star_str = str;
        } else {
            char cp = *pat;
            char cs = *str;
            if (ignore_case) {
                cp = (char)tolower((unsigned char)cp);
                cs = (char)tolower((unsigned char)cs);
            }
            if (*pat == '?' || cp == cs) {
                pat++; str++;
            } else if (star_pat) {
                pat = star_pat;
                str = ++star_str;
            } else {
                return false;
            }
        }
    }
    while (*pat == '*') pat++;
    return *pat == '\0';
}

bool bsd_append_shell_arg(char *dest, size_t dest_size, size_t *length,
                          const char *arg, bool separate) {
    return shell_append_quoted_arg(dest, dest_size, length, arg, separate);
}

typedef struct FindCriteria {
    char name_pat[256];
    bool iname;
    char type_char;     /* 'f', 'd', 'l' */
    int maxdepth;
    int mindepth;
    bool empty_only;
    bool delete_files;
    int exec_argc;
    char *exec_argv[32];
    bool exec_plus;
    char **batch_files;
    int batch_count;
    int batch_cap;
} FindCriteria;

static bool find_is_dir_empty(const char *dir_path) {
    char search[MAX_PATH];
    snprintf(search, sizeof(search), "%s\\*.*", dir_path);
    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(search, &fd);
    if (hFind == INVALID_HANDLE_VALUE) return false;
    bool empty = true;
    do {
        if (strcmp(fd.cFileName, ".") != 0 && strcmp(fd.cFileName, "..") != 0) {
            empty = false;
            break;
        }
    } while (FindNextFileA(hFind, &fd));
    FindClose(hFind);
    return empty;
}

static int find_recurse(Shell *self, const char *dir_path, FindCriteria *crit, int depth) {
    if (depth > crit->maxdepth || depth > 64) return 0;

    char search[MAX_PATH];
    int sn = snprintf(search, sizeof(search), "%s\\*.*", dir_path);
    if (sn <= 0 || sn >= (int)sizeof(search)) return 0;

    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(search, &fd);
    if (hFind == INVALID_HANDLE_VALUE) return 1;
    int result = 0;

    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;

        char full[MAX_PATH];
        int fn = snprintf(full, sizeof(full), "%s/%s", dir_path, fd.cFileName);
        if (fn <= 0 || fn >= (int)sizeof(full)) continue;
        bool is_d = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        bool is_l = (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;

        bool pass = (depth >= crit->mindepth);

        if (crit->type_char) {
            if (crit->type_char == 'd' && !is_d) pass = false;
            if (crit->type_char == 'f' && is_d) pass = false;
            if (crit->type_char == 'l' && !is_l) pass = false;
        }

        if (crit->name_pat[0] != '\0') {
            if (!bsd_fnmatch(crit->name_pat, fd.cFileName, crit->iname)) {
                pass = false;
            }
        }

        if (pass && crit->empty_only) {
            if (is_d) {
                if (!find_is_dir_empty(full)) pass = false;
            } else {
                if (fd.nFileSizeHigh != 0 || fd.nFileSizeLow != 0) pass = false;
            }
        }

        if (pass && !crit->delete_files) {
            if (crit->exec_argc > 0 && crit->exec_plus) {
                if (crit->batch_count >= crit->batch_cap) {
                    int ncap = crit->batch_cap ? crit->batch_cap * 2 : 64;
                    char **nb = (char **)realloc(crit->batch_files, (size_t)ncap * sizeof(char *));
                    if (nb) { crit->batch_files = nb; crit->batch_cap = ncap; }
                }
                if (crit->batch_count < crit->batch_cap) {
                    char *dup = _strdup(full);
                    if (dup) crit->batch_files[crit->batch_count++] = dup;
                }
            } else if (crit->exec_argc > 0) {
                char *exec_argv[34] = {0};
                char (*expanded)[MAX_PATH * 2] = calloc(32, sizeof(*expanded));
                if (!expanded) {
                    result = 1;
                    continue;
                }
                int out_argc = 0;
                bool replaced = false;
                for (int a = 0; a < crit->exec_argc && out_argc < 32; a++) {
                    const char *token = strstr(crit->exec_argv[a], "{}");
                    if (!token) {
                        exec_argv[out_argc++] = crit->exec_argv[a];
                        continue;
                    }
                    size_t prefix_len = (size_t)(token - crit->exec_argv[a]);
                    size_t suffix_len = strlen(token + 2);
                    if (prefix_len + strlen(full) + suffix_len + 1 >= sizeof(expanded[a])) {
                        fprintf(stderr, "find: expanded command argument too long\n");
                        out_argc = 0;
                        break;
                    }
                    snprintf(expanded[a], sizeof(expanded[a]), "%.*s%s%s",
                             (int)prefix_len, crit->exec_argv[a], full, token + 2);
                    exec_argv[out_argc++] = expanded[a];
                    replaced = true;
                }
                if (out_argc > 0) {
                    if (!replaced && out_argc < 33) exec_argv[out_argc++] = (char *)full;
                    exec_argv[out_argc] = NULL;
                    if (shell_execute_argv(self, out_argc, exec_argv) != 0) result = 1;
                }
                free(expanded);
            } else {
                printf("%s\n", full);
            }
        }

        if (is_d && !is_l) {
            if (find_recurse(self, full, crit, depth + 1) != 0) result = 1;
        }
        if (pass && crit->delete_files) {
            BOOL deleted = is_d ? RemoveDirectoryA(full) : DeleteFileA(full);
            if (!deleted) result = 1;
        }
    } while (FindNextFileA(hFind, &fd));

    FindClose(hFind);
    return result;
}

int cmd_find(Shell *self, int argc, char **argv) {
    if (argc < 2) {
        printf(".\n");
        return 0;
    }

    const char *start_path = ".";
    FindCriteria crit;
    memset(&crit, 0, sizeof(crit));
    crit.maxdepth = 64;

    int idx = 1;
    if (argv[idx][0] != '-') {
        start_path = argv[idx++];
    }

    while (idx < argc) {
        if (strcmp(argv[idx], "-name") == 0 && idx + 1 < argc) {
            strncpy(crit.name_pat, argv[++idx], sizeof(crit.name_pat) - 1);
        } else if (strcmp(argv[idx], "-iname") == 0 && idx + 1 < argc) {
            strncpy(crit.name_pat, argv[++idx], sizeof(crit.name_pat) - 1);
            crit.iname = true;
        } else if (strcmp(argv[idx], "-type") == 0 && idx + 1 < argc) {
            crit.type_char = argv[++idx][0];
        } else if (strcmp(argv[idx], "-maxdepth") == 0 && idx + 1 < argc) {
            crit.maxdepth = atoi(argv[++idx]);
            if (crit.maxdepth < 0) crit.maxdepth = 0;
            if (crit.maxdepth > 64) crit.maxdepth = 64;
        } else if (strcmp(argv[idx], "-mindepth") == 0 && idx + 1 < argc) {
            crit.mindepth = atoi(argv[++idx]);
        } else if (strcmp(argv[idx], "-empty") == 0) {
            crit.empty_only = true;
        } else if (strcmp(argv[idx], "-delete") == 0) {
            crit.delete_files = true;
        } else if (strcmp(argv[idx], "-print") == 0) {
            /* Default */
        } else if (strcmp(argv[idx], "-exec") == 0 && idx + 1 < argc) {
            idx++;
            while (idx < argc && strcmp(argv[idx], ";") != 0 && strcmp(argv[idx], "+") != 0) {
                if (crit.exec_argc >= 32) {
                    fprintf(stderr, "find: too many -exec arguments\n");
                    return 1;
                }
                crit.exec_argv[crit.exec_argc++] = argv[idx];
                idx++;
            }
            if (idx < argc && strcmp(argv[idx], "+") == 0) crit.exec_plus = true;
            if (crit.exec_argc == 0) {
                fprintf(stderr, "find: missing -exec command\n");
                return 1;
            }
        }
        idx++;
    }

    int result = find_recurse(self, start_path, &crit, 1);
    if (crit.exec_plus && crit.batch_count > 0) {
        int base_argc = crit.exec_argc;
        if (base_argc > 0 && strcmp(crit.exec_argv[base_argc - 1], "{}") == 0) base_argc--;
        int pos = 0;
        while (pos < crit.batch_count) {
            char *run_argv[96] = {0};
            int run_argc = 0;
            for (int a = 0; a < base_argc && run_argc < 32; a++) run_argv[run_argc++] = crit.exec_argv[a];
            while (pos < crit.batch_count && run_argc < 95) {
                run_argv[run_argc++] = crit.batch_files[pos++];
            }
            if (shell_execute_argv(self, run_argc, run_argv) != 0) result = 1;
        }
    }
    for (int i = 0; i < crit.batch_count; i++) free(crit.batch_files[i]);
    free(crit.batch_files);
    fflush(stdout);
    return result;
}

/* ========================================================================= */
/*                          3. XARGS, BASENAME, DIRNAME                      */
/* ========================================================================= */

int cmd_xargs(Shell *self, int argc, char **argv) {
    char *default_base[] = { "echo", NULL };
    char **base_argv = default_base;
    int base_argc = 1;
    int max_args = 256;
    char replace_str[32] = {0};

    int idx = 1;
    while (idx < argc && argv[idx][0] == '-') {
        if (strcmp(argv[idx], "-n") == 0 && idx + 1 < argc) max_args = atoi(argv[++idx]);
        else if (strcmp(argv[idx], "-I") == 0 && idx + 1 < argc) strncpy(replace_str, argv[++idx], sizeof(replace_str) - 1);
        idx++;
    }

    if (idx < argc) {
        base_argv = argv + idx;
        base_argc = argc - idx;
    }
    if (base_argc > 40) {
        fprintf(stderr, "xargs: base command has too many arguments\n");
        return 1;
    }

    char arg_item[512];
    char *pending[300] = {0};
    int cur_a = 0;
    int result = 0;

    while (scanf("%511s", arg_item) == 1) {
        if (replace_str[0] != '\0') {
            char *single_argv[65] = {0};
            char (*expanded)[1024] = calloc(64, sizeof(*expanded));
            if (!expanded) return 1;
            bool replaced = false;
            bool arg_err = false;
            for (int a = 0; a < base_argc && a < 64; a++) {
                const char *found = strstr(base_argv[a], replace_str);
                if (found) {
                    size_t prefix = (size_t)(found - base_argv[a]);
                    if (prefix + strlen(arg_item) + strlen(found + strlen(replace_str)) + 1 >= sizeof(expanded[a])) {
                        arg_err = true;
                        break;
                    }
                    snprintf(expanded[a], sizeof(expanded[a]), "%.*s%s%s",
                             (int)prefix, base_argv[a], arg_item,
                             found + strlen(replace_str));
                    single_argv[a] = expanded[a];
                    replaced = true;
                } else {
                    single_argv[a] = base_argv[a];
                }
            }
            if (arg_err) {
                free(expanded);
                return 1;
            }
            int single_argc = base_argc;
            if (!replaced && single_argc < 64) single_argv[single_argc++] = arg_item;
            if (shell_execute_argv(self, single_argc, single_argv) != 0) result = 1;
            free(expanded);
            continue;
        }

        pending[cur_a] = _strdup(arg_item);
        if (!pending[cur_a]) {
            for (int i = 0; i < cur_a; i++) free(pending[i]);
            return 1;
        }
        cur_a++;
        if (cur_a >= max_args || cur_a >= 256) {
            char *run_argv[300] = {0};
            int run_argc = 0;
            for (int a = 0; a < base_argc; a++) run_argv[run_argc++] = base_argv[a];
            for (int a = 0; a < cur_a; a++) run_argv[run_argc++] = pending[a];
            if (shell_execute_argv(self, run_argc, run_argv) != 0) result = 1;
            for (int a = 0; a < cur_a; a++) free(pending[a]);
            cur_a = 0;
        }
    }

    if (cur_a > 0 && replace_str[0] == '\0') {
        char *run_argv[300] = {0};
        int run_argc = 0;
        for (int a = 0; a < base_argc; a++) run_argv[run_argc++] = base_argv[a];
        for (int a = 0; a < cur_a; a++) run_argv[run_argc++] = pending[a];
        if (shell_execute_argv(self, run_argc, run_argv) != 0) result = 1;
        for (int a = 0; a < cur_a; a++) free(pending[a]);
    }

    return result;
}

int cmd_basename(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) {
        fprintf(stderr, "usage: basename string [suffix]\n");
        return 1;
    }
    char path_buf[MAX_PATH];
    strncpy(path_buf, argv[1], sizeof(path_buf) - 1);
    path_buf[sizeof(path_buf) - 1] = '\0';
    size_t plen = strlen(path_buf);
    while (plen > 1 && (path_buf[plen - 1] == '/' || path_buf[plen - 1] == '\\')) {
        path_buf[--plen] = '\0';
    }
    const char *last = strrchr(path_buf, '/');
    const char *last_bs = strrchr(path_buf, '\\');
    if (last_bs && (!last || last_bs > last)) last = last_bs;
    const char *name = (last && plen > 1) ? last + 1 : path_buf;

    char out[MAX_PATH];
    strncpy(out, name, sizeof(out) - 1);
    out[sizeof(out) - 1] = '\0';

    if (argc > 2) {
        const char *suf = argv[2];
        size_t nlen = strlen(out);
        size_t slen = strlen(suf);
        if (nlen >= slen && strcmp(out + nlen - slen, suf) == 0) {
            out[nlen - slen] = '\0';
        }
    }

    printf("%s\n", out);
    fflush(stdout);
    return 0;
}

int cmd_dirname(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) {
        printf(".\n");
        return 0;
    }
    for (int i = 1; i < argc; i++) {
        char path_buf[MAX_PATH];
        strncpy(path_buf, argv[i], sizeof(path_buf) - 1);
        path_buf[sizeof(path_buf) - 1] = '\0';
        size_t plen = strlen(path_buf);
        while (plen > 1 && (path_buf[plen - 1] == '/' || path_buf[plen - 1] == '\\')) {
            path_buf[--plen] = '\0';
        }
        const char *p = path_buf;
        const char *last = strrchr(p, '/');
        const char *last_bs = strrchr(p, '\\');
        if (last_bs && (!last || last_bs > last)) last = last_bs;
        if (!last) {
            printf(".\n");
        } else if (last == p) {
            printf("/\n");
        } else {
            char dir[MAX_PATH];
            size_t dlen = (size_t)(last - p);
            if (dlen >= sizeof(dir)) dlen = sizeof(dir) - 1;
            memcpy(dir, p, dlen);
            dir[dlen] = '\0';
            printf("%s\n", dir);
        }
    }
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                          4. TOUCH, STAT, FILE                             */
/* ========================================================================= */

int cmd_touch(Shell *self, int argc, char **argv) {
    (void)self;
    bool no_create = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-c") == 0) { no_create = true; continue; }
        if (argv[i][0] == '-') continue;

        char win32_path[MAX_PATH];
        path_to_win32(argv[i], win32_path, sizeof(win32_path));

        HANDLE h = CreateFileA(win32_path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               NULL, no_create ? OPEN_EXISTING : OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            FILETIME ft;
            GetSystemTimeAsFileTime(&ft);
            SetFileTime(h, NULL, &ft, &ft);
            CloseHandle(h);
        }
    }
    return 0;
}

int cmd_stat(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) return 1;

    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-') continue;
        char win32_path[MAX_PATH];
        path_to_win32(argv[i], win32_path, sizeof(win32_path));

        WIN32_FILE_ATTRIBUTE_DATA fad;
        if (!GetFileAttributesExA(win32_path, GetFileExInfoStandard, &fad)) {
            fprintf(stderr, "stat: %s: No such file or directory\n", argv[i]);
            continue;
        }

        unsigned long long sz = ((unsigned long long)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
        bool is_d = (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;

        printf("  File: \"%s\"\n", argv[i]);
        printf("  Size: %-12llu FileType: %s\n", sz, is_d ? "Directory" : "Regular File");
        printf("  Mode: (0%s)  Uid: (1000/user)  Gid: (1000/staff)\n", is_d ? "755/drwxr-xr-x" : "644/-rw-r--r--");
        printf("Device: Win32        Links: 1\n");
    }
    fflush(stdout);
    return 0;
}

int cmd_file(Shell *self, int argc, char **argv) {
    (void)self;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-') continue;
        char win32_path[MAX_PATH];
        path_to_win32(argv[i], win32_path, sizeof(win32_path));

        DWORD attr = GetFileAttributesA(win32_path);
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
            printf("%s: directory\n", argv[i]);
            continue;
        }

        FILE *fp = fopen(win32_path, "rb");
        if (!fp) {
            printf("%s: cannot open (No such file or directory)\n", argv[i]);
            continue;
        }

        unsigned char magic[16] = {0};
        size_t n = fread(magic, 1, sizeof(magic), fp);
        fclose(fp);

        const char *desc = "ASCII text";
        if (n >= 2 && magic[0] == 'M' && magic[1] == 'Z') desc = "PE32/PE32+ executable (GUI/Console) Windows";
        else if (n >= 4 && magic[0] == 0x7F && magic[1] == 'E' && magic[2] == 'L' && magic[3] == 'F') desc = "ELF executable";
        else if (n >= 4 && magic[0] == 'P' && magic[1] == 'K' && magic[2] == 0x03 && magic[3] == 0x04) desc = "Zip archive data";
        else if (n >= 4 && magic[0] == '%' && magic[1] == 'P' && magic[2] == 'D' && magic[3] == 'F') desc = "PDF document";
        else if (n >= 4 && magic[0] == 0x89 && magic[1] == 'P' && magic[2] == 'N' && magic[3] == 'G') desc = "PNG image data";
        else if (n >= 3 && magic[0] == 0xFF && magic[1] == 0xD8 && magic[2] == 0xFF) desc = "JPEG image data";

        printf("%s: %s\n", argv[i], desc);
    }
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                          5. LN, READLINK, DU, DF                          */
/* ========================================================================= */

int cmd_ln(Shell *self, int argc, char **argv) {
    (void)self;
    bool symlink = false;
    bool force = false;
    const char *src = NULL;
    const char *dst = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-s") == 0) symlink = true;
        else if (strcmp(argv[i], "-f") == 0) force = true;
        else if (strcmp(argv[i], "-sf") == 0 || strcmp(argv[i], "-fs") == 0) { symlink = true; force = true; }
        else if (!src) src = argv[i];
        else if (!dst) dst = argv[i];
    }

    if (!src || !dst) {
        fprintf(stderr, "usage: ln [-s] [-f] source_file [target_file]\n");
        return 1;
    }

    wchar_t src_w[MAX_PATH], dst_w[MAX_PATH];
    if (!path_to_win32_w(src, src_w, MAX_PATH) || !path_to_win32_w(dst, dst_w, MAX_PATH)) {
        fprintf(stderr, "ln: invalid path\n");
        return 1;
    }

    if (force) {
        DWORD dattr = GetFileAttributesW(dst_w);
        if (dattr != INVALID_FILE_ATTRIBUTES) {
            if (dattr & FILE_ATTRIBUTE_DIRECTORY) RemoveDirectoryW(dst_w);
            else DeleteFileW(dst_w);
        }
    }

    if (symlink) {
        DWORD flags = 0x2; /* SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE */
        DWORD attr = GetFileAttributesW(src_w);
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
            flags |= 0x1; /* SYMBOLIC_LINK_FLAG_DIRECTORY */
        }
        if (!CreateSymbolicLinkW(dst_w, src_w, flags)) {
            if (!CreateSymbolicLinkW(dst_w, src_w, flags & ~0x2u)) {
                fprintf(stderr, "ln: failed to create symbolic link %s -> %s (error %lu)\n",
                        dst, src, GetLastError());
                return 1;
            }
        }
    } else {
        if (!CreateHardLinkW(dst_w, src_w, NULL)) {
            fprintf(stderr, "ln: failed to create hard link %s -> %s\n", dst, src);
            return 1;
        }
    }
    return 0;
}

typedef struct {
    ULONG ReparseTag;
    USHORT ReparseDataLength;
    USHORT Reserved;
    union {
        struct {
            USHORT SubstituteNameOffset;
            USHORT SubstituteNameLength;
            USHORT PrintNameOffset;
            USHORT PrintNameLength;
            ULONG Flags;
            WCHAR PathBuffer[1];
        } SymbolicLinkReparseBuffer;
        struct {
            USHORT SubstituteNameOffset;
            USHORT SubstituteNameLength;
            USHORT PrintNameOffset;
            USHORT PrintNameLength;
            WCHAR PathBuffer[1];
        } MountPointReparseBuffer;
    };
} NTZSH_REPARSE_DATA_BUFFER;

int cmd_readlink(Shell *self, int argc, char **argv) {
    (void)self;
    bool canonicalize = false;
    const char *target = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-f") == 0 || strcmp(argv[i], "-e") == 0 || strcmp(argv[i], "-m") == 0) {
            canonicalize = true;
        } else if (argv[i][0] != '-') {
            target = argv[i];
        }
    }
    if (!target) return 1;

    wchar_t wpath[MAX_PATH];
    if (!path_to_win32_w(target, wpath, MAX_PATH)) return 1;

    DWORD attr = GetFileAttributesW(wpath);
    if (!canonicalize && attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_REPARSE_POINT)) {
        HANDLE h = CreateFileW(wpath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               NULL, OPEN_EXISTING,
                               FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            BYTE rdbuf[16384];
            DWORD bytes = 0;
            if (DeviceIoControl(h, 0x000900A8 /* FSCTL_GET_REPARSE_POINT */, NULL, 0,
                                rdbuf, sizeof(rdbuf), &bytes, NULL)) {
                NTZSH_REPARSE_DATA_BUFFER *rdb = (NTZSH_REPARSE_DATA_BUFFER *)rdbuf;
                WCHAR *pbuf = NULL;
                USHORT off = 0, len = 0;
                if (rdb->ReparseTag == IO_REPARSE_TAG_SYMLINK) {
                    pbuf = rdb->SymbolicLinkReparseBuffer.PathBuffer;
                    off = rdb->SymbolicLinkReparseBuffer.PrintNameLength
                        ? rdb->SymbolicLinkReparseBuffer.PrintNameOffset
                        : rdb->SymbolicLinkReparseBuffer.SubstituteNameOffset;
                    len = rdb->SymbolicLinkReparseBuffer.PrintNameLength
                        ? rdb->SymbolicLinkReparseBuffer.PrintNameLength
                        : rdb->SymbolicLinkReparseBuffer.SubstituteNameLength;
                } else if (rdb->ReparseTag == IO_REPARSE_TAG_MOUNT_POINT) {
                    pbuf = rdb->MountPointReparseBuffer.PathBuffer;
                    off = rdb->MountPointReparseBuffer.PrintNameLength
                        ? rdb->MountPointReparseBuffer.PrintNameOffset
                        : rdb->MountPointReparseBuffer.SubstituteNameOffset;
                    len = rdb->MountPointReparseBuffer.PrintNameLength
                        ? rdb->MountPointReparseBuffer.PrintNameLength
                        : rdb->MountPointReparseBuffer.SubstituteNameLength;
                }
                if (pbuf && len > 0 && (const BYTE *)pbuf >= rdbuf &&
                    (size_t)((const BYTE *)pbuf - rdbuf) + (size_t)off + (size_t)len <= (size_t)bytes) {
                    wchar_t out_w[MAX_PATH];
                    size_t wchars = (size_t)(len / sizeof(WCHAR));
                    if (wchars >= MAX_PATH) wchars = MAX_PATH - 1;
                    memcpy(out_w, (const BYTE *)pbuf + off, wchars * sizeof(WCHAR));
                    out_w[wchars] = L'\0';
                    const wchar_t *clean_w = (wcsncmp(out_w, L"\\??\\", 4) == 0) ? (out_w + 4) : out_w;
                    char utf8[MAX_PATH];
                    path_wide_to_utf8(clean_w, utf8, sizeof(utf8));
                    printf("%s\n", utf8);
                    fflush(stdout);
                    CloseHandle(h);
                    return 0;
                }
            }
            CloseHandle(h);
        }
    }

    if (canonicalize) {
        HANDLE h = CreateFileW(wpath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            wchar_t final_w[MAX_PATH];
            DWORD n = GetFinalPathNameByHandleW(h, final_w, MAX_PATH, FILE_NAME_NORMALIZED);
            CloseHandle(h);
            if (n > 0 && n < MAX_PATH) {
                const wchar_t *clean_w = (wcsncmp(final_w, L"\\\\?\\", 4) == 0) ? (final_w + 4) : final_w;
                char utf8[MAX_PATH];
                path_wide_to_utf8(clean_w, utf8, sizeof(utf8));
                printf("%s\n", utf8);
                fflush(stdout);
                return 0;
            }
        }
    }

    wchar_t full_w[MAX_PATH];
    if (GetFullPathNameW(wpath, MAX_PATH, full_w, NULL) > 0) {
        char utf8[MAX_PATH];
        path_wide_to_utf8(full_w, utf8, sizeof(utf8));
        printf("%s\n", utf8);
        fflush(stdout);
        return 0;
    }
    return 1;
}

static unsigned long long du_calc(const char *dir, bool human, int depth, int max_d) {
    if (depth > max_d) return 0;
    char search[MAX_PATH];
    snprintf(search, sizeof(search), "%s\\*.*", dir);

    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(search, &fd);
    if (hFind == INVALID_HANDLE_VALUE) return 0;

    unsigned long long total = 0;
    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
        char sub[MAX_PATH];
        snprintf(sub, sizeof(sub), "%s\\%s", dir, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                total += du_calc(sub, human, depth + 1, max_d);
            }
        } else {
            total += ((unsigned long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        }
    } while (FindNextFileA(hFind, &fd));
    FindClose(hFind);

    if (human) {
        char sz_str[32];
        format_human_size(total, sz_str, sizeof(sz_str));
        printf("%-8s %s\n", sz_str, dir);
    } else {
        printf("%-8llu %s\n", total / 1024, dir);
    }
    return total;
}

int cmd_du(Shell *self, int argc, char **argv) {
    (void)self;
    bool human = false;
    int max_depth = 64;
    const char *target = ".";

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0) human = true;
        else if (strcmp(argv[i], "-s") == 0) max_depth = 0;
        else if (strcmp(argv[i], "-d") == 0 && i + 1 < argc) {
            max_depth = atoi(argv[++i]);
            if (max_depth < 0) max_depth = 0;
            if (max_depth > 64) max_depth = 64;
        }
        else if (argv[i][0] != '-') target = argv[i];
    }

    char win32_path[MAX_PATH];
    path_to_win32(target, win32_path, sizeof(win32_path));
    du_calc(win32_path, human, 0, max_depth);
    fflush(stdout);
    return 0;
}

int cmd_df(Shell *self, int argc, char **argv) {
    (void)self;
    bool human = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0) human = true;
    }

    printf("Filesystem    Size   Used  Avail Capacity  Mounted on\n");
    DWORD drives = GetLogicalDrives();
    for (char d = 'A'; d <= 'Z'; d++) {
        if (drives & (1 << (d - 'A'))) {
            char root[8];
            snprintf(root, sizeof(root), "%c:\\", d);
            ULARGE_INTEGER free_b, total_b, total_free_b;
            if (GetDiskFreeSpaceExA(root, &free_b, &total_b, &total_free_b)) {
                unsigned long long total = total_b.QuadPart;
                unsigned long long avail = free_b.QuadPart;
                unsigned long long used = (total >= avail) ? (total - avail) : 0;
                int pct = (total > 0) ? (int)((used * 100) / total) : 0;

                char t_str[32], u_str[32], a_str[32];
                if (human) {
                    format_human_size(total, t_str, sizeof(t_str));
                    format_human_size(used, u_str, sizeof(u_str));
                    format_human_size(avail, a_str, sizeof(a_str));
                } else {
                    snprintf(t_str, sizeof(t_str), "%llu", total / 1024);
                    snprintf(u_str, sizeof(u_str), "%llu", used / 1024);
                    snprintf(a_str, sizeof(a_str), "%llu", avail / 1024);
                }
                printf("%-12s %6s %6s %6s %7d%%  %s\n", root, t_str, u_str, a_str, pct, root);
            }
        }
    }
    fflush(stdout);
    return 0;
}

int cmd_chmod(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 3) return 1;
    const char *mode = argv[1];
    for (int i = 2; i < argc; i++) {
        char win32_path[MAX_PATH];
        path_to_win32(argv[i], win32_path, sizeof(win32_path));
        DWORD attr = GetFileAttributesA(win32_path);
        if (attr == INVALID_FILE_ATTRIBUTES) continue;
        if (strstr(mode, "-w") || strstr(mode, "444")) {
            SetFileAttributesA(win32_path, attr | FILE_ATTRIBUTE_READONLY);
        } else if (strstr(mode, "+w") || strstr(mode, "644") || strstr(mode, "755") || strstr(mode, "777")) {
            SetFileAttributesA(win32_path, attr & ~FILE_ATTRIBUTE_READONLY);
        }
    }
    return 0;
}

int cmd_chown(Shell *self, int argc, char **argv) {
    (void)self;
    (void)argc;
    (void)argv;
    return 0;
}

int cmd_chgrp(Shell *self, int argc, char **argv) {
    (void)self;
    (void)argc;
    (void)argv;
    return 0;
}

int cmd_sync(Shell *self, int argc, char **argv) {
    (void)self;
    (void)argc;
    (void)argv;
    return 0;
}
