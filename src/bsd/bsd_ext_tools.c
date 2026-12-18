#define _CRT_SECURE_NO_WARNINGS
#include "bsd_builtins.h"
#include "core/shell.h"
#include "path/path_utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <ctype.h>
#include <windows.h>
#include <wincrypt.h>

/* ========================================================================= */
/*                              1. TRUNCATE                                  */
/* ========================================================================= */

static long long parse_size_str(const char *str, char *prefix_op) {
    if (!str || !*str) return 0;
    *prefix_op = '\0';
    if (*str == '+' || *str == '-' || *str == '%') {
        *prefix_op = *str++;
    }
    char *endp = NULL;
    double val = strtod(str, &endp);
    long long multiplier = 1;
    if (endp && *endp) {
        char unit = (char)tolower((unsigned char)*endp);
        if (unit == 'k') multiplier = 1024LL;
        else if (unit == 'm') multiplier = 1024LL * 1024LL;
        else if (unit == 'g') multiplier = 1024LL * 1024LL * 1024LL;
        else if (unit == 't') multiplier = 1024LL * 1024LL * 1024LL * 1024LL;
    }
    double prod = val * (double)multiplier;
    if (!(prod >= 0.0)) return 0;
    if (prod >= (double)LLONG_MAX) return LLONG_MAX;
    return (long long)prod;
}

int cmd_truncate(Shell *self, int argc, char **argv) {
    (void)self;
    bool no_create = false;
    long long target_size = -1;
    char prefix_op = '\0';
    const char *ref_file = NULL;

    int file_start = argc;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-c") == 0 || strcmp(argv[i], "--no-create") == 0) {
            no_create = true;
        } else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
            target_size = parse_size_str(argv[++i], &prefix_op);
        } else if (strncmp(argv[i], "-s", 2) == 0) {
            target_size = parse_size_str(argv[i] + 2, &prefix_op);
        } else if (strcmp(argv[i], "-r") == 0 && i + 1 < argc) {
            ref_file = argv[++i];
        } else if (argv[i][0] != '-') {
            file_start = i;
            break;
        }
    }
    if (file_start >= argc) {
        fprintf(stderr, "usage: truncate [-c] -s [+|-|%%]size[K|M|G|T] file ...\n");
        return 1;
    }

    if (ref_file) {
        char win_ref[MAX_PATH];
        path_to_win32(ref_file, win_ref, sizeof(win_ref));
        HANDLE hr = CreateFileA(win_ref, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (hr != INVALID_HANDLE_VALUE) {
            LARGE_INTEGER rsz;
            if (GetFileSizeEx(hr, &rsz)) {
                target_size = rsz.QuadPart;
                prefix_op = '\0';
            }
            CloseHandle(hr);
        }
    }

    if (target_size < 0) {
        fprintf(stderr, "usage: truncate [-c] -s [+|-|%%]size[K|M|G|T] file ...\n");
        return 1;
    }

    int errors = 0;
    for (int i = file_start; i < argc; i++) {
        if (!argv[i]) continue;
        const char *filename = argv[i];
        char win_file[MAX_PATH];
        path_to_win32(filename, win_file, sizeof(win_file));

        DWORD creat_disp = no_create ? OPEN_EXISTING : OPEN_ALWAYS;
        HANDLE hFile = CreateFileA(win_file, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                  NULL, creat_disp, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hFile == INVALID_HANDLE_VALUE) {
            if (!no_create) {
                fprintf(stderr, "truncate: %s: cannot open file (error %lu)\n", filename, GetLastError());
                errors++;
            }
            continue;
        }

        LARGE_INTEGER cur_sz;
        cur_sz.QuadPart = 0;
        GetFileSizeEx(hFile, &cur_sz);

        LARGE_INTEGER final_sz;
        if (prefix_op == '+') {
            if (target_size > LLONG_MAX - cur_sz.QuadPart) {
                fprintf(stderr, "truncate: %s: size overflow\n", filename);
                CloseHandle(hFile);
                errors++;
                continue;
            }
            final_sz.QuadPart = cur_sz.QuadPart + target_size;
        }
        else if (prefix_op == '-') final_sz.QuadPart = (cur_sz.QuadPart > target_size) ? (cur_sz.QuadPart - target_size) : 0;
        else if (prefix_op == '%') {
            if (target_size > 0 && cur_sz.QuadPart % target_size != 0) {
                final_sz.QuadPart = ((cur_sz.QuadPart / target_size) + 1) * target_size;
            } else {
                final_sz.QuadPart = cur_sz.QuadPart;
            }
        } else {
            final_sz.QuadPart = target_size;
        }

        if (!SetFilePointerEx(hFile, final_sz, NULL, FILE_BEGIN) || !SetEndOfFile(hFile)) {
            fprintf(stderr, "truncate: %s: failed to set length\n", filename);
            errors++;
        }
        CloseHandle(hFile);
    }
    return errors ? 1 : 0;
}

/* ========================================================================= */
/*                                 2. TREE                                   */
/* ========================================================================= */

typedef struct TreeState {
    bool all_files;      /* -a */
    bool dirs_only;      /* -d */
    bool full_path;      /* -f */
    bool print_size;     /* -s */
    bool human_size;     /* -h */
    bool print_perm;     /* -p */
    int max_depth;       /* -L */
    int total_dirs;
    int total_files;
} TreeState;

static void format_human_size(unsigned long long sz, char *out, size_t sz_out) {
    if (sz < 1024) snprintf(out, sz_out, "%llu", sz);
    else if (sz < 1024 * 1024) snprintf(out, sz_out, "%.1fK", (double)sz / 1024.0);
    else if (sz < 1024 * 1024 * 1024) snprintf(out, sz_out, "%.1fM", (double)sz / (1024.0 * 1024.0));
    else snprintf(out, sz_out, "%.1fG", (double)sz / (1024.0 * 1024.0 * 1024.0));
}

static void tree_walk(const char *dir_path, const char *prefix, int depth, TreeState *ts) {
    if (depth >= 64) return;
    if (ts->max_depth > 0 && depth >= ts->max_depth) return;

    char search_path[MAX_PATH];
    int sn = snprintf(search_path, sizeof(search_path), "%s\\*", dir_path);
    if (sn <= 0 || sn >= (int)sizeof(search_path)) return;

    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(search_path, &fd);
    if (h == INVALID_HANDLE_VALUE) return;

    /* Collect entries first to determine last entry */
    typedef struct EntryItem {
        char name[MAX_PATH];
        DWORD attr;
        unsigned long long size;
    } EntryItem;

    int cap = 64, count = 0;
    EntryItem *items = (EntryItem *)malloc(sizeof(EntryItem) * cap);
    if (!items) {
        FindClose(h);
        return;
    }

    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
        if (!ts->all_files && fd.cFileName[0] == '.') continue;
        bool is_dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (ts->dirs_only && !is_dir) continue;

        if (count >= cap) {
            int new_cap = cap * 2;
            EntryItem *new_items = (EntryItem *)realloc(items, sizeof(EntryItem) * new_cap);
            if (!new_items) break;
            items = new_items;
            cap = new_cap;
        }
        strncpy(items[count].name, fd.cFileName, MAX_PATH - 1);
        items[count].name[MAX_PATH - 1] = '\0';
        items[count].attr = fd.dwFileAttributes;
        items[count].size = (((unsigned long long)fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
        count++;
    } while (FindNextFileA(h, &fd));
    FindClose(h);

    for (int i = 0; i < count; i++) {
        bool is_last = (i == count - 1);
        bool is_dir = (items[i].attr & FILE_ATTRIBUTE_DIRECTORY) != 0;

        char branch[32];
        snprintf(branch, sizeof(branch), "%s", is_last ? "└── " : "├── ");

        char metadata[64] = {0};
        if (ts->print_perm) {
            snprintf(metadata, sizeof(metadata), "[%c%c%c] ",
                     is_dir ? 'd' : '-',
                     (items[i].attr & FILE_ATTRIBUTE_READONLY) ? 'r' : 'w',
                     (items[i].attr & FILE_ATTRIBUTE_HIDDEN) ? 'h' : '-');
        }
        if (ts->human_size) {
            char hsz[16];
            format_human_size(items[i].size, hsz, sizeof(hsz));
            char szbuf[32];
            snprintf(szbuf, sizeof(szbuf), "[%5s] ", hsz);
            strncat(metadata, szbuf, sizeof(metadata) - strlen(metadata) - 1);
        } else if (ts->print_size) {
            char szbuf[32];
            snprintf(szbuf, sizeof(szbuf), "[%10llu] ", items[i].size);
            strncat(metadata, szbuf, sizeof(metadata) - strlen(metadata) - 1);
        }

        const char *color_start = is_dir ? "\x1b[1;34m" : "";
        const char *color_end = is_dir ? "\x1b[0m" : "";

        if (ts->full_path) {
            printf("%s%s%s%s%s\\%s%s\n", prefix, branch, metadata, color_start, dir_path, items[i].name, color_end);
        } else {
            printf("%s%s%s%s%s%s\n", prefix, branch, metadata, color_start, items[i].name, color_end);
        }

        if (is_dir) {
            ts->total_dirs++;
            if (!(items[i].attr & FILE_ATTRIBUTE_REPARSE_POINT)) {
                char new_prefix[MAX_PATH];
                snprintf(new_prefix, sizeof(new_prefix), "%s%s", prefix, is_last ? "    " : "│   ");
                char sub_path[MAX_PATH];
                int spn = snprintf(sub_path, sizeof(sub_path), "%s\\%s", dir_path, items[i].name);
                if (spn > 0 && spn < (int)sizeof(sub_path)) {
                    tree_walk(sub_path, new_prefix, depth + 1, ts);
                }
            }
        } else {
            ts->total_files++;
        }
    }
    free(items);
}

int cmd_tree(Shell *self, int argc, char **argv) {
    (void)self;
    TreeState ts;
    memset(&ts, 0, sizeof(ts));
    ts.max_depth = 0;

    const char *start_dir = ".";
    bool no_report = false;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-a") == 0) ts.all_files = true;
        else if (strcmp(argv[i], "-d") == 0) ts.dirs_only = true;
        else if (strcmp(argv[i], "-f") == 0) ts.full_path = true;
        else if (strcmp(argv[i], "-s") == 0) ts.print_size = true;
        else if (strcmp(argv[i], "-h") == 0) ts.human_size = true;
        else if (strcmp(argv[i], "-p") == 0) ts.print_perm = true;
        else if (strcmp(argv[i], "--noreport") == 0) no_report = true;
        else if (strncmp(argv[i], "-L", 2) == 0) {
            if (argv[i][2] != '\0') ts.max_depth = atoi(argv[i] + 2);
            else if (i + 1 < argc) ts.max_depth = atoi(argv[++i]);
        } else if (argv[i][0] != '-') {
            start_dir = argv[i];
        }
    }

    printf("%s\n", start_dir);
    tree_walk(start_dir, "", 0, &ts);

    if (!no_report) {
        if (ts.dirs_only) printf("\n%d directories\n", ts.total_dirs);
        else printf("\n%d directories, %d files\n", ts.total_dirs, ts.total_files);
    }
    return 0;
}

/* ========================================================================= */
/*                                 3. WATCH                                  */
/* ========================================================================= */

int cmd_watch(Shell *self, int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: watch [-n seconds] [-d] [-t] command [args ...]\n");
        return 1;
    }

    double interval_sec = 2.0;
    bool no_title = false;
    int cmd_idx = argc;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-n") == 0 && i + 1 < argc) {
            interval_sec = atof(argv[++i]);
            if (interval_sec < 0.1) interval_sec = 0.1;
        } else if (strncmp(argv[i], "-n", 2) == 0) {
            interval_sec = atof(argv[i] + 2);
            if (interval_sec < 0.1) interval_sec = 0.1;
        } else if (strcmp(argv[i], "-t") == 0) {
            no_title = true;
        } else if (strcmp(argv[i], "-d") == 0) {
            /* Difference highlight mode */
        } else if (argv[i][0] != '-') {
            cmd_idx = i;
            break;
        }
    }
    if (cmd_idx >= argc) {
        fprintf(stderr, "usage: watch [-n seconds] [-t] command [args...]\n");
        return 1;
    }

    char command_str[NTZSH_MAX_INPUT] = {0};
    size_t cmd_len = 0;
    for (int i = cmd_idx; i < argc; i++) {
        if (!bsd_append_shell_arg(command_str, sizeof(command_str), &cmd_len, argv[i], i > cmd_idx)) break;
    }

    DWORD wait_ms = (DWORD)(interval_sec * 1000.0);

    /* Hide cursor during watch */
    printf("\x1b[?25l");
    fflush(stdout);

    while (!self || self->running) {
        /* Clear screen & reset cursor */
        printf("\x1b[2J\x1b[H");

        if (!no_title) {
            SYSTEMTIME st;
            GetLocalTime(&st);
            printf("Every %.1fs: %s \x1b[90m%04d-%02d-%02d %02d:%02d:%02d\x1b[0m\n\n",
                   interval_sec, command_str,
                   st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
        }
        fflush(stdout);

        /* Execute command */
        if (self && self->vptr) {
            self->vptr->execute_line(self, command_str);
        }
        fflush(stdout);

        /* Check for keyboard input to exit (ESC or 'q') */
        HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
        DWORD events = 0;
        bool should_exit = false;
        while (GetNumberOfConsoleInputEvents(hIn, &events) && events > 0) {
            INPUT_RECORD ir;
            DWORD read_cnt = 0;
            if (!ReadConsoleInputA(hIn, &ir, 1, &read_cnt) || read_cnt == 0) break;
            if (ir.EventType == KEY_EVENT && ir.Event.KeyEvent.bKeyDown) {
                char ch = ir.Event.KeyEvent.uChar.AsciiChar;
                if (ch == 'q' || ch == 'Q' || ch == 27 || ch == 3) {
                    should_exit = true;
                    break;
                }
            }
        }
        if (should_exit) break;
        Sleep(wait_ms);
    }

    /* Restore cursor */
    printf("\x1b[?25h\n");
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                                4. CHFLAGS                                 */
/* ========================================================================= */

static int apply_chflags_file(const char *path, DWORD set_mask, DWORD clear_mask, bool unblock_stream, bool verbose) {
    DWORD attr = GetFileAttributesA(path);
    if (attr == INVALID_FILE_ATTRIBUTES) {
        fprintf(stderr, "chflags: %s: No such file or directory\n", path);
        return 1;
    }

    DWORD new_attr = (attr | set_mask) & ~clear_mask;
    if (new_attr != attr) {
        if (!SetFileAttributesA(path, new_attr)) {
            fprintf(stderr, "chflags: %s: failed to change attributes\n", path);
            return 1;
        }
        if (verbose) printf("%s: attributes updated\n", path);
    }

    if (unblock_stream) {
        char stream_path[MAX_PATH + 32];
        snprintf(stream_path, sizeof(stream_path), "%s:Zone.Identifier", path);
        if (DeleteFileA(stream_path)) {
            if (verbose) printf("%s: removed Zone.Identifier stream (unblocked)\n", path);
        }
    }
    return 0;
}

static int apply_chflags_recursive_depth(const char *dir, DWORD set_mask, DWORD clear_mask, bool unblock_stream, bool verbose, int depth) {
    if (depth > 64) return 0;
    apply_chflags_file(dir, set_mask, clear_mask, unblock_stream, verbose);

    char search[MAX_PATH];
    int sn = snprintf(search, sizeof(search), "%s\\*", dir);
    if (sn <= 0 || sn >= (int)sizeof(search)) return 0;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(search, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;

    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
        char sub[MAX_PATH];
        int fn = snprintf(sub, sizeof(sub), "%s\\%s", dir, fd.cFileName);
        if (fn <= 0 || fn >= (int)sizeof(sub)) continue;
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
            apply_chflags_recursive_depth(sub, set_mask, clear_mask, unblock_stream, verbose, depth + 1);
        } else {
            apply_chflags_file(sub, set_mask, clear_mask, unblock_stream, verbose);
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return 0;
}

static int apply_chflags_recursive(const char *dir, DWORD set_mask, DWORD clear_mask, bool unblock_stream, bool verbose) {
    return apply_chflags_recursive_depth(dir, set_mask, clear_mask, unblock_stream, verbose, 0);
}

int cmd_chflags(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 3) {
        fprintf(stderr, "usage: chflags [-R] [-v] flags file ...\n");
        fprintf(stderr, "flags: [no]hidden, [no]system, [no]readonly, [no]archive, unblock/safe\n");
        return 1;
    }

    bool recursive = false;
    bool verbose = false;
    const char *flag_spec = NULL;
    int file_idx = 1;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-R") == 0) recursive = true;
        else if (strcmp(argv[i], "-v") == 0) verbose = true;
        else if (!flag_spec) flag_spec = argv[i];
        else { file_idx = i; break; }
    }

    if (!flag_spec || file_idx >= argc) {
        fprintf(stderr, "chflags: missing flags or file operand\n");
        return 1;
    }

    DWORD set_mask = 0;
    DWORD clear_mask = 0;
    bool unblock_stream = false;

    char spec_copy[128];
    strncpy(spec_copy, flag_spec, sizeof(spec_copy) - 1);
    spec_copy[sizeof(spec_copy) - 1] = '\0';

    char *tok = strtok(spec_copy, ", ");
    while (tok) {
        if (_stricmp(tok, "hidden") == 0) set_mask |= FILE_ATTRIBUTE_HIDDEN;
        else if (_stricmp(tok, "nohidden") == 0) clear_mask |= FILE_ATTRIBUTE_HIDDEN;
        else if (_stricmp(tok, "system") == 0) set_mask |= FILE_ATTRIBUTE_SYSTEM;
        else if (_stricmp(tok, "nosystem") == 0) clear_mask |= FILE_ATTRIBUTE_SYSTEM;
        else if (_stricmp(tok, "readonly") == 0 || _stricmp(tok, "rdonly") == 0) set_mask |= FILE_ATTRIBUTE_READONLY;
        else if (_stricmp(tok, "noreadonly") == 0 || _stricmp(tok, "nordonly") == 0) clear_mask |= FILE_ATTRIBUTE_READONLY;
        else if (_stricmp(tok, "archive") == 0) set_mask |= FILE_ATTRIBUTE_ARCHIVE;
        else if (_stricmp(tok, "noarchive") == 0) clear_mask |= FILE_ATTRIBUTE_ARCHIVE;
        else if (_stricmp(tok, "unblock") == 0 || _stricmp(tok, "safe") == 0) unblock_stream = true;
        tok = strtok(NULL, ", ");
    }

    int ret = 0;
    for (int i = file_idx; i < argc; i++) {
        if (recursive) {
            DWORD a = GetFileAttributesA(argv[i]);
            if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) {
                ret |= apply_chflags_recursive(argv[i], set_mask, clear_mask, unblock_stream, verbose);
                continue;
            }
        }
        ret |= apply_chflags_file(argv[i], set_mask, clear_mask, unblock_stream, verbose);
    }
    return ret;
}

/* ========================================================================= */
/*                            5. NICE & RENICE                               */
/* ========================================================================= */

static DWORD priority_from_nice(int nice_val) {
    if (nice_val <= -15) return REALTIME_PRIORITY_CLASS;
    if (nice_val <= -5) return HIGH_PRIORITY_CLASS;
    if (nice_val < 0) return ABOVE_NORMAL_PRIORITY_CLASS;
    if (nice_val == 0) return NORMAL_PRIORITY_CLASS;
    if (nice_val <= 10) return BELOW_NORMAL_PRIORITY_CLASS;
    return IDLE_PRIORITY_CLASS;
}

int cmd_nice(Shell *self, int argc, char **argv) {
    int nice_adj = 10; /* Default BSD nice adjustment */
    int cmd_idx = 1;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-n") == 0 && i + 1 < argc) {
            nice_adj = atoi(argv[++i]);
        } else if (argv[i][0] == '-' && isdigit((unsigned char)argv[i][1])) {
            nice_adj = atoi(argv[i] + 1);
        } else if (argv[i][0] != '-') {
            cmd_idx = i;
            break;
        }
    }

    if (cmd_idx >= argc) {
        /* Print current nice value */
        DWORD pclass = GetPriorityClass(GetCurrentProcess());
        int cur_nice = 0;
        if (pclass == IDLE_PRIORITY_CLASS) cur_nice = 19;
        else if (pclass == BELOW_NORMAL_PRIORITY_CLASS) cur_nice = 5;
        else if (pclass == NORMAL_PRIORITY_CLASS) cur_nice = 0;
        else if (pclass == ABOVE_NORMAL_PRIORITY_CLASS) cur_nice = -5;
        else if (pclass == HIGH_PRIORITY_CLASS) cur_nice = -10;
        printf("%d\n", cur_nice);
        return 0;
    }

    DWORD prev_pclass = GetPriorityClass(GetCurrentProcess());
    DWORD pclass = priority_from_nice(nice_adj);
    SetPriorityClass(GetCurrentProcess(), pclass);

    int res = shell_execute_argv(self, argc - cmd_idx, argv + cmd_idx);
    if (prev_pclass) SetPriorityClass(GetCurrentProcess(), prev_pclass);
    return res;
}

int cmd_renice(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 3) {
        fprintf(stderr, "usage: renice [-n priority] pid ...\n");
        return 1;
    }

    int priority = 0;
    int pid_start = 1;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-n") == 0 && i + 1 < argc) {
            priority = atoi(argv[++i]);
        } else if (argv[i][0] != '-') {
            if (i == 1) {
                priority = atoi(argv[1]);
                pid_start = 2;
                break;
            }
            pid_start = i;
            break;
        }
    }

    DWORD pclass = priority_from_nice(priority);
    int errors = 0;

    for (int i = pid_start; i < argc; i++) {
        DWORD pid = (DWORD)atoi(argv[i]);
        if (pid == 0) continue;

        HANDLE hProc = OpenProcess(PROCESS_SET_INFORMATION | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!hProc) {
            fprintf(stderr, "renice: %lu: access denied or process not found\n", pid);
            errors++;
            continue;
        }

        if (SetPriorityClass(hProc, pclass)) {
            printf("%lu: priority class changed to %s\n", pid,
                   pclass == IDLE_PRIORITY_CLASS ? "idle" :
                   pclass == BELOW_NORMAL_PRIORITY_CLASS ? "below normal" :
                   pclass == NORMAL_PRIORITY_CLASS ? "normal" :
                   pclass == ABOVE_NORMAL_PRIORITY_CLASS ? "above normal" : "high");
        } else {
            fprintf(stderr, "renice: %lu: failed to set priority\n", pid);
            errors++;
        }
        CloseHandle(hProc);
    }
    return errors ? 1 : 0;
}

/* ========================================================================= */
/*                                  6. XXD                                   */
/* ========================================================================= */

int cmd_xxd(Shell *self, int argc, char **argv) {
    (void)self;
    int cols = 16;
    bool plain = false;
    bool reverse = false;
    bool c_include = false;
    bool uppercase = false;
    long long length = -1;
    long long seek = 0;
    const char *infile = NULL;
    const char *outfile = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-c") == 0 && i + 1 < argc) cols = atoi(argv[++i]);
        else if (strcmp(argv[i], "-p") == 0 || strcmp(argv[i], "-ps") == 0) plain = true;
        else if (strcmp(argv[i], "-r") == 0) reverse = true;
        else if (strcmp(argv[i], "-i") == 0) c_include = true;
        else if (strcmp(argv[i], "-u") == 0) uppercase = true;
        else if (strcmp(argv[i], "-l") == 0 && i + 1 < argc) length = atoll(argv[++i]);
        else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) seek = atoll(argv[++i]);
        else if (argv[i][0] != '-') {
            if (!infile) infile = argv[i];
            else if (!outfile) outfile = argv[i];
        }
    }

    FILE *fin = infile ? fopen(infile, reverse ? "r" : "rb") : stdin;
    if (!fin) {
        fprintf(stderr, "xxd: cannot open %s\n", infile ? infile : "stdin");
        return 1;
    }

    FILE *fout = outfile ? fopen(outfile, reverse ? "wb" : "w") : stdout;
    if (!fout) {
        if (fin != stdin) fclose(fin);
        fprintf(stderr, "xxd: cannot open %s\n", outfile);
        return 1;
    }

    if (reverse) {
        /* Reconstruct binary from hex */
        int ch;
        int hi = -1;
        while ((ch = fgetc(fin)) != EOF) {
            int val = -1;
            if (ch >= '0' && ch <= '9') val = ch - '0';
            else if (ch >= 'a' && ch <= 'f') val = ch - 'a' + 10;
            else if (ch >= 'A' && ch <= 'F') val = ch - 'A' + 10;
            if (val >= 0) {
                if (hi < 0) {
                    hi = val;
                } else {
                    fputc((hi << 4) | val, fout);
                    hi = -1;
                }
            }
        }
    } else if (c_include) {
        /* Output C header format */
        const char *varname = infile ? "data" : "payload";
        fprintf(fout, "unsigned char %s[] = {\n  ", varname);
        unsigned char buf[1024];
        if (seek < 0) seek = 0;
        if (seek > 0 && _fseeki64(fin, seek, SEEK_SET) != 0) {
            fprintf(stderr, "xxd: seek failed\n");
            if (fin != stdin) fclose(fin);
            if (fout != stdout) fclose(fout);
            return 1;
        }
        unsigned long long total = 0;
        int line_items = 0;
        while (!self || self->running) {
            size_t to_read = sizeof(buf);
            if (length >= 0 && total + to_read > (size_t)length) {
                to_read = (size_t)length - total;
            }
            if (to_read == 0) break;
            size_t rd = fread(buf, 1, to_read, fin);
            if (rd == 0) break;
            for (size_t i = 0; i < rd; i++) {
                if (total > 0) fprintf(fout, ", ");
                if (line_items >= 12) {
                    fprintf(fout, "\n  ");
                    line_items = 0;
                }
                fprintf(fout, uppercase ? "0X%02X" : "0x%02x", buf[i]);
                total++;
                line_items++;
            }
        }
        fprintf(fout, "\n};\nunsigned int %s_len = %llu;\n", varname, total);
    } else {
        if (cols <= 0 || cols > 1024) cols = 16;
        if (seek < 0) seek = 0;
        if (seek > 0 && _fseeki64(fin, seek, SEEK_SET) != 0) {
            fprintf(stderr, "xxd: seek failed\n");
            if (fin != stdin) fclose(fin);
            if (fout != stdout) fclose(fout);
            return 1;
        }
        unsigned char *buf = (unsigned char *)malloc(cols);
        if (!buf) {
            if (fin != stdin) fclose(fin);
            if (fout != stdout) fclose(fout);
            return 1;
        }
        unsigned long long offset = (unsigned long long)seek;
        unsigned long long total = 0;

        while (!self || self->running) {
            size_t to_read = cols;
            if (length >= 0 && total + to_read > (size_t)length) {
                to_read = (size_t)length - total;
            }
            if (to_read == 0) break;
            size_t rd = fread(buf, 1, to_read, fin);
            if (rd == 0) break;

            if (plain) {
                for (size_t i = 0; i < rd; i++) {
                    fprintf(fout, uppercase ? "%02X" : "%02x", buf[i]);
                }
                fprintf(fout, "\n");
            } else {
                fprintf(fout, uppercase ? "%08llX: " : "%08llx: ", offset);
                for (int i = 0; i < cols; i++) {
                    if (i < (int)rd) fprintf(fout, uppercase ? "%02X" : "%02x", buf[i]);
                    else fprintf(fout, "  ");
                    if (i % 2 == 1) fprintf(fout, " ");
                }
                fprintf(fout, " ");
                for (size_t i = 0; i < rd; i++) {
                    char c = buf[i];
                    fputc((c >= 32 && c <= 126) ? c : '.', fout);
                }
                fprintf(fout, "\n");
            }
            offset += rd;
            total += rd;
        }
        free(buf);
    }

    if (fin != stdin) fclose(fin);
    if (fout != stdout) fclose(fout);
    return 0;
}

/* ========================================================================= */
/*                                 7. SHRED                                  */
/* ========================================================================= */

int cmd_shred(Shell *self, int argc, char **argv) {
    (void)self;
    int iterations = 3;
    bool zero_fill = false;
    bool unlink_file = false;
    bool verbose = false;
    bool force = false;
    int file_start = argc;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-n") == 0 && i + 1 < argc) iterations = atoi(argv[++i]);
        else if (strncmp(argv[i], "-n", 2) == 0) iterations = atoi(argv[i] + 2);
        else if (strcmp(argv[i], "-z") == 0 || strcmp(argv[i], "--zero") == 0) zero_fill = true;
        else if (strcmp(argv[i], "-u") == 0 || strcmp(argv[i], "--remove") == 0) unlink_file = true;
        else if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "--verbose") == 0) verbose = true;
        else if (strcmp(argv[i], "-f") == 0 || strcmp(argv[i], "--force") == 0) force = true;
        else if (argv[i][0] != '-') {
            file_start = i;
            break;
        }
    }

    if (file_start >= argc) {
        fprintf(stderr, "usage: shred [-u] [-n iterations] [-z] [-v] [-f] file ...\n");
        return 1;
    }
    if (iterations < 1) {
        fprintf(stderr, "shred: iteration count must be positive\n");
        return 1;
    }

    HCRYPTPROV hCrypt = 0;
    if (!CryptAcquireContextA(&hCrypt, NULL, NULL, PROV_RSA_FULL,
                              CRYPT_VERIFYCONTEXT | CRYPT_SILENT)) {
        fprintf(stderr, "shred: secure random source is unavailable\n");
        return 1;
    }

    const size_t chunk_sz = 65536;
    char *chunk = (char *)malloc(chunk_sz);
    if (!chunk) {
        fprintf(stderr, "shred: out of memory\n");
        CryptReleaseContext(hCrypt, 0);
        return 1;
    }
    int errors = 0;

    for (int i = file_start; i < argc; i++) {
        if (argv[i][0] == '-') continue;
        const char *filename = argv[i];

        if (force) {
            DWORD attr = GetFileAttributesA(filename);
            if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_READONLY)) {
                if (!SetFileAttributesA(filename, attr & ~FILE_ATTRIBUTE_READONLY)) {
                    fprintf(stderr, "shred: %s: cannot remove read-only attribute\n", filename);
                    errors++;
                    continue;
                }
            }
        }

        HANDLE hFile = CreateFileA(filename, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_FLAG_WRITE_THROUGH, NULL);
        if (hFile == INVALID_HANDLE_VALUE) {
            fprintf(stderr, "shred: %s: cannot open file for writing\n", filename);
            errors++;
            continue;
        }

        LARGE_INTEGER fsz;
        if (!GetFileSizeEx(hFile, &fsz)) {
            fprintf(stderr, "shred: %s: cannot determine file size\n", filename);
            errors++;
            CloseHandle(hFile);
            continue;
        }

        bool file_ok = true;
        for (int it = 1; it <= iterations; it++) {
            if (verbose) printf("shred: %s: pass %d/%d (random)...\n", filename, it, iterations + (zero_fill ? 1 : 0));
            LARGE_INTEGER zero = {0};
            if (!SetFilePointerEx(hFile, zero, NULL, FILE_BEGIN)) {
                file_ok = false;
                break;
            }
            long long remaining = fsz.QuadPart;
            while (remaining > 0) {
                DWORD to_write = (DWORD)((remaining < (long long)chunk_sz) ? remaining : chunk_sz);
                if (!CryptGenRandom(hCrypt, to_write, (BYTE *)chunk)) {
                    file_ok = false;
                    break;
                }
                DWORD written = 0;
                if (!WriteFile(hFile, chunk, to_write, &written, NULL) || written == 0) {
                    file_ok = false;
                    break;
                }
                remaining -= written;
            }
            if (!file_ok || !FlushFileBuffers(hFile)) {
                file_ok = false;
                break;
            }
        }

        if (file_ok && zero_fill) {
            if (verbose) printf("shred: %s: pass %d/%d (zero)...\n", filename, iterations + 1, iterations + 1);
            LARGE_INTEGER zero = {0};
            if (!SetFilePointerEx(hFile, zero, NULL, FILE_BEGIN)) file_ok = false;
            memset(chunk, 0, chunk_sz);
            long long remaining = fsz.QuadPart;
            while (file_ok && remaining > 0) {
                DWORD to_write = (DWORD)((remaining < (long long)chunk_sz) ? remaining : chunk_sz);
                DWORD written = 0;
                if (!WriteFile(hFile, chunk, to_write, &written, NULL) || written == 0) {
                    file_ok = false;
                    break;
                }
                remaining -= written;
            }
            if (!file_ok || !FlushFileBuffers(hFile)) file_ok = false;
        }

        if (!file_ok) {
            fprintf(stderr, "shred: %s: overwrite failed\n", filename);
            errors++;
            CloseHandle(hFile);
            continue;
        }

        if (unlink_file) {
            /* Truncate file to 0 bytes before unlinking */
            LARGE_INTEGER zero = {0};
            if (!SetFilePointerEx(hFile, zero, NULL, FILE_BEGIN) || !SetEndOfFile(hFile)) {
                fprintf(stderr, "shred: %s: cannot truncate file\n", filename);
                errors++;
                CloseHandle(hFile);
                continue;
            }
            CloseHandle(hFile);
            if (!DeleteFileA(filename)) {
                fprintf(stderr, "shred: %s: cannot remove file\n", filename);
                errors++;
            } else if (verbose) {
                printf("shred: %s: removed\n", filename);
            }
        } else {
            CloseHandle(hFile);
        }
    }

    SecureZeroMemory(chunk, chunk_sz);
    free(chunk);
    if (hCrypt) CryptReleaseContext(hCrypt, 0);
    return errors ? 1 : 0;
}
