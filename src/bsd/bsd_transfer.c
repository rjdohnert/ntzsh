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
#include <time.h>

/* ========================================================================= */
/*                                1. ROBOCOPY                                */
/* ========================================================================= */

static void delete_directory_recursive_depth(const char *dir, int depth) {
    if (!dir || depth > 64) return;
    DWORD attr = GetFileAttributesA(dir);
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_REPARSE_POINT)) {
        RemoveDirectoryA(dir);
        return;
    }
    char search_pattern[MAX_PATH];
    int sn = snprintf(search_pattern, sizeof(search_pattern), "%s\\*", dir);
    if (sn < 0 || sn >= (int)sizeof(search_pattern)) return;
    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(search_pattern, &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
            char subpath[MAX_PATH];
            int pn = snprintf(subpath, sizeof(subpath), "%s\\%s", dir, fd.cFileName);
            if (pn < 0 || pn >= (int)sizeof(subpath)) continue;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) RemoveDirectoryA(subpath);
                else delete_directory_recursive_depth(subpath, depth + 1);
            } else {
                SetFileAttributesA(subpath, FILE_ATTRIBUTE_NORMAL);
                DeleteFileA(subpath);
            }
        } while (FindNextFileA(hFind, &fd));
        FindClose(hFind);
    }
    RemoveDirectoryA(dir);
}

static void delete_directory_recursive(const char *dir) {
    delete_directory_recursive_depth(dir, 0);
}

typedef struct RobocopyOpts {
    char source[MAX_PATH];
    char dest[MAX_PATH];
    char file_patterns[32][64];
    int pattern_count;
    char exclude_files[32][64];
    int xf_count;
    char exclude_dirs[32][64];
    int xd_count;
    bool subdirs;            /* /S */
    bool empty_subdirs;      /* /E */
    int max_level;           /* /LEV:n */
    bool move_files;         /* /MOV */
    bool move_all;           /* /MOVE */
    bool purge;              /* /PURGE */
    bool mirror;             /* /MIR */
    bool list_only;          /* /L */
    bool no_file_list;       /* /NFL */
    bool no_dir_list;        /* /NDL */
    bool no_progress;        /* /NP */
    int retries;             /* /R:n */
    int wait_sec;            /* /W:n */

    /* Statistics */
    long long total_dirs;
    long long copied_dirs;
    long long total_files;
    long long copied_files;
    long long skipped_files;
    long long failed_files;
    long long total_bytes;
    long long copied_bytes;
} RobocopyOpts;

static bool match_wildcard(const char *pattern, const char *text) {
    if (!pattern || !text) return false;
    if (strcmp(pattern, "*.*") == 0 || strcmp(pattern, "*") == 0) return true;
    const char *star_pat = NULL;
    const char *star_txt = NULL;
    while (*text) {
        if (*pattern == '*') {
            while (*pattern == '*') pattern++;
            if (!*pattern) return true;
            star_pat = pattern;
            star_txt = text;
        } else if (*pattern == '?' || tolower((unsigned char)*pattern) == tolower((unsigned char)*text)) {
            pattern++;
            text++;
        } else if (star_pat) {
            pattern = star_pat;
            text = ++star_txt;
        } else {
            return false;
        }
    }
    while (*pattern == '*') pattern++;
    return *pattern == '\0';
}

static bool is_excluded_file(const char *name, RobocopyOpts *opts) {
    for (int i = 0; i < opts->xf_count; i++) {
        if (match_wildcard(opts->exclude_files[i], name)) return true;
    }
    return false;
}

static bool is_excluded_dir(const char *name, RobocopyOpts *opts) {
    for (int i = 0; i < opts->xd_count; i++) {
        if (match_wildcard(opts->exclude_dirs[i], name)) return true;
    }
    return false;
}

static bool matches_patterns(const char *name, RobocopyOpts *opts) {
    if (opts->pattern_count == 0) return true;
    for (int i = 0; i < opts->pattern_count; i++) {
        if (match_wildcard(opts->file_patterns[i], name)) return true;
    }
    return false;
}

static void robocopy_sync_dir(const char *src_dir, const char *dst_dir, int cur_level, RobocopyOpts *opts) {
    if (cur_level > 64) return;
    if (opts->max_level > 0 && cur_level > opts->max_level) return;

    if (!opts->list_only) {
        CreateDirectoryA(dst_dir, NULL);
    }
    opts->total_dirs++;
    opts->copied_dirs++;
    if (!opts->no_dir_list) {
        printf("                       New Dir          %s\\\n", dst_dir);
    }

    /* 1. Process files in current directory */
    char search_pattern[MAX_PATH];
    int spn = snprintf(search_pattern, sizeof(search_pattern), "%s\\*", src_dir);
    if (spn < 0 || spn >= (int)sizeof(search_pattern)) return;
    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(search_pattern, &fd);

    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;

            if (is_excluded_file(fd.cFileName, opts)) continue;
            if (!matches_patterns(fd.cFileName, opts)) continue;

            unsigned long long fsz = (((unsigned long long)fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
            opts->total_files++;
            opts->total_bytes += fsz;

            char src_file[MAX_PATH], dst_file[MAX_PATH];
            int n1 = snprintf(src_file, sizeof(src_file), "%s\\%s", src_dir, fd.cFileName);
            int n2 = snprintf(dst_file, sizeof(dst_file), "%s\\%s", dst_dir, fd.cFileName);
            if (n1 < 0 || n1 >= (int)sizeof(src_file) || n2 < 0 || n2 >= (int)sizeof(dst_file)) {
                opts->failed_files++;
                continue;
            }

            bool needs_copy = true;
            WIN32_FIND_DATAA dst_fd;
            HANDLE hDst = FindFirstFileA(dst_file, &dst_fd);
            if (hDst != INVALID_HANDLE_VALUE) {
                FindClose(hDst);
                unsigned long long dst_sz = (((unsigned long long)dst_fd.nFileSizeHigh) << 32) | dst_fd.nFileSizeLow;
                if (dst_sz == fsz && CompareFileTime(&fd.ftLastWriteTime, &dst_fd.ftLastWriteTime) <= 0) {
                    needs_copy = false;
                }
            }

            if (!needs_copy) {
                opts->skipped_files++;
                continue;
            }

            if (!opts->no_file_list) {
                printf("          New File      %10llu\t%s\n", fsz, fd.cFileName);
            }

            if (!opts->list_only) {
                BOOL cp_res = FALSE;
                for (int r = 0; r <= opts->retries; r++) {
                    cp_res = CopyFileA(src_file, dst_file, FALSE);
                    if (cp_res) break;
                    if (r < opts->retries && opts->wait_sec > 0) Sleep((DWORD)opts->wait_sec * 1000u);
                }
                if (cp_res) {
                    opts->copied_files++;
                    opts->copied_bytes += fsz;
                    if (opts->move_files || opts->move_all) {
                        DeleteFileA(src_file);
                    }
                } else {
                    opts->failed_files++;
                    fprintf(stderr, "ERROR %lu: %s -> %s\n", GetLastError(), src_file, dst_file);
                }
            } else {
                opts->copied_files++;
                opts->copied_bytes += fsz;
            }
        } while (FindNextFileA(hFind, &fd));
        FindClose(hFind);
    }

    /* 2. Process subdirectories */
    if (opts->subdirs || opts->empty_subdirs || opts->mirror) {
        hFind = FindFirstFileA(search_pattern, &fd);
        if (hFind != INVALID_HANDLE_VALUE) {
            do {
                if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
                if (is_excluded_dir(fd.cFileName, opts)) continue;

                char sub_src[MAX_PATH], sub_dst[MAX_PATH];
                int n1 = snprintf(sub_src, sizeof(sub_src), "%s\\%s", src_dir, fd.cFileName);
                int n2 = snprintf(sub_dst, sizeof(sub_dst), "%s\\%s", dst_dir, fd.cFileName);
                if (n1 < 0 || n1 >= (int)sizeof(sub_src) || n2 < 0 || n2 >= (int)sizeof(sub_dst)) continue;

                robocopy_sync_dir(sub_src, sub_dst, cur_level + 1, opts);

                if ((opts->move_all) && !opts->list_only) {
                    RemoveDirectoryA(sub_src);
                }
            } while (FindNextFileA(hFind, &fd));
            FindClose(hFind);
        }
    }

    /* 3. Handle PURGE / MIRROR */
    if (opts->purge || opts->mirror) {
        char dst_search[MAX_PATH];
        int dsn = snprintf(dst_search, sizeof(dst_search), "%s\\*", dst_dir);
        if (dsn < 0 || dsn >= (int)sizeof(dst_search)) return;
        hFind = FindFirstFileA(dst_search, &fd);
        if (hFind != INVALID_HANDLE_VALUE) {
            do {
                if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
                char test_src[MAX_PATH], target_dst[MAX_PATH];
                int n1 = snprintf(test_src, sizeof(test_src), "%s\\%s", src_dir, fd.cFileName);
                int n2 = snprintf(target_dst, sizeof(target_dst), "%s\\%s", dst_dir, fd.cFileName);
                if (n1 < 0 || n1 >= (int)sizeof(test_src) || n2 < 0 || n2 >= (int)sizeof(target_dst)) continue;

                DWORD src_attr = GetFileAttributesA(test_src);
                if (src_attr == INVALID_FILE_ATTRIBUTES) {
                    if (!opts->list_only) {
                        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                            /* Recursive delete extra dir */
                            delete_directory_recursive(target_dst);
                        } else {
                            DeleteFileA(target_dst);
                        }
                    }
                    if (!opts->no_file_list) printf("          *EXTRA File   \t%s\n", fd.cFileName);
                }
            } while (FindNextFileA(hFind, &fd));
            FindClose(hFind);
        }
    }
}

int cmd_robocopy(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 3) {
        fprintf(stderr, "-------------------------------------------------------------------------------\n");
        fprintf(stderr, "   ROBOCOPY     ::     Robust File Copy for Windows\n");
        fprintf(stderr, "-------------------------------------------------------------------------------\n\n");
        fprintf(stderr, "  Usage :: ROBOCOPY source destination [file [file ...]] [options]\n\n");
        fprintf(stderr, "           source :: Source Directory (drive:\\path or \\\\server\\share\\path).\n");
        fprintf(stderr, "      destination :: Destination Dir  (drive:\\path or \\\\server\\share\\path).\n");
        fprintf(stderr, "             file :: File(s) to copy  (names/wildcards: default is \"*.*\").\n");
        fprintf(stderr, "          options :: /S, /E, /LEV:n, /MOV, /MOVE, /PURGE, /MIR, /L, /XF, /XD\n");
        return 16;
    }

    RobocopyOpts opts;
    memset(&opts, 0, sizeof(opts));
    opts.retries = 1;
    opts.wait_sec = 1;

    strncpy(opts.source, argv[1], MAX_PATH - 1);
    strncpy(opts.dest, argv[2], MAX_PATH - 1);

    for (int i = 3; i < argc; i++) {
        const char *arg = argv[i];
        if (_stricmp(arg, "/S") == 0) opts.subdirs = true;
        else if (_stricmp(arg, "/E") == 0) { opts.empty_subdirs = true; opts.subdirs = true; }
        else if (_strnicmp(arg, "/LEV:", 5) == 0) opts.max_level = atoi(arg + 5);
        else if (_stricmp(arg, "/MOV") == 0) opts.move_files = true;
        else if (_stricmp(arg, "/MOVE") == 0) opts.move_all = true;
        else if (_stricmp(arg, "/PURGE") == 0) opts.purge = true;
        else if (_stricmp(arg, "/MIR") == 0) { opts.mirror = true; opts.empty_subdirs = true; opts.subdirs = true; opts.purge = true; }
        else if (_stricmp(arg, "/L") == 0) opts.list_only = true;
        else if (_stricmp(arg, "/NFL") == 0) opts.no_file_list = true;
        else if (_stricmp(arg, "/NDL") == 0) opts.no_dir_list = true;
        else if (_stricmp(arg, "/NP") == 0) opts.no_progress = true;
        else if (_strnicmp(arg, "/R:", 3) == 0) {
            int r = atoi(arg + 3);
            if (r < 0) r = 0;
            if (r > 1000000) r = 1000000;
            opts.retries = r;
        } else if (_strnicmp(arg, "/W:", 3) == 0) {
            int w = atoi(arg + 3);
            if (w < 0) w = 0;
            if (w > 3600) w = 3600;
            opts.wait_sec = w;
        }
        else if (_stricmp(arg, "/XF") == 0) {
            while (i + 1 < argc && argv[i + 1][0] != '/') {
                if (opts.xf_count < 32) strncpy(opts.exclude_files[opts.xf_count++], argv[++i], 63);
                else i++;
            }
        } else if (_stricmp(arg, "/XD") == 0) {
            while (i + 1 < argc && argv[i + 1][0] != '/') {
                if (opts.xd_count < 32) strncpy(opts.exclude_dirs[opts.xd_count++], argv[++i], 63);
                else i++;
            }
        } else if (arg[0] != '/') {
            if (opts.pattern_count < 32) strncpy(opts.file_patterns[opts.pattern_count++], arg, 63);
        }
    }

    if (opts.pattern_count == 0) {
        strcpy(opts.file_patterns[0], "*.*");
        opts.pattern_count = 1;
    }

    /* Print Header Banner */
    time_t now = time(NULL);
    char time_str[64];
    strftime(time_str, sizeof(time_str), "%a %b %d %H:%M:%S %Y", localtime(&now));

    printf("-------------------------------------------------------------------------------\n");
    printf("   ROBOCOPY     ::     Robust File Copy for Windows\n");
    printf("-------------------------------------------------------------------------------\n\n");
    printf("  Started : %s\n", time_str);
    printf("   Source : %s\\\n", opts.source);
    printf("     Dest : %s\\\n\n", opts.dest);
    printf("    Files : ");
    for (int p = 0; p < opts.pattern_count; p++) printf("%s ", opts.file_patterns[p]);
    printf("\n\n  Options : %s%s%s%s\n\n",
           opts.subdirs ? "/S " : "",
           opts.empty_subdirs ? "/E " : "",
           opts.mirror ? "/MIR " : "",
           opts.list_only ? "/L " : "");
    printf("-------------------------------------------------------------------------------\n\n");

    robocopy_sync_dir(opts.source, opts.dest, 1, &opts);

    /* Print Summary Footer */
    now = time(NULL);
    struct tm *tm_end = localtime(&now);
    if (tm_end) {
        strftime(time_str, sizeof(time_str), "%a %b %d %H:%M:%S %Y", tm_end);
    } else {
        snprintf(time_str, sizeof(time_str), "unknown");
    }

    printf("\n-------------------------------------------------------------------------------\n");
    printf("               Total    Copied   Skipped  Mismatch    FAILED    Extras\n");
    printf("    Dirs :  %8lld  %8lld  %8d  %8d  %8d  %8d\n",
           opts.total_dirs, opts.copied_dirs, 0, 0, 0, 0);
    printf("   Files :  %8lld  %8lld  %8lld  %8d  %8lld  %8d\n",
           opts.total_files, opts.copied_files, opts.skipped_files, 0, opts.failed_files, 0);
    printf("   Bytes :  %8.2f m %8.2f m         0         0  %8d         0\n",
           (double)opts.total_bytes / (1024.0 * 1024.0),
           (double)opts.copied_bytes / (1024.0 * 1024.0), 0);
    printf("   Ended : %s\n", time_str);
    printf("-------------------------------------------------------------------------------\n");

    return (opts.failed_files > 0) ? 8 : (opts.copied_files > 0 ? 1 : 0);
}

/* ========================================================================= */
/*                                  2. XCOPY                                 */
/* ========================================================================= */

typedef struct XcopyOpts {
    bool subdirs;          /* /S */
    bool empty_subdirs;    /* /E */
    bool suppress_prompt;  /* /Y */
    bool quiet;            /* /Q */
    bool full_names;       /* /F */
    bool list_only;        /* /L */
    bool hidden_system;    /* /H */
    bool overwrite_ro;     /* /R */
    bool tree_only;        /* /T */
    bool update_only;      /* /U */
    bool copy_attr;        /* /K */
    bool date_check;       /* /D */
    FILETIME cutoff_time;
    int files_copied;
} XcopyOpts;

static void xcopy_walk(const char *src_dir, const char *dst_dir, XcopyOpts *opts, int depth) {
    if (depth > 64) return;
    if (!opts->list_only) {
        CreateDirectoryA(dst_dir, NULL);
    }

    char search[MAX_PATH];
    int sn = snprintf(search, sizeof(search), "%s\\*", src_dir);
    if (sn <= 0 || sn >= (int)sizeof(search)) return;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(search, &fd);
    if (h == INVALID_HANDLE_VALUE) return;

    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
        if (!opts->hidden_system && (fd.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) continue;

        char src_sub[MAX_PATH], dst_sub[MAX_PATH];
        int s1 = snprintf(src_sub, sizeof(src_sub), "%s\\%s", src_dir, fd.cFileName);
        int s2 = snprintf(dst_sub, sizeof(dst_sub), "%s\\%s", dst_dir, fd.cFileName);
        if (s1 <= 0 || s1 >= (int)sizeof(src_sub) || s2 <= 0 || s2 >= (int)sizeof(dst_sub)) continue;

        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
            if (opts->subdirs || opts->empty_subdirs) {
                xcopy_walk(src_sub, dst_sub, opts, depth + 1);
            }
        } else {
            if (opts->tree_only) continue;

            if (opts->update_only) {
                if (GetFileAttributesA(dst_sub) == INVALID_FILE_ATTRIBUTES) continue;
            }

            if (opts->date_check) {
                WIN32_FIND_DATAA dst_fd;
                HANDLE hd = FindFirstFileA(dst_sub, &dst_fd);
                if (hd != INVALID_HANDLE_VALUE) {
                    FindClose(hd);
                    if (CompareFileTime(&fd.ftLastWriteTime, &dst_fd.ftLastWriteTime) <= 0) continue;
                }
            }

            if (opts->full_names) {
                printf("%s -> %s\n", src_sub, dst_sub);
            } else if (!opts->quiet) {
                printf("%s\n", src_sub);
            }

            if (!opts->list_only) {
                if (opts->overwrite_ro) {
                    DWORD a = GetFileAttributesA(dst_sub);
                    if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_READONLY)) {
                        SetFileAttributesA(dst_sub, a & ~FILE_ATTRIBUTE_READONLY);
                    }
                }
                if (CopyFileA(src_sub, dst_sub, FALSE)) {
                    if (opts->copy_attr) {
                        SetFileAttributesA(dst_sub, fd.dwFileAttributes);
                    }
                    opts->files_copied++;
                }
            } else {
                opts->files_copied++;
            }
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

int cmd_xcopy(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 3) {
        fprintf(stderr, "usage: xcopy source destination [/A | /M] [/D[:date]] [/P] [/S [/E]] [/V] [/W]\n");
        fprintf(stderr, "             [/C] [/I] [/Q] [/F] [/L] [/G] [/H] [/R] [/T] [/U] [/K] [/N] [/O]\n");
        fprintf(stderr, "             [/X] [/Y | /-Y] [/Z] [/B]\n");
        return 4;
    }

    XcopyOpts opts;
    memset(&opts, 0, sizeof(opts));
    opts.suppress_prompt = true;

    const char *src = NULL;
    const char *dst = NULL;

    for (int i = 1; i < argc; i++) {
        if (_stricmp(argv[i], "/S") == 0) opts.subdirs = true;
        else if (_stricmp(argv[i], "/E") == 0) { opts.empty_subdirs = true; opts.subdirs = true; }
        else if (_stricmp(argv[i], "/Y") == 0) opts.suppress_prompt = true;
        else if (_stricmp(argv[i], "/-Y") == 0) opts.suppress_prompt = false;
        else if (_stricmp(argv[i], "/Q") == 0) opts.quiet = true;
        else if (_stricmp(argv[i], "/F") == 0) opts.full_names = true;
        else if (_stricmp(argv[i], "/L") == 0) opts.list_only = true;
        else if (_stricmp(argv[i], "/H") == 0) opts.hidden_system = true;
        else if (_stricmp(argv[i], "/R") == 0) opts.overwrite_ro = true;
        else if (_stricmp(argv[i], "/T") == 0) opts.tree_only = true;
        else if (_stricmp(argv[i], "/U") == 0) opts.update_only = true;
        else if (_stricmp(argv[i], "/K") == 0) opts.copy_attr = true;
        else if (_strnicmp(argv[i], "/D", 2) == 0) opts.date_check = true;
        else if (argv[i][0] != '/') {
            if (!src) src = argv[i];
            else if (!dst) dst = argv[i];
        }
    }

    if (!src || !dst) {
        fprintf(stderr, "xcopy: invalid number of parameters\n");
        return 4;
    }

    DWORD src_attr = GetFileAttributesA(src);
    if (src_attr == INVALID_FILE_ATTRIBUTES) {
        fprintf(stderr, "File not found - %s\n", src);
        return 1;
    }

    if (src_attr & FILE_ATTRIBUTE_DIRECTORY) {
        xcopy_walk(src, dst, &opts, 0);
    } else {
        /* Single file copy */
        char dst_path[MAX_PATH];
        strncpy(dst_path, dst, sizeof(dst_path) - 1);
        dst_path[sizeof(dst_path) - 1] = '\0';
        DWORD dst_attr = GetFileAttributesA(dst);
        if (dst_attr != INVALID_FILE_ATTRIBUTES && (dst_attr & FILE_ATTRIBUTE_DIRECTORY)) {
            const char *slash = strrchr(src, '\\');
            if (!slash) slash = strrchr(src, '/');
            const char *fn = slash ? (slash + 1) : src;
            snprintf(dst_path, sizeof(dst_path), "%s\\%s", dst, fn);
        }
        if (opts.full_names) printf("%s -> %s\n", src, dst_path);
        else if (!opts.quiet) printf("%s\n", src);
        if (!opts.list_only) {
            if (CopyFileA(src, dst_path, FALSE)) opts.files_copied++;
        } else {
            opts.files_copied++;
        }
    }

    printf("%d File(s) copied\n", opts.files_copied);
    return 0;
}

/* ========================================================================= */
/*                                  3. RSYNC                                 */
/* ========================================================================= */

typedef struct RsyncOpts {
    bool verbose;         /* -v */
    bool quiet;           /* -q */
    bool recursive;       /* -r / -a */
    bool update;          /* -u */
    bool dry_run;         /* -n */
    bool delete_extra;    /* --delete */
    bool human;           /* -h */
    bool progress;        /* -P / --progress */
    char excludes[32][64];
    int exclude_count;
    char includes[32][64];
    int include_count;
    long long transferred_files;
    long long transferred_bytes;
} RsyncOpts;

static bool rsync_is_excluded(const char *name, RsyncOpts *opts) {
    for (int i = 0; i < opts->include_count; i++) {
        if (match_wildcard(opts->includes[i], name)) return false;
    }
    for (int i = 0; i < opts->exclude_count; i++) {
        if (match_wildcard(opts->excludes[i], name)) return true;
    }
    return false;
}

static void rsync_walk(const char *src, const char *dst, RsyncOpts *opts, int depth) {
    if (depth > 64) return;
    if (!opts->dry_run) {
        CreateDirectoryA(dst, NULL);
    }

    char search[MAX_PATH];
    int sn = snprintf(search, sizeof(search), "%s\\*", src);
    if (sn <= 0 || sn >= (int)sizeof(search)) return;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(search, &fd);
    if (h == INVALID_HANDLE_VALUE) return;

    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
        if (rsync_is_excluded(fd.cFileName, opts)) continue;

        char src_item[MAX_PATH], dst_item[MAX_PATH];
        int s1 = snprintf(src_item, sizeof(src_item), "%s\\%s", src, fd.cFileName);
        int s2 = snprintf(dst_item, sizeof(dst_item), "%s\\%s", dst, fd.cFileName);
        if (s1 <= 0 || s1 >= (int)sizeof(src_item) || s2 <= 0 || s2 >= (int)sizeof(dst_item)) continue;

        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
            if (opts->recursive) {
                rsync_walk(src_item, dst_item, opts, depth + 1);
            }
        } else {
            unsigned long long fsz = (((unsigned long long)fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
            WIN32_FIND_DATAA dst_fd;
            HANDLE hd = FindFirstFileA(dst_item, &dst_fd);
            bool should_copy = true;

            if (hd != INVALID_HANDLE_VALUE) {
                FindClose(hd);
                unsigned long long dsz = (((unsigned long long)dst_fd.nFileSizeHigh) << 32) | dst_fd.nFileSizeLow;
                if (dsz == fsz && CompareFileTime(&fd.ftLastWriteTime, &dst_fd.ftLastWriteTime) == 0) {
                    should_copy = false;
                } else if (opts->update && CompareFileTime(&fd.ftLastWriteTime, &dst_fd.ftLastWriteTime) <= 0) {
                    should_copy = false;
                }
            }

            if (should_copy) {
                if (opts->verbose || opts->progress) {
                    char posix_p[MAX_PATH];
                    path_to_unix(src_item, posix_p, sizeof(posix_p));
                    printf("%s\n", posix_p);
                }
                if (!opts->dry_run) {
                    if (CopyFileA(src_item, dst_item, FALSE)) {
                        /* Preserve mtime */
                        HANDLE hOut = CreateFileA(dst_item, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                                  NULL, OPEN_EXISTING, 0, NULL);
                        if (hOut != INVALID_HANDLE_VALUE) {
                            SetFileTime(hOut, NULL, NULL, &fd.ftLastWriteTime);
                            CloseHandle(hOut);
                        }
                    }
                }
                opts->transferred_files++;
                opts->transferred_bytes += fsz;
            }
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);

    if (opts->delete_extra) {
        char dst_search[MAX_PATH];
        int dsn = snprintf(dst_search, sizeof(dst_search), "%s\\*", dst);
        if (dsn > 0 && dsn < (int)sizeof(dst_search)) {
            h = FindFirstFileA(dst_search, &fd);
            if (h != INVALID_HANDLE_VALUE) {
                do {
                    if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
                    char test_s[MAX_PATH], del_d[MAX_PATH];
                    int t1 = snprintf(test_s, sizeof(test_s), "%s\\%s", src, fd.cFileName);
                    int t2 = snprintf(del_d, sizeof(del_d), "%s\\%s", dst, fd.cFileName);
                    if (t1 <= 0 || t1 >= (int)sizeof(test_s) || t2 <= 0 || t2 >= (int)sizeof(del_d)) continue;
                    if (GetFileAttributesA(test_s) == INVALID_FILE_ATTRIBUTES) {
                        if (opts->verbose) printf("deleting %s\n", fd.cFileName);
                        if (!opts->dry_run) {
                            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                                delete_directory_recursive(del_d);
                            } else {
                                DeleteFileA(del_d);
                            }
                        }
                    }
                } while (FindNextFileA(h, &fd));
                FindClose(h);
            }
        }
    }
}

int cmd_rsync(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 3) {
        fprintf(stderr, "usage: rsync [options] <source ...> <destination>\n");
        fprintf(stderr, "options: -a (archive), -v (verbose), -q (quiet), -r (recursive)\n");
        fprintf(stderr, "         -u (update), -n/--dry-run, --delete, --exclude=pat, -P/-progress\n");
        return 1;
    }

    RsyncOpts opts;
    memset(&opts, 0, sizeof(opts));

    const char *sources[64];
    int src_count = 0;
    const char *dest = NULL;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '-' && arg[1] != '-') {
            for (int c = 1; arg[c]; c++) {
                if (arg[c] == 'a') opts.recursive = true;
                else if (arg[c] == 'v') opts.verbose = true;
                else if (arg[c] == 'q') opts.quiet = true;
                else if (arg[c] == 'r') opts.recursive = true;
                else if (arg[c] == 'u') opts.update = true;
                else if (arg[c] == 'n') opts.dry_run = true;
                else if (arg[c] == 'h') opts.human = true;
                else if (arg[c] == 'P') opts.progress = true;
                else if (arg[c] == 'z') { /* compression */ }
            }
        } else if (strcmp(arg, "--archive") == 0) {
            opts.recursive = true;
        } else if (strcmp(arg, "--verbose") == 0) {
            opts.verbose = true;
        } else if (strcmp(arg, "--quiet") == 0) {
            opts.quiet = true;
        } else if (strcmp(arg, "--recursive") == 0) {
            opts.recursive = true;
        } else if (strcmp(arg, "--update") == 0) {
            opts.update = true;
        } else if (strcmp(arg, "--dry-run") == 0) {
            opts.dry_run = true;
        } else if (strcmp(arg, "--human-readable") == 0) {
            opts.human = true;
        } else if (strcmp(arg, "--progress") == 0) {
            opts.progress = true;
        } else if (strcmp(arg, "--delete") == 0) {
            opts.delete_extra = true;
        } else if (strncmp(arg, "--exclude=", 10) == 0) {
            if (opts.exclude_count < 32) strncpy(opts.excludes[opts.exclude_count++], arg + 10, 63);
        } else if (strncmp(arg, "--include=", 10) == 0) {
            if (opts.include_count < 32) strncpy(opts.includes[opts.include_count++], arg + 10, 63);
        } else if (arg[0] != '-') {
            if (src_count < 64) sources[src_count++] = arg;
        }
    }

    if (src_count < 2) {
        fprintf(stderr, "rsync: missing destination\n");
        return 1;
    }

    dest = sources[--src_count];

    for (int s = 0; s < src_count; s++) {
        char clean_src[MAX_PATH];
        strncpy(clean_src, sources[s], sizeof(clean_src) - 1);
        clean_src[sizeof(clean_src) - 1] = '\0';
        size_t slen = strlen(clean_src);
        while (slen > 1 && (clean_src[slen - 1] == '/' || clean_src[slen - 1] == '\\')) {
            clean_src[--slen] = '\0';
        }

        DWORD a = GetFileAttributesA(clean_src);
        if (a == INVALID_FILE_ATTRIBUTES) {
            fprintf(stderr, "rsync: %s: No such file or directory\n", clean_src);
            continue;
        }
        if (a & FILE_ATTRIBUTE_DIRECTORY) {
            rsync_walk(clean_src, dest, &opts, 0);
        } else {
            char dpath[MAX_PATH];
            strncpy(dpath, dest, sizeof(dpath) - 1);
            dpath[sizeof(dpath) - 1] = '\0';
            DWORD da = GetFileAttributesA(dest);
            if (da != INVALID_FILE_ATTRIBUTES && (da & FILE_ATTRIBUTE_DIRECTORY)) {
                const char *slash = strrchr(clean_src, '\\');
                if (!slash) slash = strrchr(clean_src, '/');
                const char *fn = slash ? (slash + 1) : clean_src;
                if (snprintf(dpath, sizeof(dpath), "%s\\%s", dest, fn) >= (int)sizeof(dpath)) {
                    fprintf(stderr, "rsync: destination path too long\n");
                    continue;
                }
            }
            if (opts.verbose) printf("%s\n", clean_src);
            if (!opts.dry_run) CopyFileA(clean_src, dpath, FALSE);
            opts.transferred_files++;
        }
    }

    if (!opts.quiet && opts.verbose) {
        printf("sent %lld bytes  received %lld bytes\n", opts.transferred_bytes, 0LL);
        printf("total size is %lld\n", opts.transferred_bytes);
    }
    return 0;
}
