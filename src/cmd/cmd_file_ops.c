/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "cmd_builtins.h"
#include "../core/shell.h"
#include "../path/path_utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

int cmd_type(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) {
        printf("The syntax of the command is incorrect.\n");
        return 1;
    }

    int ret = 0;
    for (int i = 1; i < argc; i++) {
        char win32_path[MAX_PATH];
        path_to_win32(argv[i], win32_path, sizeof(win32_path));

        FILE *fp = fopen(win32_path, "rb");
        if (!fp) {
            fprintf(stderr, "The system cannot find the file specified.\n");
            ret = 1;
            continue;
        }

        char buf[8192];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
            fwrite(buf, 1, n, stdout);
        }
        fclose(fp);
    }
    fflush(stdout);
    return ret;
}

int cmd_ren(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 3) {
        printf("The syntax of the command is incorrect.\n");
        return 1;
    }

    /* Second parameter cannot specify a new drive or path */
    if (strchr(argv[2], '\\') != NULL || strchr(argv[2], '/') != NULL || strchr(argv[2], ':') != NULL) {
        printf("The syntax of the command is incorrect.\n");
        return 1;
    }

    char src_win32[MAX_PATH];
    path_to_win32(argv[1], src_win32, sizeof(src_win32));

    char dst_win32[MAX_PATH];
    char *last_slash = strrchr(src_win32, '\\');
    if (last_slash) {
        size_t dirlen = last_slash - src_win32 + 1;
        if (dirlen >= sizeof(dst_win32)) dirlen = sizeof(dst_win32) - 1;
        strncpy(dst_win32, src_win32, dirlen);
        dst_win32[dirlen] = '\0';
        strncat(dst_win32, argv[2], sizeof(dst_win32) - strlen(dst_win32) - 1);
    } else {
        strncpy(dst_win32, argv[2], sizeof(dst_win32) - 1);
        dst_win32[sizeof(dst_win32) - 1] = '\0';
    }

    if (!MoveFileA(src_win32, dst_win32)) {
        DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND) {
            printf("The system cannot find the file specified.\n");
        } else if (err == ERROR_ALREADY_EXISTS) {
            printf("A duplicate file name exists, or the file cannot be found.\n");
        } else {
            printf("The syntax of the command is incorrect.\n");
        }
        return 1;
    }

    return 0;
}

static bool delete_matching_files(const char *dir, const char *pattern,
                                  bool recurse, bool force, bool quiet,
                                  bool *matched) {
    DWORD dir_attrs = GetFileAttributesA(dir);
    if (dir_attrs == INVALID_FILE_ATTRIBUTES || !(dir_attrs & FILE_ATTRIBUTE_DIRECTORY)) {
        return GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND;
    }
    if (dir_attrs & FILE_ATTRIBUTE_REPARSE_POINT) {
        if (!quiet) printf("Access is denied %s\n", dir);
        return false;
    }

    bool ok = true;
    WIN32_FIND_DATAA fd;
    char search[MAX_PATH];
    if (snprintf(search, sizeof(search), "%s\\%s", dir, pattern) >= (int)sizeof(search)) {
        if (!quiet) printf("Access is denied %s\n", dir);
        return false;
    }

    HANDLE hFind = FindFirstFileA(search, &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            char full[MAX_PATH];
            if (snprintf(full, sizeof(full), "%s\\%s", dir, fd.cFileName) >= (int)sizeof(full)) {
                ok = false;
                continue;
            }
            *matched = true;
            if (force) {
                DWORD attrs = fd.dwFileAttributes & ~FILE_ATTRIBUTE_READONLY;
                if (!SetFileAttributesA(full, attrs == 0 ? FILE_ATTRIBUTE_NORMAL : attrs)) {
                    if (!quiet) printf("Access is denied %s\n", full);
                    ok = false;
                    continue;
                }
            }
            if (!DeleteFileA(full)) {
                if (!quiet) printf("Could Not Delete %s\n", full);
                ok = false;
            }
        } while (FindNextFileA(hFind, &fd));
        if (GetLastError() != ERROR_NO_MORE_FILES) ok = false;
        FindClose(hFind);
    } else {
        DWORD error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) ok = false;
    }

    if (!recurse) return ok;
    snprintf(search, sizeof(search), "%s\\*.*", dir);
    hFind = FindFirstFileA(search, &fd);
    if (hFind == INVALID_HANDLE_VALUE) {
        DWORD error = GetLastError();
        return ok && (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND);
    }
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
            strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) {
            continue;
        }
        char child[MAX_PATH];
        if (snprintf(child, sizeof(child), "%s\\%s", dir, fd.cFileName) >= (int)sizeof(child) ||
            !delete_matching_files(child, pattern, true, force, quiet, matched)) {
            ok = false;
        }
    } while (FindNextFileA(hFind, &fd));
    if (GetLastError() != ERROR_NO_MORE_FILES) ok = false;
    FindClose(hFind);
    return ok;
}

int cmd_del(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) {
        printf("The syntax of the command is incorrect.\n");
        return 1;
    }

    bool force = false;
    bool quiet = false;
    bool recurse = false;
    bool failed = false;
    int targets = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '/') {
            for (const char *swp = arg + 1; *swp; swp++) {
                char sw = (char)tolower((unsigned char)*swp);
                if (sw == 'f') force = true;
                else if (sw == 'q') quiet = true;
                else if (sw == 's') recurse = true;
            }
        } else {
            targets++;
        }
    }
    if (!targets) return 1;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '/') continue;

        char win32_path[MAX_PATH];
        path_to_win32(arg, win32_path, sizeof(win32_path));

        char pattern_path[MAX_PATH];
        snprintf(pattern_path, sizeof(pattern_path), "%s", win32_path);
        DWORD root_attr = GetFileAttributesA(pattern_path);
        if (root_attr != INVALID_FILE_ATTRIBUTES && (root_attr & FILE_ATTRIBUTE_DIRECTORY)) {
            if (root_attr & FILE_ATTRIBUTE_REPARSE_POINT) {
                if (!quiet) printf("Access is denied %s\n", win32_path);
                failed = true;
                continue;
            }
            char all_files[MAX_PATH];
            if (snprintf(all_files, sizeof(all_files), "%s\\*.*", pattern_path) >= (int)sizeof(all_files)) {
                failed = true;
                continue;
            }
            snprintf(win32_path, sizeof(win32_path), "%s", all_files);
        }

        char root_dir[MAX_PATH] = ".";
        const char *pattern = win32_path;
        char *slash = strrchr(win32_path, '\\');
        if (slash) {
            *slash = '\0';
            snprintf(root_dir, sizeof(root_dir), "%s", win32_path);
            pattern = slash + 1;
            *slash = '\\';
        }

        bool matched = false;
        if (!delete_matching_files(root_dir, pattern, recurse, force, quiet, &matched))
            failed = true;

        if (!matched) {
            if (!quiet) printf("Could Not Find %s\n", win32_path);
            failed = true;
        }
    }

    return failed ? 1 : 0;
}

int cmd_copy(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 3) {
        printf("The syntax of the command is incorrect.\n");
        return 1;
    }

    const char *src_arg = NULL;
    const char *dst_arg = NULL;

    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '/') continue; /* Skip switches */
        if (!src_arg) src_arg = argv[i];
        else if (!dst_arg) dst_arg = argv[i];
    }

    if (!src_arg || !dst_arg) {
        printf("The syntax of the command is incorrect.\n");
        return 1;
    }

    char src_win32[MAX_PATH];
    path_to_win32(src_arg, src_win32, sizeof(src_win32));

    char dst_win32[MAX_PATH];
    path_to_win32(dst_arg, dst_win32, sizeof(dst_win32));

    DWORD dst_attr = GetFileAttributesA(dst_win32);
    bool dst_is_dir = (dst_attr != INVALID_FILE_ATTRIBUTES && (dst_attr & FILE_ATTRIBUTE_DIRECTORY));

    int copied = 0;
    int copy_failed = 0;

    /* Wildcard copy */
    if (strchr(src_win32, '*') != NULL || strchr(src_win32, '?') != NULL) {
        char dir_part[MAX_PATH] = ".";
        char *last_slash = strrchr(src_win32, '\\');
        if (last_slash) {
            *last_slash = '\0';
            strncpy(dir_part, src_win32, sizeof(dir_part) - 1);
            dir_part[sizeof(dir_part) - 1] = '\0';
            *last_slash = '\\';
        }

        WIN32_FIND_DATAA fd;
        int matches = 0;
        HANDLE hFind = FindFirstFileA(src_win32, &fd);
        if (hFind != INVALID_HANDLE_VALUE) {
            do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) matches++;
            } while (FindNextFileA(hFind, &fd));
            FindClose(hFind);
        }

        if (matches == 0) {
            printf("The system cannot find the file specified.\n");
            return 1;
        }
        if (!dst_is_dir && matches > 1) {
            printf("Cannot combine multiple files into one file.\n");
            return 1;
        }

        hFind = FindFirstFileA(src_win32, &fd);
        if (hFind != INVALID_HANDLE_VALUE) {
            do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                    char full_src[MAX_PATH];
                    snprintf(full_src, sizeof(full_src), "%s\\%s", dir_part, fd.cFileName);
                    char full_dst[MAX_PATH];
                    if (dst_is_dir) {
                        snprintf(full_dst, sizeof(full_dst), "%s\\%s", dst_win32, fd.cFileName);
                    } else {
                        strncpy(full_dst, dst_win32, sizeof(full_dst) - 1);
                        full_dst[sizeof(full_dst) - 1] = '\0';
                    }
                    if (CopyFileA(full_src, full_dst, FALSE)) {
                        copied++;
                    } else {
                        copy_failed = 1;
                        printf("The system cannot copy %s.\n", full_src);
                    }
                }
            } while (FindNextFileA(hFind, &fd));
            FindClose(hFind);
        }
    } else {
        char final_dst[MAX_PATH];
        if (dst_is_dir) {
            const char *src_fname = strrchr(src_win32, '\\');
            src_fname = src_fname ? src_fname + 1 : src_win32;
            snprintf(final_dst, sizeof(final_dst), "%s\\%s", dst_win32, src_fname);
        } else {
            strncpy(final_dst, dst_win32, sizeof(final_dst) - 1);
            final_dst[sizeof(final_dst) - 1] = '\0';
        }

        if (CopyFileA(src_win32, final_dst, FALSE)) {
            copied++;
        } else {
            printf("The system cannot find the file specified.\n");
            return 1;
        }
    }

    printf("        %d file(s) copied.\n", copied);
    fflush(stdout);
    return copy_failed ? 1 : 0;
}

int cmd_move(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 3) {
        printf("The syntax of the command is incorrect.\n");
        return 1;
    }

    const char *src_arg = NULL;
    const char *dst_arg = NULL;

    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '/') continue;
        if (!src_arg) src_arg = argv[i];
        else if (!dst_arg) dst_arg = argv[i];
    }

    if (!src_arg || !dst_arg) {
        printf("The syntax of the command is incorrect.\n");
        return 1;
    }

    char src_win32[MAX_PATH];
    path_to_win32(src_arg, src_win32, sizeof(src_win32));

    char dst_win32[MAX_PATH];
    path_to_win32(dst_arg, dst_win32, sizeof(dst_win32));

    DWORD dst_attr = GetFileAttributesA(dst_win32);
    bool dst_is_dir = (dst_attr != INVALID_FILE_ATTRIBUTES && (dst_attr & FILE_ATTRIBUTE_DIRECTORY));

    char final_dst[MAX_PATH];
    if (dst_is_dir) {
        const char *src_fname = strrchr(src_win32, '\\');
        src_fname = src_fname ? src_fname + 1 : src_win32;
        snprintf(final_dst, sizeof(final_dst), "%s\\%s", dst_win32, src_fname);
    } else {
        strncpy(final_dst, dst_win32, sizeof(final_dst) - 1);
        final_dst[sizeof(final_dst) - 1] = '\0';
    }

    if (MoveFileExA(src_win32, final_dst, MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) {
        printf("        1 file(s) moved.\n");
        fflush(stdout);
        return 0;
    }

    printf("The system cannot find the file specified.\n");
    return 1;
}
