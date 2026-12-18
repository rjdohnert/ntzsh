/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "path_utils.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <fcntl.h>
#include <io.h>
#include <stdint.h>

static bool materialize_virtual_posix_file(const char *in_path, char *out_path, size_t max_len) {
    if (!in_path || in_path[0] != '/') return false;
    if (strcmp(in_path, "/proc/self/exe") == 0) {
        DWORD n = GetModuleFileNameA(NULL, out_path, (DWORD)max_len);
        return (n > 0 && n < max_len);
    }

    const char *tag = NULL;
    char body[4096];
    body[0] = '\0';

    if (strcmp(in_path, "/proc/cpuinfo") == 0) {
        tag = "cpuinfo";
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        DWORD ncpu = si.dwNumberOfProcessors ? si.dwNumberOfProcessors : 1;
        if (ncpu > 32) ncpu = 32;
        for (DWORD i = 0; i < ncpu; i++) {
            char block[256];
            snprintf(block, sizeof(block),
                     "processor\t: %lu\n"
                     "vendor_id\t: GenuineWin32\n"
                     "model name\t: Windows x86_64 Processor\n"
                     "cpu cores\t: %lu\n\n",
                     (unsigned long)i, (unsigned long)si.dwNumberOfProcessors);
            strncat(body, block, sizeof(body) - strlen(body) - 1);
        }
    } else if (strcmp(in_path, "/proc/meminfo") == 0) {
        tag = "meminfo";
        MEMORYSTATUSEX ms;
        ms.dwLength = sizeof(ms);
        if (GlobalMemoryStatusEx(&ms)) {
            unsigned long long tot_kb = ms.ullTotalPhys / 1024ULL;
            unsigned long long free_kb = ms.ullAvailPhys / 1024ULL;
            unsigned long long swap_tot = (ms.ullTotalPageFile > ms.ullTotalPhys) ? (ms.ullTotalPageFile - ms.ullTotalPhys) / 1024ULL : 0ULL;
            unsigned long long swap_free = (ms.ullAvailPageFile > ms.ullAvailPhys) ? (ms.ullAvailPageFile - ms.ullAvailPhys) / 1024ULL : 0ULL;
            snprintf(body, sizeof(body),
                     "MemTotal:       %llu kB\n"
                     "MemFree:        %llu kB\n"
                     "MemAvailable:   %llu kB\n"
                     "SwapTotal:      %llu kB\n"
                     "SwapFree:       %llu kB\n",
                     tot_kb, free_kb, free_kb, swap_tot, swap_free);
        }
    } else if (strcmp(in_path, "/proc/uptime") == 0) {
        tag = "uptime";
        double secs = (double)GetTickCount64() / 1000.0;
        snprintf(body, sizeof(body), "%.2f %.2f\n", secs, secs);
    } else if (strcmp(in_path, "/proc/loadavg") == 0) {
        tag = "loadavg";
        snprintf(body, sizeof(body), "0.00 0.00 0.00 1/1 1\n");
    } else if (strcmp(in_path, "/proc/version") == 0) {
        tag = "version";
        snprintf(body, sizeof(body), "Windows NT version 10.0 (ntzsh x86_64)\n");
    } else if (strcmp(in_path, "/etc/os-release") == 0) {
        tag = "osrelease";
        snprintf(body, sizeof(body),
                 "NAME=\"Windows\"\n"
                 "ID=windows\n"
                 "PRETTY_NAME=\"Microsoft Windows (ntzsh)\"\n"
                 "VERSION_ID=\"10\"\n");
    } else {
        return false;
    }

    char tdir[MAX_PATH];
    DWORD tlen = GetTempPathA(sizeof(tdir), tdir);
    if (tlen == 0 || tlen >= sizeof(tdir)) return false;
    char target_hint[MAX_PATH];
    int hn = snprintf(target_hint, sizeof(target_hint), "%s\\ntzsh_v_%s.txt", tdir, tag);
    if (hn < 0 || hn >= (int)sizeof(target_hint)) return false;
    char vpath[MAX_PATH] = {0};
    FILE *vf = path_create_temp_file(target_hint, vpath, sizeof(vpath), "wb");
    if (!vf) return false;
    size_t blen = strlen(body);
    size_t written = fwrite(body, 1, blen, vf);
    if (fclose(vf) != 0 || written != blen) {
        DeleteFileA(vpath);
        return false;
    }
    strncpy(out_path, vpath, max_len - 1);
    out_path[max_len - 1] = '\0';
    return true;
}

void path_to_win32(const char *in_path, char *out_path, size_t max_len) {
    if (!in_path || !out_path || max_len == 0) return;

    if (materialize_virtual_posix_file(in_path, out_path, max_len)) {
        return;
    }

    size_t temp_cap = (max_len > MAX_PATH * 2) ? max_len : (MAX_PATH * 2);
    char stack_temp[MAX_PATH * 2];
    char *heap_temp = (temp_cap > sizeof(stack_temp)) ? (char *)malloc(temp_cap) : NULL;
    char *temp = heap_temp ? heap_temp : stack_temp;
    if (!heap_temp && temp_cap > sizeof(stack_temp)) temp_cap = sizeof(stack_temp);
    const char *src = in_path;
    char *dst = temp;
    char *end = temp + temp_cap - 1;

    /* Handle home directory expansion */
    if (src[0] == '~' && (src[1] == '/' || src[1] == '\\' || src[1] == '\0')) {
        char home[MAX_PATH] = {0};
        DWORD hret = GetEnvironmentVariableA("USERPROFILE", home, sizeof(home));
        if (hret == 0 || hret >= sizeof(home)) {
            hret = GetEnvironmentVariableA("HOME", home, sizeof(home));
        }
        if (hret == 0 || hret >= sizeof(home)) {
            strcpy(home, ".");
        }
        size_t hlen = strlen(home);
        if (hlen > (size_t)(end - dst)) hlen = end - dst;
        memcpy(dst, home, hlen);
        dst += hlen;
        src++;
    }
    /* Handle slash-delimited UNC paths before collapsing ordinary slashes. */
    else if (src[0] == '/' && src[1] == '/') {
        *dst++ = '\\';
        *dst++ = '\\';
        while (*src == '/') src++;
    }
    /* Handle UNIX root-style drive paths: /c/ or /c or /C/ */
    else if (src[0] == '/' && isalpha((unsigned char)src[1]) && (src[2] == '/' || src[2] == '\\' || src[2] == '\0')) {
        *dst++ = (char)toupper((unsigned char)src[1]);
        *dst++ = ':';
        *dst++ = '\\';
        src += (src[2] == '\0') ? 2 : 3;
    }
    /* Handle Windows-style forward slash drives: c:/ or C:/ */
    else if (isalpha((unsigned char)src[0]) && src[1] == ':' && (src[2] == '/' || src[2] == '\\')) {
        *dst++ = (char)toupper((unsigned char)src[0]);
        *dst++ = ':';
        *dst++ = '\\';
        src += 3;
    }

    /* Copy remaining path, converting '/' to '\\' */
    while (*src && dst < end) {
        if (*src == '/') {
            /* Avoid duplicate consecutive slashes unless leading \\ */
            if (dst == temp || *(dst - 1) != '\\') {
                *dst++ = '\\';
            }
            src++;
        } else {
            *dst++ = *src++;
        }
    }
    *dst = '\0';

    strncpy(out_path, temp, max_len - 1);
    out_path[max_len - 1] = '\0';
    free(heap_temp);
}

void path_to_unix(const char *in_path, char *out_path, size_t max_len) {
    if (!in_path || !out_path || max_len == 0) return;

    size_t temp_cap = (max_len > MAX_PATH * 2) ? max_len : (MAX_PATH * 2);
    char stack_temp[MAX_PATH * 2];
    char *heap_temp = (temp_cap > sizeof(stack_temp)) ? (char *)malloc(temp_cap) : NULL;
    char *temp = heap_temp ? heap_temp : stack_temp;
    if (!heap_temp && temp_cap > sizeof(stack_temp)) temp_cap = sizeof(stack_temp);
    const char *src = in_path;
    char *dst = temp;
    char *end = temp + temp_cap - 1;

    /* If drive letter: C:\ -> /c/ */
    if (isalpha((unsigned char)src[0]) && src[1] == ':') {
        *dst++ = '/';
        *dst++ = (char)tolower((unsigned char)src[0]);
        if (src[2] == '\\' || src[2] == '/') {
            *dst++ = '/';
            src += 3;
        } else {
            src += 2;
        }
    }

    while (*src && dst < end) {
        if (*src == '\\') {
            *dst++ = '/';
            src++;
        } else {
            *dst++ = *src++;
        }
    }
    *dst = '\0';

    strncpy(out_path, temp, max_len - 1);
    out_path[max_len - 1] = '\0';
    free(heap_temp);
}

void path_normalize(const char *in_path, char *out_path, size_t max_len) {
    if (!in_path || !out_path || max_len == 0) return;
    char win32_path[MAX_PATH];
    path_to_win32(in_path, win32_path, sizeof(win32_path));

    char resolved[MAX_PATH];
    if (GetFullPathNameA(win32_path, sizeof(resolved), resolved, NULL) > 0) {
        strncpy(out_path, resolved, max_len - 1);
        out_path[max_len - 1] = '\0';
    } else {
        strncpy(out_path, win32_path, max_len - 1);
        out_path[max_len - 1] = '\0';
    }
}

bool path_has_unix_slash(const char *path) {
    return path && (strchr(path, '/') != NULL);
}

void path_get_config(const char *filename, char *out_path, size_t max_len) {
    char userprofile[MAX_PATH] = {0};
    DWORD n = GetEnvironmentVariableA("USERPROFILE", userprofile, sizeof(userprofile));
    if (n == 0 || n >= sizeof(userprofile)) {
        n = GetEnvironmentVariableA("HOME", userprofile, sizeof(userprofile));
    }
    if (n > 0 && n < sizeof(userprofile)) {
        snprintf(out_path, max_len, "%s\\%s", userprofile, filename);
        return;
    }
    snprintf(out_path, max_len, ".\\%s", filename);
}

FILE *path_create_temp_file(const char *target_path, char *temp_path,
                            size_t temp_size, const char *mode) {
    if (!target_path || !target_path[0] || !temp_path || temp_size == 0 || !mode) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    char dir[MAX_PATH];
    const char *slash = strrchr(target_path, '\\');
    const char *alt_slash = strrchr(target_path, '/');
    if (!slash || (alt_slash && alt_slash > slash)) slash = alt_slash;
    if (slash) {
        size_t dir_len = (size_t)(slash - target_path);
        if (dir_len == 0) dir_len = 1;
        if (dir_len >= sizeof(dir)) {
            SetLastError(ERROR_FILENAME_EXCED_RANGE);
            return NULL;
        }
        memcpy(dir, target_path, dir_len);
        dir[dir_len] = '\0';
    } else {
        strcpy(dir, ".");
    }

    HCRYPTPROV crypt = 0;
    if (!CryptAcquireContextA(&crypt, NULL, NULL, PROV_RSA_FULL,
                              CRYPT_VERIFYCONTEXT | CRYPT_SILENT)) {
        return NULL;
    }

    FILE *result = NULL;
    for (int attempt = 0; attempt < 32; attempt++) {
        unsigned char random[16];
        if (!CryptGenRandom(crypt, sizeof(random), random)) break;

        int written = snprintf(temp_path, temp_size,
                               "%s\\.ntzsh-%02X%02X%02X%02X%02X%02X%02X%02X"
                               "%02X%02X%02X%02X%02X%02X%02X%02X.tmp",
                               dir,
                               random[0], random[1], random[2], random[3],
                               random[4], random[5], random[6], random[7],
                               random[8], random[9], random[10], random[11],
                               random[12], random[13], random[14], random[15]);
        if (written < 0 || (size_t)written >= temp_size) {
            SetLastError(ERROR_FILENAME_EXCED_RANGE);
            break;
        }

        wchar_t temp_w[MAX_PATH];
        HANDLE h = path_utf8_to_wide(temp_path, temp_w, MAX_PATH)
            ? CreateFileW(temp_w, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                          CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL)
            : INVALID_HANDLE_VALUE;
        if (h == INVALID_HANDLE_VALUE) {
            if (GetLastError() == ERROR_FILE_EXISTS) continue;
            break;
        }

        bool binary = strstr(mode, "b") != NULL;
        int fd = _open_osfhandle((intptr_t)h, _O_WRONLY | (binary ? _O_BINARY : _O_TEXT));
        if (fd == -1) {
            CloseHandle(h);
            DeleteFileW(temp_w);
            break;
        }
        result = _fdopen(fd, mode);
        if (!result) {
            _close(fd);
            DeleteFileW(temp_w);
        }
        break;
    }

    CryptReleaseContext(crypt, 0);
    return result;
}

int path_utf8_to_wide(const char *utf8, wchar_t *wide_out, size_t wide_cap) {
    if (!utf8 || !wide_out || wide_cap == 0) return 0;
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wide_out, (int)wide_cap);
    if (n <= 0) {
        n = MultiByteToWideChar(CP_ACP, 0, utf8, -1, wide_out, (int)wide_cap);
    }
    if (n <= 0) wide_out[0] = L'\0';
    return n;
}

int path_wide_to_utf8(const wchar_t *wide, char *utf8_out, size_t utf8_cap) {
    if (!wide || !utf8_out || utf8_cap == 0) return 0;
    int n = WideCharToMultiByte(CP_UTF8, 0, wide, -1, utf8_out, (int)utf8_cap, NULL, NULL);
    if (n <= 0) utf8_out[0] = '\0';
    return n;
}

bool path_to_win32_w(const char *in_path, wchar_t *wide_out, size_t wide_cap) {
    if (!in_path || !wide_out || wide_cap == 0) return false;
    char win32_utf8[MAX_PATH];
    path_to_win32(in_path, win32_utf8, sizeof(win32_utf8));
    return path_utf8_to_wide(win32_utf8, wide_out, wide_cap) > 0;
}

bool path_to_win32_long_w(const char *in_path, wchar_t *wide_out, size_t wide_cap) {
    if (!in_path || !wide_out || wide_cap == 0) return false;
    char *win32_utf8 = (char *)malloc(4096);
    wchar_t *tmp_w = (wchar_t *)malloc(4096 * sizeof(wchar_t));
    if (!win32_utf8 || !tmp_w) {
        free(win32_utf8);
        free(tmp_w);
        return false;
    }
    path_to_win32(in_path, win32_utf8, 4096);
    bool ok = path_utf8_to_wide(win32_utf8, tmp_w, 4096) > 0;
    if (ok) {
        size_t wlen = wcslen(tmp_w);
        if (wlen >= MAX_PATH && wcsncmp(tmp_w, L"\\\\?\\", 4) != 0) {
            if (tmp_w[0] == L'\\' && tmp_w[1] == L'\\') {
                int n = _snwprintf(wide_out, wide_cap, L"\\\\?\\UNC\\%ls", tmp_w + 2);
                ok = (n > 0 && (size_t)n < wide_cap);
            } else if (iswalpha(tmp_w[0]) && tmp_w[1] == L':') {
                int n = _snwprintf(wide_out, wide_cap, L"\\\\?\\%ls", tmp_w);
                ok = (n > 0 && (size_t)n < wide_cap);
            } else {
                if (wlen < wide_cap) wcscpy(wide_out, tmp_w);
                else ok = false;
            }
        } else if (wlen < wide_cap) {
            wcscpy(wide_out, tmp_w);
        } else {
            ok = false;
        }
    }
    free(win32_utf8);
    free(tmp_w);
    return ok;
}
