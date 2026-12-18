/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "cmd_builtins.h"
#include "../core/shell.h"
#include "../path/path_utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <conio.h>

typedef LONG (NTAPI *fnRtlGetVersion)(PRTL_OSVERSIONINFOW lpVersionInformation);

void cmd_format_commas(unsigned long long val, char *out, size_t max_len) {
    char raw[64];
    snprintf(raw, sizeof(raw), "%llu", val);
    int len = (int)strlen(raw);
    int commas = (len - 1) / 3;
    int new_len = len + commas;
    if ((size_t)new_len >= max_len) {
        snprintf(out, max_len, "%llu", val);
        return;
    }

    out[new_len] = '\0';
    int r = len - 1;
    int w = new_len - 1;
    int c = 0;
    while (r >= 0) {
        out[w--] = raw[r--];
        c++;
        if (c == 3 && r >= 0) {
            out[w--] = ',';
            c = 0;
        }
    }
}

void cmd_print_volume_header(const char *root_path) {
    char volume_name[MAX_PATH] = {0};
    DWORD serial_num = 0;
    DWORD max_comp_len = 0;
    DWORD flags = 0;
    char fs_name[MAX_PATH] = {0};

    char drive_root[MAX_PATH];
    if (root_path && strlen(root_path) >= 2 && root_path[1] == ':') {
        snprintf(drive_root, sizeof(drive_root), "%c:\\", root_path[0]);
    } else {
        char cur[MAX_PATH] = {0};
        if (GetCurrentDirectoryA(sizeof(cur), cur) > 0 && cur[0]) {
            snprintf(drive_root, sizeof(drive_root), "%c:\\", cur[0]);
        } else {
            snprintf(drive_root, sizeof(drive_root), "C:\\");
        }
    }

    char drive_letter = drive_root[0];

    if (GetVolumeInformationA(drive_root, volume_name, sizeof(volume_name),
                             &serial_num, &max_comp_len, &flags,
                             fs_name, sizeof(fs_name))) {
        if (volume_name[0] != '\0') {
            printf(" Volume in drive %c is %s\n", drive_letter, volume_name);
        } else {
            printf(" Volume in drive %c has no label.\n", drive_letter);
        }
        printf(" Volume Serial Number is %04X-%04X\n", (unsigned int)(serial_num >> 16), (unsigned int)(serial_num & 0xFFFF));
    }
}

int cmd_ver(Shell *self, int argc, char **argv) {
    (void)self;
    (void)argc;
    (void)argv;

    HMODULE hNt = GetModuleHandleA("ntdll.dll");
    if (hNt) {
        fnRtlGetVersion pRtlGetVersion = (fnRtlGetVersion)GetProcAddress(hNt, "RtlGetVersion");
        if (pRtlGetVersion) {
            RTL_OSVERSIONINFOW rovi;
            ZeroMemory(&rovi, sizeof(rovi));
            rovi.dwOSVersionInfoSize = sizeof(rovi);
            if (pRtlGetVersion(&rovi) == 0) {
                printf("\nMicrosoft Windows [Version %lu.%lu.%lu]\n\n",
                       rovi.dwMajorVersion, rovi.dwMinorVersion, rovi.dwBuildNumber);
                fflush(stdout);
                return 0;
            }
        }
    }
    printf("\nMicrosoft Windows [Version 10.0.26300.10075]\n\n");
    fflush(stdout);
    return 0;
}

int cmd_vol(Shell *self, int argc, char **argv) {
    (void)self;
    char target_root[MAX_PATH] = {0};
    if (argc > 1) {
        char win32_path[MAX_PATH];
        path_to_win32(argv[1], win32_path, sizeof(win32_path));
        if (isalpha((unsigned char)win32_path[0])) {
            snprintf(target_root, sizeof(target_root), "%c:\\", win32_path[0]);
        }
    } else {
        char cur[MAX_PATH] = {0};
        if (GetCurrentDirectoryA(sizeof(cur), cur) > 0 && cur[0]) {
            snprintf(target_root, sizeof(target_root), "%c:\\", cur[0]);
        } else {
            snprintf(target_root, sizeof(target_root), "C:\\");
        }
    }

    cmd_print_volume_header(target_root);
    fflush(stdout);
    return 0;
}

int cmd_cls(Shell *self, int argc, char **argv) {
    (void)self;
    (void)argc;
    (void)argv;

    HANDLE hConsole = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hConsole == INVALID_HANDLE_VALUE) {
        printf("\x1b[2J\x1b[H");
        fflush(stdout);
        return 0;
    }

    CONSOLE_SCREEN_BUFFER_INFO csbi;
    if (!GetConsoleScreenBufferInfo(hConsole, &csbi)) {
        printf("\x1b[2J\x1b[H");
        fflush(stdout);
        return 0;
    }

    DWORD cell_count = (DWORD)(csbi.dwSize.X * csbi.dwSize.Y);
    DWORD count = 0;
    COORD home_coord = { 0, 0 };

    FillConsoleOutputCharacterA(hConsole, ' ', cell_count, home_coord, &count);
    FillConsoleOutputAttribute(hConsole, csbi.wAttributes, cell_count, home_coord, &count);
    SetConsoleCursorPosition(hConsole, home_coord);
    fflush(stdout);
    return 0;
}

int cmd_pause(Shell *self, int argc, char **argv) {
    (void)self;
    (void)argc;
    (void)argv;

    printf("Press any key to continue . . . ");
    fflush(stdout);
    _getch();
    printf("\n");
    fflush(stdout);
    return 0;
}

int cmd_attrib(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc == 1) {
        /* Print attributes of all files in current dir */
        WIN32_FIND_DATAA fd;
        HANDLE hFind = FindFirstFileA("*.*", &fd);
        if (hFind != INVALID_HANDLE_VALUE) {
            do {
                if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
                char a_str[10] = "         ";
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_ARCHIVE)   a_str[0] = 'A';
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN)    a_str[2] = 'H';
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_SYSTEM)    a_str[4] = 'S';
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_READONLY)  a_str[6] = 'R';
                char full_path[MAX_PATH] = {0};
                DWORD fn = GetFullPathNameA(fd.cFileName, sizeof(full_path), full_path, NULL);
                printf("%s %s\n", a_str, (fn > 0 && fn < sizeof(full_path)) ? full_path : fd.cFileName);
            } while (FindNextFileA(hFind, &fd));
            FindClose(hFind);
        }
        fflush(stdout);
        return 0;
    }

    /* Process attribute flags e.g. +r -r +h -h +s -s +a -a and target file */
    DWORD add_attr = 0;
    DWORD rem_attr = 0;
    const char *target = NULL;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '+') {
            for (const char *c = arg + 1; *c; c++) {
                if (tolower((unsigned char)*c) == 'r') add_attr |= FILE_ATTRIBUTE_READONLY;
                else if (tolower((unsigned char)*c) == 'h') add_attr |= FILE_ATTRIBUTE_HIDDEN;
                else if (tolower((unsigned char)*c) == 's') add_attr |= FILE_ATTRIBUTE_SYSTEM;
                else if (tolower((unsigned char)*c) == 'a') add_attr |= FILE_ATTRIBUTE_ARCHIVE;
            }
        } else if (arg[0] == '-') {
            for (const char *c = arg + 1; *c; c++) {
                if (tolower((unsigned char)*c) == 'r') rem_attr |= FILE_ATTRIBUTE_READONLY;
                else if (tolower((unsigned char)*c) == 'h') rem_attr |= FILE_ATTRIBUTE_HIDDEN;
                else if (tolower((unsigned char)*c) == 's') rem_attr |= FILE_ATTRIBUTE_SYSTEM;
                else if (tolower((unsigned char)*c) == 'a') rem_attr |= FILE_ATTRIBUTE_ARCHIVE;
            }
        } else {
            target = arg;
        }
    }

    if (target) {
        char win32_path[MAX_PATH];
        path_to_win32(target, win32_path, sizeof(win32_path));

        if (strchr(win32_path, '*') != NULL || strchr(win32_path, '?') != NULL) {
            char dir_part[MAX_PATH] = ".";
            char *last_slash = strrchr(win32_path, '\\');
            if (last_slash) {
                *last_slash = '\0';
                strncpy(dir_part, win32_path, sizeof(dir_part) - 1);
                dir_part[sizeof(dir_part) - 1] = '\0';
                *last_slash = '\\';
            }
            WIN32_FIND_DATAA fd;
            HANDLE hFind = FindFirstFileA(win32_path, &fd);
            if (hFind != INVALID_HANDLE_VALUE) {
                bool had_error = false;
                do {
                    if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
                    char full_target[MAX_PATH];
                    snprintf(full_target, sizeof(full_target), "%s\\%s", dir_part, fd.cFileName);
                    DWORD cur = fd.dwFileAttributes;
                    cur |= add_attr;
                    cur &= ~rem_attr;
                    if (!SetFileAttributesA(full_target, cur)) {
                        fprintf(stderr, "attrib: cannot update %s (Win32 error %lu)\n",
                                full_target, GetLastError());
                        had_error = true;
                    }
                } while (FindNextFileA(hFind, &fd));
                FindClose(hFind);
                if (had_error) return 1;
            } else {
                fprintf(stderr, "File not found - %s\n", target);
                return 1;
            }
        } else {
            DWORD cur = GetFileAttributesA(win32_path);
            if (cur != INVALID_FILE_ATTRIBUTES) {
                cur |= add_attr;
                cur &= ~rem_attr;
                if (!SetFileAttributesA(win32_path, cur)) {
                    fprintf(stderr, "attrib: cannot update %s (Win32 error %lu)\n",
                            win32_path, GetLastError());
                    return 1;
                }
            } else {
                fprintf(stderr, "File not found - %s\n", target);
                return 1;
            }
        }
    }

    fflush(stdout);
    return 0;
}

int cmd_choice(Shell *self, int argc, char **argv) {
    (void)self;
    char choices[128] = "YN";
    bool hide_choices = false;
    bool case_sensitive = false;
    int timeout_sec = -1;
    char default_choice = '\0';
    char prompt_msg[NTZSH_MAX_INPUT] = {0};

    for (int i = 1; i < argc; i++) {
        char *arg = argv[i];
        if (_strnicmp(arg, "/C:", 3) == 0) {
            strncpy(choices, arg + 3, sizeof(choices) - 1);
        } else if (_stricmp(arg, "/C") == 0 && i + 1 < argc) {
            strncpy(choices, argv[++i], sizeof(choices) - 1);
        } else if (_stricmp(arg, "/N") == 0) {
            hide_choices = true;
        } else if (_stricmp(arg, "/CS") == 0) {
            case_sensitive = true;
        } else if (_strnicmp(arg, "/T:", 3) == 0) {
            timeout_sec = atoi(arg + 3);
        } else if (_stricmp(arg, "/T") == 0 && i + 1 < argc) {
            timeout_sec = atoi(argv[++i]);
        } else if (_strnicmp(arg, "/D:", 3) == 0) {
            default_choice = arg[3];
        } else if (_stricmp(arg, "/D") == 0 && i + 1 < argc) {
            default_choice = argv[++i][0];
        } else if (_strnicmp(arg, "/M:", 3) == 0) {
            strncpy(prompt_msg, arg + 3, sizeof(prompt_msg) - 1);
        } else if (_stricmp(arg, "/M") == 0 && i + 1 < argc) {
            strncpy(prompt_msg, argv[++i], sizeof(prompt_msg) - 1);
        } else if (arg[0] == '/') {
            /* Skip unknown switch */
        } else {
            if (prompt_msg[0] == '\0') {
                strncpy(prompt_msg, arg, sizeof(prompt_msg) - 1);
            }
        }
    }
    choices[sizeof(choices) - 1] = '\0';
    prompt_msg[sizeof(prompt_msg) - 1] = '\0';

    if (prompt_msg[0] != '\0') {
        printf("%s", prompt_msg);
    }
    if (!hide_choices) {
        if (prompt_msg[0] != '\0') printf(" ");
        printf("[");
        size_t clen = strlen(choices);
        for (size_t c = 0; c < clen; c++) {
            printf("%c%s", choices[c], (c < clen - 1) ? "," : "");
        }
        printf("]? ");
    }
    fflush(stdout);

    long long elapsed_ms = 0;
    long long limit_ms = (timeout_sec > 0) ? ((long long)timeout_sec * 1000LL) : -1LL;

    while (1) {
        if (limit_ms > 0 && elapsed_ms >= limit_ms) {
            if (default_choice != '\0') {
                printf("%c\n", default_choice);
                fflush(stdout);
                for (size_t k = 0; k < strlen(choices); k++) {
                    if (case_sensitive ? (choices[k] == default_choice) :
                                         (tolower((unsigned char)choices[k]) == tolower((unsigned char)default_choice))) {
                        int code = (int)(k + 1);
                        if (self) self->last_exit_code = code;
                        return code;
                    }
                }
            }
            break;
        }

        if (_kbhit()) {
            int ch = _getch();
            if (ch == 3) {
                printf("^C\n");
                if (self) self->last_exit_code = 0;
                return 0;
            }
            if (ch == 0 || ch == 0xE0) {
                _getch();
                continue;
            }
            size_t clen = strlen(choices);
            for (size_t k = 0; k < clen; k++) {
                bool match = case_sensitive ? (choices[k] == (char)ch) :
                                              (tolower((unsigned char)choices[k]) == tolower((unsigned char)ch));
                if (match) {
                    printf("%c\n", (char)ch);
                    fflush(stdout);
                    int code = (int)(k + 1);
                    if (self) self->last_exit_code = code;
                    return code;
                }
            }
            printf("\a");
            fflush(stdout);
        } else {
            Sleep(50);
            if (limit_ms > 0) elapsed_ms += 50;
        }
    }

    if (self) self->last_exit_code = 1;
    return 1;
}
