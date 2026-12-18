/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "cmd_builtins.h"
#include "../core/shell.h"
#include "../path/path_utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include <conio.h>
#include <aclapi.h>

typedef struct DirEntry {
    char name[MAX_PATH];
    unsigned long long size;
    DWORD attributes;
    FILETIME write_time;
    FILETIME create_time;
    FILETIME access_time;
    char owner[128];
    bool is_dir;
} DirEntry;

typedef struct DirOptions {
    bool bare;              /* /b */
    bool wide;              /* /w */
    bool wide_col;          /* /d */
    bool lowercase;         /* /l */
    bool thousand_sep;      /* /c, /-c */
    bool recursive;         /* /s */
    bool pause;             /* /p */
    bool show_owner;        /* /q */
    bool show_streams;      /* /r */
    bool four_digit_year;   /* /4 */
    char sort_field;        /* /o: n, s, e, d, g */
    bool sort_reverse;
    char time_field;        /* /t: w, c, a */
    bool attr_filter;       /* /a */
    DWORD attr_include;
    DWORD attr_exclude;
} DirOptions;

static void join_path(char *dest, size_t dest_len, const char *dir, const char *sub) {
    size_t dlen = strlen(dir);
    if (dlen > 0 && (dir[dlen - 1] == '\\' || dir[dlen - 1] == '/')) {
        snprintf(dest, dest_len, "%s%s", dir, sub);
    } else {
        snprintf(dest, dest_len, "%s\\%s", dir, sub);
    }
}

static void format_entry_time(const FILETIME *ft, bool four_year, char *date_buf, size_t date_len, char *time_buf, size_t time_len) {
    FILETIME lft;
    FileTimeToLocalFileTime(ft, &lft);
    SYSTEMTIME st;
    FileTimeToSystemTime(&lft, &st);

    int year = four_year ? st.wYear : (st.wYear % 100);
    snprintf(date_buf, date_len, "%02u/%02u/%0*u", st.wMonth, st.wDay, four_year ? 4 : 2, year);

    int hour = st.wHour;
    const char *ampm = (hour >= 12) ? "PM" : "AM";
    if (hour == 0) hour = 12;
    else if (hour > 12) hour -= 12;

    snprintf(time_buf, time_len, "%02d:%02u %s", hour, st.wMinute, ampm);
}

static int compare_entry_values(const DirEntry *ea, const DirEntry *eb, char sort_field) {
    if (sort_field == 'g' && ea->is_dir != eb->is_dir) {
        return ea->is_dir ? -1 : 1;
    }
    if (sort_field == 's' && ea->size != eb->size) {
        return (ea->size < eb->size) ? -1 : 1;
    }
    if (sort_field == 'd') {
        int cmp = CompareFileTime(&ea->write_time, &eb->write_time);
        if (cmp != 0) return cmp;
    }
    if (sort_field == 'e') {
        const char *ext_a = strrchr(ea->name, '.');
        const char *ext_b = strrchr(eb->name, '.');
        int ext_cmp = _stricmp(ext_a ? ext_a : "", ext_b ? ext_b : "");
        if (ext_cmp != 0) return ext_cmp;
    }
    return _stricmp(ea->name, eb->name);
}

static int compare_entries(const DirEntry *a, const DirEntry *b, const DirOptions *opt) {
    const DirEntry *ea = (const DirEntry *)a;
    const DirEntry *eb = (const DirEntry *)b;

    /* Always group '.' and '..' first */
    if (strcmp(ea->name, ".") == 0) return -1;
    if (strcmp(eb->name, ".") == 0) return 1;
    if (strcmp(ea->name, "..") == 0) return -1;
    if (strcmp(eb->name, "..") == 0) return 1;

    int cmp = compare_entry_values(ea, eb, opt->sort_field ? opt->sort_field : 'n');
    return opt->sort_reverse ? -cmp : cmp;
}

static void sort_entries(DirEntry *entries, int count, const DirOptions *opt) {
    for (int i = 1; i < count; i++) {
        DirEntry current = entries[i];
        int j = i - 1;
        while (j >= 0 && compare_entries(&current, &entries[j], opt) < 0) {
            entries[j + 1] = entries[j];
            j--;
        }
        entries[j + 1] = current;
    }
}

static void get_entry_owner(const char *path, char *owner, size_t owner_len) {
    PSID owner_sid = NULL;
    PSECURITY_DESCRIPTOR sd = NULL;
    if (GetNamedSecurityInfoA((char *)path, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION,
                              &owner_sid, NULL, NULL, NULL, &sd) != ERROR_SUCCESS ||
        !owner_sid) {
        if (sd) LocalFree(sd);
        strncpy(owner, "?", owner_len - 1);
        owner[owner_len - 1] = '\0';
        return;
    }

    char name[128] = {0};
    char domain[128] = {0};
    DWORD name_len = sizeof(name);
    DWORD domain_len = sizeof(domain);
    SID_NAME_USE sid_use;
    if (LookupAccountSidA(NULL, owner_sid, name, &name_len, domain, &domain_len, &sid_use)) {
        if (domain[0]) snprintf(owner, owner_len, "%s\\%s", domain, name);
        else snprintf(owner, owner_len, "%s", name);
    } else {
        snprintf(owner, owner_len, "SID(%lu)", GetLastError());
    }
    LocalFree(sd);
}

static void print_entry_streams(const char *path) {
    int wide_len = MultiByteToWideChar(CP_ACP, 0, path, -1, NULL, 0);
    if (wide_len <= 0) return;
    wchar_t *wide_path = (wchar_t *)malloc((size_t)wide_len * sizeof(wchar_t));
    if (!wide_path) return;
    MultiByteToWideChar(CP_ACP, 0, path, -1, wide_path, wide_len);

    WIN32_FIND_STREAM_DATA sd;
    HANDLE hStream = FindFirstStreamW(wide_path, FindStreamInfoStandard, &sd, 0);
    if (hStream != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(sd.cStreamName, L"::$DATA") != 0) {
                printf("                         %llu  :%ls\n",
                       (unsigned long long)sd.StreamSize.QuadPart, sd.cStreamName);
            }
        } while (FindNextStreamW(hStream, &sd));
        FindClose(hStream);
    }
    free(wide_path);
}

static void print_single_dir(const char *dir_path, const char *pattern, const DirOptions *opt,
                             unsigned long long *tot_files, unsigned long long *tot_bytes,
                             unsigned long long *tot_dirs, int *screen_lines, int depth) {
    if (depth > 64) return; /* Prevent infinite recursion DoS */

    char search_pattern[MAX_PATH];
    join_path(search_pattern, sizeof(search_pattern), dir_path, pattern ? pattern : "*.*");

    int capacity = 256;
    DirEntry *entries = (DirEntry *)malloc(capacity * sizeof(DirEntry));
    if (!entries) return;
    int count = 0;

    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(search_pattern, &fd);

    unsigned long long dir_files = 0;
    unsigned long long dir_bytes = 0;
    unsigned long long dir_dirs = 0;

    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            bool is_d = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;

            if (opt->attr_filter) {
                if ((fd.dwFileAttributes & opt->attr_include) != opt->attr_include) continue;
                if ((fd.dwFileAttributes & opt->attr_exclude) != 0) continue;
            } else if (!opt->bare) {
                /* By default, cmd.exe dir hides hidden and system files unless /a is given */
                if (fd.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) {
                    continue;
                }
            }

            if (count >= capacity) {
                int new_cap = capacity * 2;
                DirEntry *new_entries = (DirEntry *)realloc(entries, new_cap * sizeof(DirEntry));
                if (!new_entries) {
                    FindClose(hFind);
                    hFind = INVALID_HANDLE_VALUE;
                    break;
                }
                entries = new_entries;
                capacity = new_cap;
            }

            DirEntry *e = &entries[count++];
            strncpy(e->name, fd.cFileName, sizeof(e->name) - 1);
            e->name[sizeof(e->name) - 1] = '\0';
            e->is_dir = is_d;
            e->attributes = fd.dwFileAttributes;
            e->size = ((unsigned long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
            e->write_time = fd.ftLastWriteTime;
            e->create_time = fd.ftCreationTime;
            e->access_time = fd.ftLastAccessTime;
            if (opt->show_owner) {
                char full_path[MAX_PATH];
                join_path(full_path, sizeof(full_path), dir_path, e->name);
                get_entry_owner(full_path, e->owner, sizeof(e->owner));
            } else {
                e->owner[0] = '\0';
            }

            if (is_d) {
                dir_dirs++;
            } else {
                dir_files++;
                dir_bytes += e->size;
            }
        } while (FindNextFileA(hFind, &fd));
        if (hFind != INVALID_HANDLE_VALUE) FindClose(hFind);
    }

    if (!opt->bare) {
        printf("\n Directory of %s\n\n", dir_path);
        *screen_lines += 3;
    }

    /* Sort entries */
    if (count > 1) {
        sort_entries(entries, count, opt);
    }

    if (opt->bare) {
        for (int i = 0; i < count; i++) {
            if (strcmp(entries[i].name, ".") == 0 || strcmp(entries[i].name, "..") == 0) continue;
            if (opt->recursive) {
                char full_bare[MAX_PATH];
                join_path(full_bare, sizeof(full_bare), dir_path, entries[i].name);
                printf("%s\n", full_bare);
            } else {
                char out_name[MAX_PATH];
                strncpy(out_name, entries[i].name, sizeof(out_name) - 1);
                out_name[sizeof(out_name) - 1] = '\0';
                if (opt->lowercase) {
                    for (char *c = out_name; *c; c++) *c = (char)tolower((unsigned char)*c);
                }
                printf("%s\n", out_name);
            }
        }
    } else if (opt->wide || opt->wide_col) {
        int col = 0;
        for (int i = 0; i < count; i++) {
            char item[MAX_PATH];
            if (entries[i].is_dir) {
                snprintf(item, sizeof(item), "[%s]", entries[i].name);
            } else {
                strncpy(item, entries[i].name, sizeof(item) - 1);
                item[sizeof(item) - 1] = '\0';
            }
            if (opt->lowercase) {
                for (char *c = item; *c; c++) *c = (char)tolower((unsigned char)*c);
            }
            printf("%-15s", item);
            col++;
            if (col >= 5) {
                printf("\n");
                col = 0;
                (*screen_lines)++;
            }
        }
        if (col != 0) {
            printf("\n");
            (*screen_lines)++;
        }
    } else {
        /* Standard /n long format */
        for (int i = 0; i < count; i++) {
            const FILETIME *ft = &entries[i].write_time;
            if (opt->time_field == 'c') ft = &entries[i].create_time;
            else if (opt->time_field == 'a') ft = &entries[i].access_time;

            char date_str[32], time_str[32];
            format_entry_time(ft, opt->four_digit_year, date_str, sizeof(date_str), time_str, sizeof(time_str));

            char size_str[32];
            if (entries[i].is_dir) {
                strcpy(size_str, "<DIR>         ");
            } else {
                char comma_sz[32];
                if (opt->thousand_sep) {
                    cmd_format_commas(entries[i].size, comma_sz, sizeof(comma_sz));
                } else {
                    snprintf(comma_sz, sizeof(comma_sz), "%llu", entries[i].size);
                }
                snprintf(size_str, sizeof(size_str), "%14s", comma_sz);
            }

            char display_name[MAX_PATH];
            strncpy(display_name, entries[i].name, sizeof(display_name) - 1);
            display_name[sizeof(display_name) - 1] = '\0';
            if (opt->lowercase) {
                for (char *c = display_name; *c; c++) *c = (char)tolower((unsigned char)*c);
            }

            if (opt->show_owner) {
                printf("%s  %s    %s %-20.20s %s\n",
                       date_str, time_str, size_str, entries[i].owner, display_name);
            } else {
                printf("%s  %s    %s %s\n", date_str, time_str, size_str, display_name);
            }
            (*screen_lines)++;
            if (opt->show_streams && !entries[i].is_dir) {
                char full_path[MAX_PATH];
                join_path(full_path, sizeof(full_path), dir_path, entries[i].name);
                print_entry_streams(full_path);
            }

            if (opt->pause && *screen_lines >= 23) {
                printf("Press any key to continue . . . ");
                fflush(stdout);
                _getch();
                printf("\n");
                *screen_lines = 0;
            }
        }
    }

    if (!opt->bare) {
        char files_sz[32], bytes_sz[32];
        cmd_format_commas(dir_files, files_sz, sizeof(files_sz));
        cmd_format_commas(dir_bytes, bytes_sz, sizeof(bytes_sz));

        printf("%16s File(s)%15s bytes\n", files_sz, bytes_sz);
        *screen_lines += 1;

        if (!opt->recursive) {
            char dirs_sz[32], free_sz[64];
            cmd_format_commas(dir_dirs, dirs_sz, sizeof(dirs_sz));
            ULARGE_INTEGER free_bytes, total_bytes, total_free;
            char root[MAX_PATH] = {0};
            if (!GetVolumePathNameA(dir_path, root, sizeof(root))) {
                if (strlen(dir_path) >= 2 && dir_path[1] == ':') {
                    snprintf(root, sizeof(root), "%c:\\", dir_path[0]);
                }
            }
            if (root[0] && GetDiskFreeSpaceExA(root, &free_bytes, &total_bytes, &total_free)) {
                cmd_format_commas(free_bytes.QuadPart, free_sz, sizeof(free_sz));
                printf("%16s Dir(s)  %s bytes free\n", dirs_sz, free_sz);
            } else {
                printf("%16s Dir(s)\n", dirs_sz);
            }
            *screen_lines += 1;
        }
    }

    *tot_files += dir_files;
    *tot_bytes += dir_bytes;
    *tot_dirs  += dir_dirs;

    free(entries);
    entries = NULL;

    /* Handle recursive /s */
    if (opt->recursive) {
        char sub_search[MAX_PATH];
        join_path(sub_search, sizeof(sub_search), dir_path, "*.*");
        WIN32_FIND_DATAA sfd;
        HANDLE sh = FindFirstFileA(sub_search, &sfd);
        if (sh != INVALID_HANDLE_VALUE) {
            do {
                if ((sfd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
                    !(sfd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
                    strcmp(sfd.cFileName, ".") != 0 && strcmp(sfd.cFileName, "..") != 0) {
                    char next_dir[MAX_PATH];
                    join_path(next_dir, sizeof(next_dir), dir_path, sfd.cFileName);
                    print_single_dir(next_dir, pattern, opt, tot_files, tot_bytes, tot_dirs, screen_lines, depth + 1);
                }
            } while (FindNextFileA(sh, &sfd));
            FindClose(sh);
        }
    }
}

int cmd_dir(Shell *self, int argc, char **argv) {
    (void)self;
    DirOptions opt;
    memset(&opt, 0, sizeof(opt));
    opt.thousand_sep = true;
    opt.four_digit_year = true;
    opt.time_field = 'w';

    const char *target_arg = NULL;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '/') {
            char sw = (char)tolower((unsigned char)arg[1]);
            if (_stricmp(arg, "/-c") == 0) opt.thousand_sep = false;
            else if (sw == 'b') opt.bare = true;
            else if (sw == 'w') opt.wide = true;
            else if (sw == 'd') opt.wide_col = true;
            else if (sw == 'l') opt.lowercase = true;
            else if (sw == 's') opt.recursive = true;
            else if (sw == 'p') opt.pause = true;
            else if (sw == 'q') opt.show_owner = true;
            else if (sw == 'r') opt.show_streams = true;
            else if (sw == '4') opt.four_digit_year = true;
            else if (sw == 'c') opt.thousand_sep = true;
            else if (sw == 'a') {
                opt.attr_filter = true;
                if (arg[2] == ':' || arg[2] != '\0') {
                    const char *p = (arg[2] == ':') ? arg + 3 : arg + 2;
                    bool neg = false;
                    while (*p) {
                        if (*p == '-') { neg = true; p++; continue; }
                        DWORD flag = 0;
                        char ac = (char)tolower((unsigned char)*p);
                        if (ac == 'd') flag = FILE_ATTRIBUTE_DIRECTORY;
                        else if (ac == 'r') flag = FILE_ATTRIBUTE_READONLY;
                        else if (ac == 'h') flag = FILE_ATTRIBUTE_HIDDEN;
                        else if (ac == 's') flag = FILE_ATTRIBUTE_SYSTEM;
                        else if (ac == 'a') flag = FILE_ATTRIBUTE_ARCHIVE;
                        if (neg) opt.attr_exclude |= flag;
                        else opt.attr_include |= flag;
                        neg = false;
                        p++;
                    }
                }
            } else if (sw == 't') {
                const char *p = (arg[2] == ':') ? arg + 3 : arg + 2;
                if (*p) opt.time_field = (char)tolower((unsigned char)*p);
            } else if (sw == 'o') {
                const char *p = (arg[2] == ':') ? arg + 3 : arg + 2;
                opt.sort_reverse = false;
                while (*p) {
                    if (*p == '-') {
                        opt.sort_reverse = true;
                    } else if (strchr("nsedg", tolower((unsigned char)*p))) {
                        opt.sort_field = (char)tolower((unsigned char)*p);
                    }
                    p++;
                }
            }
        } else {
            target_arg = arg;
        }
    }

    char target_path[MAX_PATH];
    char pattern[MAX_PATH] = "*.*";

    if (target_arg) {
        char win32_buf[MAX_PATH] = {0};
        path_to_win32(target_arg, win32_buf, sizeof(win32_buf));
        DWORD attr = GetFileAttributesA(win32_buf);
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
            DWORD fn = GetFullPathNameA(win32_buf, sizeof(target_path), target_path, NULL);
            if (fn == 0 || fn >= sizeof(target_path)) {
                strncpy(target_path, win32_buf, sizeof(target_path) - 1);
                target_path[sizeof(target_path) - 1] = '\0';
            }
        } else {
            /* Check if path has wildcard or is file */
            char full[MAX_PATH] = {0};
            DWORD fn = GetFullPathNameA(win32_buf, sizeof(full), full, NULL);
            char *last_slash = (fn > 0 && fn < sizeof(full)) ? strrchr(full, '\\') : NULL;
            if (last_slash) {
                *last_slash = '\0';
                strncpy(target_path, full, sizeof(target_path) - 1);
                target_path[sizeof(target_path) - 1] = '\0';
                strncpy(pattern, last_slash + 1, sizeof(pattern) - 1);
                pattern[sizeof(pattern) - 1] = '\0';
            } else {
                DWORD cn = GetCurrentDirectoryA(sizeof(target_path), target_path);
                if (cn == 0 || cn >= sizeof(target_path)) strcpy(target_path, ".");
                strncpy(pattern, win32_buf, sizeof(pattern) - 1);
                pattern[sizeof(pattern) - 1] = '\0';
            }
        }
    } else {
        DWORD cn = GetCurrentDirectoryA(sizeof(target_path), target_path);
        if (cn == 0 || cn >= sizeof(target_path)) strcpy(target_path, ".");
    }

    if (!opt.bare) {
        cmd_print_volume_header(target_path);
    }

    unsigned long long tot_files = 0;
    unsigned long long tot_bytes = 0;
    unsigned long long tot_dirs = 0;
    int screen_lines = 0;

    print_single_dir(target_path, pattern, &opt, &tot_files, &tot_bytes, &tot_dirs, &screen_lines, 0);

    if (!opt.bare && opt.recursive) {
        char files_sz[32], bytes_sz[32], dirs_sz[32], free_sz[64];
        cmd_format_commas(tot_files, files_sz, sizeof(files_sz));
        cmd_format_commas(tot_bytes, bytes_sz, sizeof(bytes_sz));
        cmd_format_commas(tot_dirs, dirs_sz, sizeof(dirs_sz));

        printf("\n     Total Files Listed:\n");
        printf("%16s File(s)%15s bytes\n", files_sz, bytes_sz);

        ULARGE_INTEGER free_bytes, total_bytes, total_free;
        char root[MAX_PATH] = {0};
        if (!GetVolumePathNameA(target_path, root, sizeof(root))) {
            if (strlen(target_path) >= 2 && target_path[1] == ':') {
                snprintf(root, sizeof(root), "%c:\\", target_path[0]);
            }
        }
        if (root[0] && GetDiskFreeSpaceExA(root, &free_bytes, &total_bytes, &total_free)) {
            cmd_format_commas(free_bytes.QuadPart, free_sz, sizeof(free_sz));
            printf("%16s Dir(s)  %s bytes free\n", dirs_sz, free_sz);
        } else {
            printf("%16s Dir(s)\n", dirs_sz);
        }
    }

    fflush(stdout);
    return 0;
}
