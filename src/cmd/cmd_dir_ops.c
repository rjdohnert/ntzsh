/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "cmd_builtins.h"
#include "../core/shell.h"
#include "../path/path_utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

static bool create_dir_recursive(char *path) {
    char *p = path;
    if (isalpha((unsigned char)p[0]) && p[1] == ':') p += 2;
    if (*p == '\\' || *p == '/') p++;

    while (*p) {
        if (*p == '\\' || *p == '/') {
            char sep = *p;
            *p = '\0';
            CreateDirectoryA(path, NULL);
            *p = sep;
        }
        p++;
    }
    return CreateDirectoryA(path, NULL) || (GetLastError() == ERROR_ALREADY_EXISTS);
}

int cmd_md(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) {
        printf("The syntax of the command is incorrect.\n");
        return 1;
    }

    int ret = 0;
    for (int i = 1; i < argc; i++) {
        char win32_path[MAX_PATH];
        path_to_win32(argv[i], win32_path, sizeof(win32_path));

        if (!create_dir_recursive(win32_path)) {
            DWORD err = GetLastError();
            if (err == ERROR_ALREADY_EXISTS) {
                printf("A subdirectory or file %s already exists.\n", argv[i]);
            } else {
                printf("The syntax of the command is incorrect.\n");
            }
            ret = 1;
        }
    }
    return ret;
}

static bool remove_dir_tree(const char *dir_path) {
    DWORD root_attrs = GetFileAttributesA(dir_path);
    if (root_attrs == INVALID_FILE_ATTRIBUTES || !(root_attrs & FILE_ATTRIBUTE_DIRECTORY)) {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return false;
    }
    if (root_attrs & FILE_ATTRIBUTE_REPARSE_POINT) {
        SetLastError(ERROR_ACCESS_DENIED);
        return false;
    }

    char search[MAX_PATH];
    if (snprintf(search, sizeof(search), "%s\\*.*", dir_path) >= (int)sizeof(search)) {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return false;
    }

    bool ok = true;
    DWORD saved_error = ERROR_SUCCESS;
    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(search, &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
            char sub[MAX_PATH];
            if (snprintf(sub, sizeof(sub), "%s\\%s", dir_path, fd.cFileName) >= (int)sizeof(sub)) {
                ok = false;
                saved_error = ERROR_FILENAME_EXCED_RANGE;
                continue;
            }
            bool deleted;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
                deleted = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                    ? RemoveDirectoryA(sub) : DeleteFileA(sub);
            } else if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (!SetFileAttributesA(sub, FILE_ATTRIBUTE_NORMAL)) {
                    DWORD error = GetLastError();
                    ok = false;
                    if (error) saved_error = error;
                }
                deleted = remove_dir_tree(sub);
            } else {
                if (!SetFileAttributesA(sub, FILE_ATTRIBUTE_NORMAL)) {
                    DWORD error = GetLastError();
                    if (error && error != ERROR_SUCCESS) saved_error = error;
                }
                deleted = DeleteFileA(sub);
            }
            if (!deleted) {
                DWORD error = GetLastError();
                ok = false;
                if (error) saved_error = error;
            }
        } while (FindNextFileA(hFind, &fd));

        if (GetLastError() != ERROR_NO_MORE_FILES) {
            ok = false;
            saved_error = GetLastError();
        }
        FindClose(hFind);
    } else {
        DWORD error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) {
            SetLastError(error);
            return false;
        }
    }

    if (!SetFileAttributesA(dir_path, FILE_ATTRIBUTE_NORMAL) && GetLastError() != ERROR_NOT_FOUND) {
        DWORD error = GetLastError();
        if (error) saved_error = error;
        ok = false;
    }
    if (!RemoveDirectoryA(dir_path)) {
        DWORD error = GetLastError();
        ok = false;
        if (error) saved_error = error;
    }
    if (!ok && saved_error != ERROR_SUCCESS) SetLastError(saved_error);
    return ok;
}

int cmd_rd(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) {
        printf("The syntax of the command is incorrect.\n");
        return 1;
    }

    bool recurse = false;
    bool quiet = false;
    int dir_count = 0;
    int overall_rc = 0;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '/') {
            char sw = (char)tolower((unsigned char)argv[i][1]);
            if (sw == 's') recurse = true;
            else if (sw == 'q') quiet = true;
        } else {
            dir_count++;
        }
    }

    if (dir_count == 0) {
        printf("The syntax of the command is incorrect.\n");
        return 1;
    }

    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '/') continue;
        char win32_path[MAX_PATH];
        path_to_win32(argv[i], win32_path, sizeof(win32_path));

        DWORD attr = GetFileAttributesA(win32_path);
        if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
            if (!quiet) printf("The system cannot find the file specified.\n");
            overall_rc = 1;
            continue;
        }
        if (recurse) {
            if (attr & FILE_ATTRIBUTE_REPARSE_POINT) {
                if (!quiet) printf("Access is denied.\n");
                overall_rc = 1;
                continue;
            }
            if (!remove_dir_tree(win32_path)) {
                DWORD err = GetLastError();
                if (!quiet) {
                    if (err == ERROR_DIR_NOT_EMPTY) printf("The directory is not empty.\n");
                    else printf("Access is denied.\n");
                }
                overall_rc = 1;
            }
        } else {
            SetFileAttributesA(win32_path, FILE_ATTRIBUTE_NORMAL);
            if (!RemoveDirectoryA(win32_path)) {
                DWORD err = GetLastError();
                if (!quiet) {
                    if (err == ERROR_DIR_NOT_EMPTY) printf("The directory is not empty.\n");
                    else printf("The system cannot find the file specified.\n");
                }
                overall_rc = 1;
            }
        }
    }
    return overall_rc;
}

bool is_cmd_builtin_name(const char *name) {
    if (!name) return false;
    static const char *cmds[] = {
        "dir", "copy", "del", "erase", "move", "ren", "rename",
        "md", "mkdir", "rd", "rmdir", "type", "ver", "vol",
        "cls", "pause", "choice", "attrib", "tasklist", "taskkill", NULL
    };
    for (int i = 0; cmds[i]; i++) {
        if (_stricmp(name, cmds[i]) == 0) return true;
    }
    return false;
}

int dispatch_cmd_builtin(Shell *self, int argc, char **argv) {
    if (argc <= 0 || !argv || !argv[0]) return 0;
    const char *cmd = argv[0];

    if (_stricmp(cmd, "dir") == 0)             return cmd_dir(self, argc, argv);
    if (_stricmp(cmd, "copy") == 0)            return cmd_copy(self, argc, argv);
    if (_stricmp(cmd, "del") == 0 || _stricmp(cmd, "erase") == 0) return cmd_del(self, argc, argv);
    if (_stricmp(cmd, "move") == 0)            return cmd_move(self, argc, argv);
    if (_stricmp(cmd, "ren") == 0 || _stricmp(cmd, "rename") == 0) return cmd_ren(self, argc, argv);
    if (_stricmp(cmd, "type") == 0)            return cmd_type(self, argc, argv);
    if (_stricmp(cmd, "md") == 0 || _stricmp(cmd, "mkdir") == 0) return cmd_md(self, argc, argv);
    if (_stricmp(cmd, "rd") == 0 || _stricmp(cmd, "rmdir") == 0) return cmd_rd(self, argc, argv);
    if (_stricmp(cmd, "ver") == 0)             return cmd_ver(self, argc, argv);
    if (_stricmp(cmd, "vol") == 0)             return cmd_vol(self, argc, argv);
    if (_stricmp(cmd, "cls") == 0)             return cmd_cls(self, argc, argv);
    if (_stricmp(cmd, "pause") == 0)           return cmd_pause(self, argc, argv);
    if (_stricmp(cmd, "choice") == 0)          return cmd_choice(self, argc, argv);
    if (_stricmp(cmd, "attrib") == 0)          return cmd_attrib(self, argc, argv);
    if (_stricmp(cmd, "tasklist") == 0)        return cmd_tasklist(self, argc, argv);
    if (_stricmp(cmd, "taskkill") == 0)        return cmd_taskkill(self, argc, argv);

    return 127;
}
