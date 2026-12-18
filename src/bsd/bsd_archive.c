#define _CRT_SECURE_NO_WARNINGS
#include "bsd_builtins.h"
#include "bsd_compress.h"
#include "core/shell.h"
#include "path/path_utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include <ctype.h>
#include <windows.h>
#include <time.h>
#include <io.h>
#include <fcntl.h>

/* ========================================================================= */
/*                          1. TAR (USTAR FORMAT)                            */
/* ========================================================================= */

#pragma pack(push, 1)
typedef struct TarHeader {
    char name[100];
    char mode[8];
    char uid[8];
    char gid[8];
    char size[12];
    char mtime[12];
    char chksum[8];
    char typeflag;
    char linkname[100];
    char magic[6];
    char version[2];
    char uname[32];
    char gname[32];
    char devmajor[8];
    char devminor[8];
    char prefix[155];
    char pad[12];
} TarHeader;
#pragma pack(pop)

static unsigned int tar_checksum(const TarHeader *h) {
    const unsigned char *bytes = (const unsigned char *)h;
    unsigned int sum = 0;
    for (size_t i = 0; i < sizeof(TarHeader); i++) {
        if (i >= 148 && i < 156) {
            sum += ' '; /* chksum field treated as spaces */
        } else {
            sum += bytes[i];
        }
    }
    return sum;
}

static void create_tar_header(TarHeader *h, const char *rel_name, unsigned long long size, bool is_dir, FILETIME ft) {
    memset(h, 0, sizeof(*h));

    /* Convert backslashes to forward slashes for POSIX tar compatibility */
    char unix_name[MAX_PATH];
    strncpy(unix_name, rel_name, sizeof(unix_name) - 1);
    unix_name[sizeof(unix_name) - 1] = '\0';
    unix_name[sizeof(unix_name) - 1] = '\0';
    for (char *c = unix_name; *c; c++) if (*c == '\\') *c = '/';

    if (is_dir && unix_name[0] != '\0' && unix_name[strlen(unix_name) - 1] != '/') {
        strncat(unix_name, "/", sizeof(unix_name) - strlen(unix_name) - 1);
    }

    if (strlen(unix_name) <= 99) {
        strncpy(h->name, unix_name, 99);
    } else {
        /* Split between prefix (<=154) and name (<=99) at a '/' boundary */
        size_t ulen = strlen(unix_name);
        const char *split = NULL;
        for (const char *p = unix_name; *p; p++) {
            if (*p == '/' && (size_t)(p - unix_name) <= 154 && (ulen - (size_t)(p - unix_name) - 1) <= 99) {
                split = p;
            }
        }
        if (split) {
            size_t pfx_len = (size_t)(split - unix_name);
            memcpy(h->prefix, unix_name, pfx_len);
            h->prefix[pfx_len] = '\0';
            strncpy(h->name, split + 1, 99);
        } else {
            strncpy(h->name, unix_name + (ulen - 99), 99);
        }
    }

    snprintf(h->mode, sizeof(h->mode), "%07o", is_dir ? 0755 : 0644);
    snprintf(h->uid, sizeof(h->uid), "%07o", 1000);
    snprintf(h->gid, sizeof(h->gid), "%07o", 1000);
    unsigned long long tar_sz = is_dir ? 0ULL : size;
    if (tar_sz >= (1ULL << 33)) tar_sz = (1ULL << 33) - 1;
    snprintf(h->size, sizeof(h->size), "%011llo", tar_sz);

    /* Convert FILETIME to unix timestamp */
    ULARGE_INTEGER ull;
    ull.LowPart = ft.dwLowDateTime;
    ull.HighPart = ft.dwHighDateTime;
    time_t ut = (ull.QuadPart >= 116444736000000000ULL)
        ? (time_t)((ull.QuadPart - 116444736000000000ULL) / 10000000ULL)
        : 0;
    snprintf(h->mtime, sizeof(h->mtime), "%011llo", (unsigned long long)ut);

    h->typeflag = is_dir ? '5' : '0';
    memcpy(h->magic, "ustar ", 6);
    memcpy(h->version, " \0", 2);
    strncpy(h->uname, "user", sizeof(h->uname) - 1);
    strncpy(h->gname, "group", sizeof(h->gname) - 1);

    unsigned int cs = tar_checksum(h);
    snprintf(h->chksum, sizeof(h->chksum), "%06o", cs);
    h->chksum[6] = '\0';
    h->chksum[7] = ' ';
}

static bool tar_add_file(FILE *out, const char *full_path, const char *rel_name, bool verbose) {
    HANDLE h = CreateFileA(full_path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;

    LARGE_INTEGER sz;
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0 || (unsigned long long)sz.QuadPart >= (1ULL << 33)) {
        CloseHandle(h);
        return false;
    }
    FILETIME ft = {0, 0};
    GetFileTime(h, NULL, NULL, &ft);
    CloseHandle(h);

    TarHeader hdr;
    create_tar_header(&hdr, rel_name, sz.QuadPart, false, ft);
    if (fwrite(&hdr, 1, sizeof(hdr), out) != sizeof(hdr)) return false;

    if (verbose) printf("a %s\n", rel_name);

    FILE *in = fopen(full_path, "rb");
    if (!in) return false;
    bool ok = true;
    char buf[8192];
    size_t rd = 0;
    unsigned long long remaining = sz.QuadPart;
    while (remaining > 0) {
        size_t wanted = (remaining < sizeof(buf)) ? (size_t)remaining : sizeof(buf);
        rd = fread(buf, 1, wanted, in);
        if (rd != wanted || fwrite(buf, 1, rd, out) != rd) {
            ok = false;
            break;
        }
        remaining -= rd;
    }
    if (fclose(in) != 0) ok = false;

    /* Pad to 512-byte boundary */
    size_t pad = (512 - (sz.QuadPart % 512)) % 512;
    if (pad > 0 && ok) {
        char zeros[512] = {0};
        if (fwrite(zeros, 1, pad, out) != pad) ok = false;
    }
    return ok;
}

static bool tar_add_dir(FILE *out, const char *dir_path, const char *rel_prefix, bool verbose, int depth) {
    if (depth > 64) return false;
    bool ok = true;
    char search[MAX_PATH];
    int sn = snprintf(search, sizeof(search), "%s\\*", dir_path);
    if (sn <= 0 || sn >= (int)sizeof(search)) return false;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(search, &fd);
    if (h == INVALID_HANDLE_VALUE) return false;

    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;

        char sub_full[MAX_PATH], sub_rel[MAX_PATH];
        int fn = snprintf(sub_full, sizeof(sub_full), "%s\\%s", dir_path, fd.cFileName);
        int rn;
        if (rel_prefix && rel_prefix[0]) rn = snprintf(sub_rel, sizeof(sub_rel), "%s/%s", rel_prefix, fd.cFileName);
        else rn = snprintf(sub_rel, sizeof(sub_rel), "%s", fd.cFileName);
        if (fn <= 0 || fn >= (int)sizeof(sub_full) || rn <= 0 || rn >= (int)sizeof(sub_rel)) {
            ok = false;
            continue;
        }

        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
            TarHeader hdr;
            create_tar_header(&hdr, sub_rel, 0, true, fd.ftLastWriteTime);
            if (fwrite(&hdr, 1, sizeof(hdr), out) != sizeof(hdr)) ok = false;
            if (verbose) printf("a %s/\n", sub_rel);
            if (!tar_add_dir(out, sub_full, sub_rel, verbose, depth + 1)) ok = false;
        } else {
            if (!tar_add_file(out, sub_full, sub_rel, verbose)) ok = false;
        }
    } while (FindNextFileA(h, &fd));
    if (GetLastError() != ERROR_NO_MORE_FILES) ok = false;
    FindClose(h);
    return ok;
}

static const char *strip_components(const char *path, int count) {
    const char *p = path;
    int stripped = 0;
    while (*p && stripped < count) {
        if (*p == '/' || *p == '\\') {
            stripped++;
            p++;
        } else {
            p++;
        }
    }
    return p;
}

static bool is_safe_relative_path(const char *path) {
    if (!path || !path[0]) return false;
    if (path[0] == '/' || path[0] == '\\') return false;

    const char *component = path;
    while (component && *component) {
        const char *end = component;
        while (*end && *end != '/' && *end != '\\') end++;
        size_t len = (size_t)(end - component);
        if (len == 0) {
            component = *end ? end + 1 : end;
            continue;
        }
        if (len == 1 && component[0] == '.') {
            component = *end ? end + 1 : end;
            continue;
        }
        if (len == 2 && component[0] == '.' && component[1] == '.') return false;

        char normalized[MAX_PATH];
        if (len >= sizeof(normalized)) return false;
        memcpy(normalized, component, len);
        normalized[len] = '\0';

        /* Colons permit drive syntax and NTFS alternate data streams. */
        if (strchr(normalized, ':') != NULL) return false;
        for (size_t i = 0; i < len; i++) {
            unsigned char ch = (unsigned char)normalized[i];
            if (ch < 0x20) return false;
        }
        while (len > 0 && (normalized[len - 1] == ' ' || normalized[len - 1] == '.')) {
            normalized[--len] = '\0';
        }
        if (len == 0) return false;
        char *dot = strchr(normalized, '.');
        if (dot) *dot = '\0';
        size_t base_len = strlen(normalized);
        while (base_len > 0 &&
               (normalized[base_len - 1] == ' ' || normalized[base_len - 1] == '.')) {
            normalized[--base_len] = '\0';
        }
        if (strcmp(normalized, ".") == 0 || strcmp(normalized, "..") == 0) return false;
        if (_stricmp(normalized, "CON") == 0 || _stricmp(normalized, "PRN") == 0 ||
            _stricmp(normalized, "AUX") == 0 || _stricmp(normalized, "NUL") == 0 ||
            _stricmp(normalized, "CLOCK$") == 0 ||
            _stricmp(normalized, "CONIN$") == 0 || _stricmp(normalized, "CONOUT$") == 0 ||
            ((_strnicmp(normalized, "COM", 3) == 0 || _strnicmp(normalized, "LPT", 3) == 0) &&
             normalized[3] >= '1' && normalized[3] <= '9' && normalized[4] == '\0')) {
            return false;
        }
        component = *end ? end + 1 : end;
    }
    return true;
}

static bool path_has_reparse_component(const char *path) {
    char full[MAX_PATH];
    DWORD flen = GetFullPathNameA(path, sizeof(full), full, NULL);
    if (flen == 0 || flen >= sizeof(full)) return true;
    char *p = full;
    if (isalpha((unsigned char)p[0]) && p[1] == ':') p += 2;
    while (*p == '\\' || *p == '/') p++;
    for (; *p; p++) {
        if (*p != '\\' && *p != '/') continue;
        char saved = *p;
        *p = '\0';
        DWORD attrs = GetFileAttributesA(full);
        *p = saved;
        if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) return true;
    }
    DWORD attrs = GetFileAttributesA(full);
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_REPARSE_POINT);
}

static bool build_extraction_path(const char *base, const char *member,
                                  char *out, size_t out_size) {
    if (!is_safe_relative_path(member)) return false;
    char combined[MAX_PATH];
    if (snprintf(combined, sizeof(combined), "%s\\%s", base ? base : ".", member) >= (int)sizeof(combined))
        return false;
    char full_base[MAX_PATH];
    DWORD blen = GetFullPathNameA(base ? base : ".", sizeof(full_base), full_base, NULL);
    DWORD olen = GetFullPathNameA(combined, (DWORD)out_size, out, NULL);
    if (blen == 0 || blen >= sizeof(full_base) || olen == 0 || olen >= out_size) {
        return false;
    }
    size_t base_len = strlen(full_base);
    bool base_ends_with_separator = base_len > 0 &&
                                    (full_base[base_len - 1] == '\\' ||
                                     full_base[base_len - 1] == '/');
    if (_strnicmp(out, full_base, base_len) != 0 ||
        (!base_ends_with_separator && out[base_len] != '\0' &&
         out[base_len] != '\\' && out[base_len] != '/')) {
        return false;
    }
    return !path_has_reparse_component(out);
}

static bool tar_member_name(const TarHeader *hdr, char *out, size_t out_size) {
    size_t prefix_len = 0;
    size_t name_len = 0;
    while (prefix_len < sizeof(hdr->prefix) && hdr->prefix[prefix_len]) prefix_len++;
    while (name_len < sizeof(hdr->name) && hdr->name[name_len]) name_len++;
    if (name_len == 0 || prefix_len + (prefix_len ? 1 : 0) + name_len >= out_size) return false;
    size_t pos = 0;
    if (prefix_len) {
        memcpy(out, hdr->prefix, prefix_len);
        pos = prefix_len;
        out[pos++] = '/';
    }
    memcpy(out + pos, hdr->name, name_len);
    out[pos + name_len] = '\0';
    return true;
}

static bool create_dir_recursive(const char *path) {
    char dir[MAX_PATH];
    DWORD dlen = GetFullPathNameA(path, sizeof(dir), dir, NULL);
    if (dlen == 0 || dlen >= sizeof(dir)) return false;
    if (path_has_reparse_component(dir)) return false;
    for (char *p = dir; *p; p++) {
        if (*p == '/' || *p == '\\') {
            char c = *p;
            *p = '\0';
            if (strlen(dir) > 0 && !(isalpha((unsigned char)dir[0]) && dir[1] == ':' && strlen(dir) == 2)) {
                if (!CreateDirectoryA(dir, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) return false;
                DWORD attrs = GetFileAttributesA(dir);
                if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
            }
            *p = c;
        }
    }
    if (!CreateDirectoryA(dir, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) return false;
    DWORD attrs = GetFileAttributesA(dir);
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) &&
           !(attrs & FILE_ATTRIBUTE_REPARSE_POINT);
}

static bool ensure_dir_exists_for(const char *filepath) {
    char dir[MAX_PATH];
    DWORD dlen = GetFullPathNameA(filepath, sizeof(dir), dir, NULL);
    if (dlen == 0 || dlen >= sizeof(dir)) return false;
    char *s1 = strrchr(dir, '/');
    char *s2 = strrchr(dir, '\\');
    char *slash = (s1 > s2) ? s1 : s2;
    if (slash) {
        *slash = '\0';
        return create_dir_recursive(dir);
    }
    return true;
}

int cmd_tar(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) {
        fprintf(stderr, "usage: tar [-c|-x|-t] [-v] [-f archive] [-C dir] [-k] [--strip-components=n] [files ...]\n");
        return 1;
    }

    bool create = false;
    bool extract = false;
    bool list = false;
    bool verbose = false;
    bool keep_old = false;
    bool gzip_mode = false;
    int strip_comp = 0;
    const char *archive_file = NULL;
    const char *change_dir = NULL;
    const char *files_to_add[128];
    int add_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '-' && arg[1] != '-') {
            for (int c = 1; arg[c]; c++) {
                if (arg[c] == 'c') create = true;
                else if (arg[c] == 'x') extract = true;
                else if (arg[c] == 't') list = true;
                else if (arg[c] == 'v') verbose = true;
                else if (arg[c] == 'k') keep_old = true;
                else if (arg[c] == 'z') gzip_mode = true;
                else if (arg[c] == 'f') {
                    if (arg[c + 1] != '\0') { archive_file = arg + c + 1; break; }
                    else if (i + 1 < argc) { archive_file = argv[++i]; break; }
                } else if (arg[c] == 'C') {
                    if (arg[c + 1] != '\0') { change_dir = arg + c + 1; break; }
                    else if (i + 1 < argc) { change_dir = argv[++i]; break; }
                }
            }
        } else if (strcmp(arg, "-f") == 0 && i + 1 < argc) {
            archive_file = argv[++i];
        } else if (strcmp(arg, "-z") == 0) {
            gzip_mode = true;
        } else if (strcmp(arg, "-C") == 0 && i + 1 < argc) {
            change_dir = argv[++i];
        } else if (strncmp(arg, "--strip-components=", 19) == 0) {
            strip_comp = atoi(arg + 19);
        } else if (arg[0] != '-') {
            if (add_count < 128) files_to_add[add_count++] = arg;
        }
    }

    if (!create && !extract && !list) {
        fprintf(stderr, "tar: must specify one of -c, -x, or -t\n");
        return 1;
    }
    if (!archive_file) {
        fprintf(stderr, "tar: option -f requires an argument\n");
        return 1;
    }

    char full_archive_path[MAX_PATH] = {0};
    DWORD flen = GetFullPathNameA(archive_file, sizeof(full_archive_path), full_archive_path, NULL);
    if (flen == 0 || flen >= sizeof(full_archive_path)) {
        fprintf(stderr, "tar: invalid or overlong archive path\n");
        return 1;
    }
    archive_file = full_archive_path;

    /* Detect .gz / .tgz extension */
    size_t alen = strlen(archive_file);
    if ((alen > 3 && _stricmp(archive_file + alen - 3, ".gz") == 0) ||
        (alen > 4 && _stricmp(archive_file + alen - 4, ".tgz") == 0)) {
        gzip_mode = true;
    }

    char saved_pwd[MAX_PATH];
    GetCurrentDirectoryA(sizeof(saved_pwd), saved_pwd);
    if (change_dir) {
        if (!SetCurrentDirectoryA(change_dir)) {
            fprintf(stderr, "tar: cannot change directory to %s\n", change_dir);
            return 1;
        }
    }

    bool operation_failed = false;
    if (create) {
        FILE *tf = NULL;
        char temp_tar_path[MAX_PATH] = {0};
        if (gzip_mode) {
            char tmp_dir[MAX_PATH];
            GetTempPathA(sizeof(tmp_dir), tmp_dir);
            GetTempFileNameA(tmp_dir, "ntar", 0, temp_tar_path);
            tf = fopen(temp_tar_path, "wb");
        } else {
            tf = fopen(archive_file, "wb");
        }
        if (!tf) {
            fprintf(stderr, "tar: cannot create %s\n", archive_file);
            if (change_dir) SetCurrentDirectoryA(saved_pwd);
            return 1;
        }

        for (int i = 0; i < add_count; i++) {
            DWORD attr = GetFileAttributesA(files_to_add[i]);
            if (attr == INVALID_FILE_ATTRIBUTES) {
                fprintf(stderr, "tar: %s: Cannot stat: No such file or directory\n", files_to_add[i]);
                operation_failed = true;
                continue;
            }
            if (attr & FILE_ATTRIBUTE_DIRECTORY) {
                TarHeader hdr;
                create_tar_header(&hdr, files_to_add[i], 0, true, (FILETIME){0, 0});
                if (fwrite(&hdr, 1, sizeof(hdr), tf) != sizeof(hdr)) operation_failed = true;
                if (verbose) printf("a %s/\n", files_to_add[i]);
                if (!tar_add_dir(tf, files_to_add[i], files_to_add[i], verbose, 0)) operation_failed = true;
            } else {
                if (!tar_add_file(tf, files_to_add[i], files_to_add[i], verbose)) operation_failed = true;
            }
        }

        /* Two 512-byte zero blocks at end of tar */
        char zeros[1024] = {0};
        if (fwrite(zeros, 1, sizeof(zeros), tf) != sizeof(zeros)) operation_failed = true;
        if (fclose(tf) != 0) operation_failed = true;

        if (gzip_mode) {
            FILE *rt = fopen(temp_tar_path, "rb");
            if (!rt) {
                fprintf(stderr, "tar: cannot open temp tar for gzip compression\n");
                DeleteFileA(temp_tar_path);
                if (change_dir) SetCurrentDirectoryA(saved_pwd);
                return 1;
            }
            if (_fseeki64(rt, 0, SEEK_END) != 0) {
                fclose(rt);
                DeleteFileA(temp_tar_path);
                if (change_dir) SetCurrentDirectoryA(saved_pwd);
                return 1;
            }
            long long raw_sz = _ftelli64(rt);
            if (raw_sz < 0 || (unsigned long long)raw_sz > 512ULL * 1024ULL * 1024ULL || _fseeki64(rt, 0, SEEK_SET) != 0) {
                fprintf(stderr, "tar: cannot determine temp tar size\n");
                fclose(rt);
                DeleteFileA(temp_tar_path);
                if (change_dir) SetCurrentDirectoryA(saved_pwd);
                return 1;
            }

            unsigned char *raw_buf = (unsigned char *)malloc(raw_sz > 0 ? (size_t)raw_sz : 1);
            if (!raw_buf) {
                fprintf(stderr, "tar: out of memory for gzip compression\n");
                fclose(rt);
                DeleteFileA(temp_tar_path);
                if (change_dir) SetCurrentDirectoryA(saved_pwd);
                return 1;
            }
            if (fread(raw_buf, 1, raw_sz, rt) != (size_t)raw_sz) operation_failed = true;
            if (fclose(rt) != 0) operation_failed = true;
            DeleteFileA(temp_tar_path);

            unsigned char *gz_buf = NULL;
            size_t gz_len = 0;
            if (gzip_compress(raw_buf, raw_sz, &gz_buf, &gz_len) != 0 || !gz_buf) {
                fprintf(stderr, "tar: gzip compression failed\n");
                free(raw_buf);
                if (change_dir) SetCurrentDirectoryA(saved_pwd);
                return 1;
            }
            free(raw_buf);

            FILE *gf = fopen(archive_file, "wb");
            if (!gf) {
                fprintf(stderr, "tar: cannot create %s\n", archive_file);
                free(gz_buf);
                if (change_dir) SetCurrentDirectoryA(saved_pwd);
                return 1;
            }
            if (fwrite(gz_buf, 1, gz_len, gf) != gz_len) operation_failed = true;
            if (fclose(gf) != 0) operation_failed = true;
            free(gz_buf);
        }
    } else if (list || extract) {
        FILE *tf = fopen(archive_file, "rb");
        if (!tf) {
            fprintf(stderr, "tar: cannot open %s\n", archive_file);
            if (change_dir) SetCurrentDirectoryA(saved_pwd);
            return 1;
        }

        /* Check for gzip magic header (0x1f 0x8b) */
        unsigned char magic[2] = {0};
        if (fread(magic, 1, 2, tf) == 2 && magic[0] == 0x1f && magic[1] == 0x8b) {
            gzip_mode = true;
        }
        fseek(tf, 0, SEEK_SET);

        char temp_tar_path[MAX_PATH] = {0};
        if (gzip_mode) {
            if (fseek(tf, 0, SEEK_END) != 0) {
                fclose(tf);
                if (change_dir) SetCurrentDirectoryA(saved_pwd);
                return 1;
            }
            long gz_file_sz = ftell(tf);
            if (gz_file_sz <= 0 || fseek(tf, 0, SEEK_SET) != 0) {
                fprintf(stderr, "tar: invalid compressed tar size\n");
                fclose(tf);
                if (change_dir) SetCurrentDirectoryA(saved_pwd);
                return 1;
            }

            unsigned char *gz_in = (unsigned char *)malloc((size_t)gz_file_sz);
            if (!gz_in) {
                fprintf(stderr, "tar: out of memory reading compressed tar\n");
                fclose(tf);
                if (change_dir) SetCurrentDirectoryA(saved_pwd);
                return 1;
            }
            if (fread(gz_in, 1, (size_t)gz_file_sz, tf) != (size_t)gz_file_sz) {
                fprintf(stderr, "tar: short read on compressed tar %s\n", archive_file);
                free(gz_in);
                fclose(tf);
                if (change_dir) SetCurrentDirectoryA(saved_pwd);
                return 1;
            }
            fclose(tf);

            unsigned char *decomp_tar = NULL;
            size_t decomp_len = 0;
            if (gzip_decompress(gz_in, gz_file_sz, &decomp_tar, &decomp_len) != 0 || !decomp_tar) {
                fprintf(stderr, "tar: gzip decompression failed on %s\n", archive_file);
                free(gz_in);
                if (change_dir) SetCurrentDirectoryA(saved_pwd);
                return 1;
            }
            free(gz_in);

            char tmp_dir[MAX_PATH];
            GetTempPathA(sizeof(tmp_dir), tmp_dir);
            GetTempFileNameA(tmp_dir, "ntar", 0, temp_tar_path);
            FILE *wtemp = fopen(temp_tar_path, "wb");
            if (!wtemp) {
                fprintf(stderr, "tar: cannot write decompressed temp tar\n");
                free(decomp_tar);
                if (change_dir) SetCurrentDirectoryA(saved_pwd);
                return 1;
            }
            if (fwrite(decomp_tar, 1, decomp_len, wtemp) != decomp_len) operation_failed = true;
            if (fclose(wtemp) != 0) operation_failed = true;
            free(decomp_tar);

            tf = fopen(temp_tar_path, "rb");
            if (!tf) {
                fprintf(stderr, "tar: cannot re-read temp tar\n");
                DeleteFileA(temp_tar_path);
                if (change_dir) SetCurrentDirectoryA(saved_pwd);
                return 1;
            }
        }

        TarHeader hdr;
        while (fread(&hdr, 1, sizeof(hdr), tf) == sizeof(hdr)) {
            if (hdr.name[0] == '\0') break;

            char full_name[MAX_PATH] = {0};
            char sz_buf[13];
            memcpy(sz_buf, hdr.size, 12);
            sz_buf[12] = '\0';
            unsigned long long member_size = strtoull(sz_buf, NULL, 8);
            unsigned long long member_pad = (512ULL - (member_size % 512ULL)) % 512ULL;
            if (!tar_member_name(&hdr, full_name, sizeof(full_name))) {
                fprintf(stderr, "tar: invalid or overlong member name\n");
                operation_failed = true;
                if (member_size > (unsigned long long)_I64_MAX - member_pad ||
                    _fseeki64(tf, (__int64)(member_size + member_pad), SEEK_CUR) != 0)
                    break;
                continue;
            }

            unsigned long long sz = member_size;
            unsigned long long pad = member_pad;
            unsigned long long blocks_to_skip = (sz <= (unsigned long long)_I64_MAX - pad) ? (sz + pad) : 0;

            const char *dest_name = strip_components(full_name, strip_comp);
            if (!dest_name || !*dest_name) {
                if (sz > (unsigned long long)_I64_MAX - pad || _fseeki64(tf, (__int64)blocks_to_skip, SEEK_CUR) != 0) {
                    operation_failed = true;
                    break;
                }
                continue;
            }

            if (list) {
                if (verbose) printf("%s %8llu %s\n", hdr.mode, sz, full_name);
                else printf("%s\n", full_name);
                if (sz > (unsigned long long)_I64_MAX - pad || _fseeki64(tf, (__int64)blocks_to_skip, SEEK_CUR) != 0) {
                    operation_failed = true;
                    break;
                }
            } else if (extract) {
                char out_path[MAX_PATH];
                if (!build_extraction_path(".", dest_name, out_path, sizeof(out_path))) {
                    fprintf(stderr, "tar: skipping unsafe path traversal '%s'\n", dest_name);
                    operation_failed = true;
                    if (sz > (unsigned long long)_I64_MAX - pad || _fseeki64(tf, (__int64)blocks_to_skip, SEEK_CUR) != 0) break;
                    continue;
                }
                if (verbose) printf("x %s\n", dest_name);

                if (hdr.typeflag == '5' || dest_name[strlen(dest_name) - 1] == '/') {
                    if (!create_dir_recursive(out_path)) {
                        fprintf(stderr, "tar: cannot create directory %s\n", dest_name);
                        operation_failed = true;
                    }
                    if (sz > (unsigned long long)_I64_MAX - pad || _fseeki64(tf, (__int64)blocks_to_skip, SEEK_CUR) != 0) {
                        operation_failed = true;
                        break;
                    }
                } else {
                    if (!ensure_dir_exists_for(out_path) || path_has_reparse_component(out_path)) {
                        fprintf(stderr, "tar: unsafe destination %s\n", dest_name);
                        operation_failed = true;
                        if (sz > (unsigned long long)_I64_MAX - pad || _fseeki64(tf, (__int64)blocks_to_skip, SEEK_CUR) != 0) break;
                        continue;
                    }
                    if (keep_old && GetFileAttributesA(out_path) != INVALID_FILE_ATTRIBUTES) {
                        if (sz > (unsigned long long)_I64_MAX - pad || _fseeki64(tf, (__int64)blocks_to_skip, SEEK_CUR) != 0) {
                            operation_failed = true;
                            break;
                        }
                        continue;
                    }
                    FILE *out = fopen(out_path, "wb");
                    if (out) {
                        char buf[8192];
                        unsigned long long rem = sz;
                        bool file_ok = true;
                        while (rem > 0) {
                            size_t to_rd = (rem < sizeof(buf)) ? (size_t)rem : sizeof(buf);
                            size_t rd = fread(buf, 1, to_rd, tf);
                            if (rd != to_rd) {
                                rem -= rd;
                                file_ok = false;
                                break;
                            }
                            rem -= rd;
                            if (fwrite(buf, 1, rd, out) != rd) {
                                file_ok = false;
                                break;
                            }
                        }
                        if (rem > 0) {
                            operation_failed = true;
                            if (rem > (unsigned long long)_I64_MAX || _fseeki64(tf, (__int64)rem, SEEK_CUR) != 0) file_ok = false;
                        }
                        if (fclose(out) != 0) file_ok = false;
                        if (!file_ok) {
                            fprintf(stderr, "tar: error extracting %s\n", dest_name);
                            operation_failed = true;
                        }
                        if (pad > 0 && _fseeki64(tf, (__int64)pad, SEEK_CUR) != 0) { operation_failed = true; break; }
                    } else {
                        fprintf(stderr, "tar: cannot create %s\n", dest_name);
                        operation_failed = true;
                        if (sz > (unsigned long long)_I64_MAX - pad || _fseeki64(tf, (__int64)blocks_to_skip, SEEK_CUR) != 0) break;
                    }
                }
            }
        }
        if (ferror(tf)) operation_failed = true;
        if (fclose(tf) != 0) operation_failed = true;
        if (temp_tar_path[0]) {
            DeleteFileA(temp_tar_path);
        }
    }

    if (change_dir) SetCurrentDirectoryA(saved_pwd);
    return operation_failed ? 1 : 0;
}

/* ========================================================================= */
/*                          2. ZIP & UNZIP (PKZIP)                           */
/* ========================================================================= */

#pragma pack(push, 1)
typedef struct ZipLocalHeader {
    uint32_t signature;          /* 0x04034b50 */
    uint16_t version_needed;     /* 10 */
    uint16_t flags;              /* 0 */
    uint16_t compression_method; /* 0 = Stored */
    uint16_t last_mod_time;
    uint16_t last_mod_date;
    uint32_t crc32;
    uint32_t compressed_size;
    uint32_t uncompressed_size;
    uint16_t filename_length;
    uint16_t extra_field_length;
} ZipLocalHeader;

typedef struct ZipCentralHeader {
    uint32_t signature;          /* 0x02014b50 */
    uint16_t version_made_by;    /* 20 */
    uint16_t version_needed;     /* 10 */
    uint16_t flags;
    uint16_t compression_method;
    uint16_t last_mod_time;
    uint16_t last_mod_date;
    uint32_t crc32;
    uint32_t compressed_size;
    uint32_t uncompressed_size;
    uint16_t filename_length;
    uint16_t extra_field_length;
    uint16_t file_comment_length;
    uint16_t disk_number_start;
    uint16_t internal_file_attributes;
    uint32_t external_file_attributes;
    uint32_t relative_offset_local_header;
} ZipCentralHeader;

typedef struct ZipEndOfCentralDir {
    uint32_t signature;          /* 0x06054b50 */
    uint16_t disk_number;
    uint16_t cd_start_disk;
    uint16_t total_entries_disk;
    uint16_t total_entries_cd;
    uint32_t cd_size;
    uint32_t cd_offset;
    uint16_t comment_length;
} ZipEndOfCentralDir;
#pragma pack(pop)

/* Standard CRC32 */
static uint32_t crc32_calc(const unsigned char *buf, size_t len, uint32_t crc) {
    crc = ~crc;
    while (len--) {
        crc ^= *buf++;
        for (int k = 0; k < 8; k++) {
            crc = (crc >> 1) ^ (0xEDB88320 & (-(crc & 1)));
        }
    }
    return ~crc;
}

typedef struct ZipEntryRecord {
    char name[MAX_PATH];
    uint32_t crc;
    uint32_t size;
    uint32_t comp_size;
    uint16_t method;
    uint32_t local_header_offset;
    uint16_t dos_date;
    uint16_t dos_time;
    bool is_dir;
} ZipEntryRecord;

static void get_dos_datetime(FILETIME ft, uint16_t *dos_date, uint16_t *dos_time) {
    FILETIME lft;
    FileTimeToLocalFileTime(&ft, &lft);
    WORD fdate, ftime;
    if (FileTimeToDosDateTime(&lft, &fdate, &ftime)) {
        *dos_date = fdate;
        *dos_time = ftime;
    } else {
        *dos_date = 0x5821; /* 2024-01-01 */
        *dos_time = 0x0000;
    }
}

static bool zip_add_file_entry(FILE *zf, const char *full_path, const char *rel_name,
                               ZipEntryRecord **records, int *rec_count, int *rec_cap, bool quiet) {
    HANDLE h = CreateFileA(full_path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;

    LARGE_INTEGER sz;
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0 || (unsigned long long)sz.QuadPart > UINT32_MAX) {
        CloseHandle(h);
        return false;
    }
    FILETIME ft = {0, 0};
    GetFileTime(h, NULL, NULL, &ft);
    CloseHandle(h);

    uint16_t ddate = 0, dtime = 0;
    get_dos_datetime(ft, &ddate, &dtime);

    FILE *fin = fopen(full_path, "rb");
    if (!fin) return false;

    size_t raw_sz = (size_t)sz.QuadPart;
    unsigned char *raw_buf = NULL;
    if (raw_sz > 0) {
        raw_buf = (unsigned char *)malloc(raw_sz);
        if (raw_buf) {
            if (fread(raw_buf, 1, raw_sz, fin) != raw_sz) {
                fclose(fin);
                free(raw_buf);
                return false;
            }
        }
    }
    if (fclose(fin) != 0) {
        free(raw_buf);
        return false;
    }
    if (raw_sz > 0 && !raw_buf) return false;

    /* Compute CRC32 */
    uint32_t crc = 0;
    if (raw_sz > 0 && raw_buf) {
        crc = crc32_calc(raw_buf, raw_sz, 0);
    }

    /* Try Deflate compression (method 8) */
    unsigned char *comp_buf = NULL;
    size_t comp_sz = 0;
    uint16_t method = 0; /* 0 = Stored */

    if (raw_sz > 0 && raw_buf) {
        if (deflate_compress(raw_buf, raw_sz, &comp_buf, &comp_sz) == 0 && comp_buf && comp_sz < raw_sz) {
            method = 8; /* Deflated */
        } else {
            if (comp_buf) { free(comp_buf); comp_buf = NULL; }
            comp_sz = raw_sz;
            method = 0; /* Stored */
        }
    }

    char unix_name[MAX_PATH];
    strncpy(unix_name, rel_name, sizeof(unix_name) - 1);
    unix_name[sizeof(unix_name) - 1] = '\0';
    for (char *c = unix_name; *c; c++) if (*c == '\\') *c = '/';

    long loc_hdr_pos = ftell(zf);

    ZipLocalHeader lhdr;
    memset(&lhdr, 0, sizeof(lhdr));
    lhdr.signature = 0x04034b50;
    lhdr.version_needed = (method == 8) ? 20 : 10;
    lhdr.compression_method = method;
    lhdr.last_mod_time = dtime;
    lhdr.last_mod_date = ddate;
    lhdr.crc32 = crc;
    lhdr.compressed_size = (uint32_t)comp_sz;
    lhdr.uncompressed_size = (uint32_t)raw_sz;
    lhdr.filename_length = (uint16_t)strlen(unix_name);

    bool write_ok = fwrite(&lhdr, 1, sizeof(lhdr), zf) == sizeof(lhdr) &&
                    fwrite(unix_name, 1, lhdr.filename_length, zf) == lhdr.filename_length;

    if (write_ok && method == 8 && comp_buf) {
        write_ok = fwrite(comp_buf, 1, comp_sz, zf) == comp_sz;
    } else if (raw_sz > 0 && raw_buf) {
        if (write_ok) write_ok = fwrite(raw_buf, 1, raw_sz, zf) == raw_sz;
    }

    if (comp_buf) free(comp_buf);
    if (raw_buf) free(raw_buf);

    if (*rec_count >= *rec_cap) {
        int new_cap = *rec_cap * 2;
        ZipEntryRecord *new_records =
            (ZipEntryRecord *)realloc(*records, sizeof(ZipEntryRecord) * new_cap);
        if (!new_records) return false;
        *records = new_records;
        *rec_cap = new_cap;
    }
    ZipEntryRecord *r = &(*records)[(*rec_count)++];
    strncpy(r->name, unix_name, sizeof(r->name) - 1);
    r->name[sizeof(r->name) - 1] = '\0';
    r->crc = crc;
    r->size = (uint32_t)raw_sz;
    r->comp_size = (uint32_t)comp_sz;
    r->method = method;
    r->local_header_offset = (uint32_t)loc_hdr_pos;
    r->dos_date = ddate;
    r->dos_time = dtime;
    r->is_dir = false;

    if (!quiet) {
        if (method == 8 && raw_sz > 0) {
            int pct = (int)(100 - ((comp_sz * 100) / raw_sz));
            printf("  adding: %s (deflated %d%%)\n", unix_name, pct > 0 ? pct : 0);
        } else {
            printf("  adding: %s (stored 0%%)\n", unix_name);
        }
    }
    return write_ok;
}

static bool zip_add_dir_recursive(FILE *zf, const char *dir_path, const char *rel_prefix,
                                 ZipEntryRecord **records, int *rec_count, int *rec_cap, bool quiet, bool junk_paths, int depth) {
    if (depth > 64) return false;
    bool ok = true;
    char search[MAX_PATH];
    int sn = snprintf(search, sizeof(search), "%s\\*", dir_path);
    if (sn <= 0 || sn >= (int)sizeof(search)) return false;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(search, &fd);
    if (h == INVALID_HANDLE_VALUE) return false;

    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
        char sub_full[MAX_PATH], sub_rel[MAX_PATH];
        int fn = snprintf(sub_full, sizeof(sub_full), "%s\\%s", dir_path, fd.cFileName);
        int rn;
        if (junk_paths) rn = snprintf(sub_rel, sizeof(sub_rel), "%s", fd.cFileName);
        else if (rel_prefix && rel_prefix[0]) rn = snprintf(sub_rel, sizeof(sub_rel), "%s/%s", rel_prefix, fd.cFileName);
        else rn = snprintf(sub_rel, sizeof(sub_rel), "%s", fd.cFileName);
        if (fn <= 0 || fn >= (int)sizeof(sub_full) || rn <= 0 || rn >= (int)sizeof(sub_rel)) {
            ok = false;
            continue;
        }

        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
            if (!zip_add_dir_recursive(zf, sub_full, sub_rel, records, rec_count, rec_cap, quiet, junk_paths, depth + 1))
                ok = false;
        } else {
            if (!zip_add_file_entry(zf, sub_full, sub_rel, records, rec_count, rec_cap, quiet))
                ok = false;
        }
    } while (FindNextFileA(h, &fd));
    if (GetLastError() != ERROR_NO_MORE_FILES) ok = false;
    FindClose(h);
    return ok;
}

int cmd_zip(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 3) {
        fprintf(stderr, "usage: zip [-r] [-q] [-j] [-u] zipfile [files ...]\n");
        return 1;
    }

    bool recursive = false;
    bool quiet = false;
    bool junk_paths = false;
    const char *zip_name = NULL;
    const char *files[128];
    int file_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-r") == 0) recursive = true;
        else if (strcmp(arg, "-q") == 0) quiet = true;
        else if (strcmp(arg, "-j") == 0) junk_paths = true;
        else if (arg[0] != '-') {
            if (!zip_name) zip_name = arg;
            else if (file_count < 128) files[file_count++] = arg;
        }
    }

    if (!zip_name) {
        fprintf(stderr, "zip: missing zipfile argument\n");
        return 1;
    }

    char target_zip[MAX_PATH];
    strncpy(target_zip, zip_name, sizeof(target_zip) - 1);
    target_zip[sizeof(target_zip) - 1] = '\0';
    if (!strstr(target_zip, ".zip")) {
        strncat(target_zip, ".zip", sizeof(target_zip) - strlen(target_zip) - 1);
    }

    FILE *zf = fopen(target_zip, "wb");
    if (!zf) {
        fprintf(stderr, "zip: cannot create %s\n", target_zip);
        return 1;
    }

    int rec_cap = 64;
    int rec_count = 0;
    ZipEntryRecord *records = (ZipEntryRecord *)malloc(sizeof(ZipEntryRecord) * rec_cap);
    if (!records) {
        fclose(zf);
        return 1;
    }
    bool operation_failed = false;

    for (int i = 0; i < file_count; i++) {
        DWORD attr = GetFileAttributesA(files[i]);
        if (attr == INVALID_FILE_ATTRIBUTES) {
            fprintf(stderr, "zip warning: name not matched: %s\n", files[i]);
            continue;
        }
        if (attr & FILE_ATTRIBUTE_DIRECTORY) {
            if (recursive) {
                if (!zip_add_dir_recursive(zf, files[i], junk_paths ? "" : files[i],
                                           &records, &rec_count, &rec_cap, quiet, junk_paths, 0))
                    operation_failed = true;
            }
        } else {
            const char *slash = strrchr(files[i], '\\');
            if (!slash) slash = strrchr(files[i], '/');
            const char *rname = junk_paths ? (slash ? slash + 1 : files[i]) : files[i];
            if (!zip_add_file_entry(zf, files[i], rname, &records, &rec_count, &rec_cap, quiet))
                operation_failed = true;
        }
    }

    /* Write Central Directory */
    long cd_start = ftell(zf);
    for (int i = 0; i < rec_count; i++) {
        ZipCentralHeader chdr;
        memset(&chdr, 0, sizeof(chdr));
        chdr.signature = 0x02014b50;
        chdr.version_made_by = 20;
        chdr.version_needed = (records[i].method == 8) ? 20 : 10;
        chdr.compression_method = records[i].method;
        chdr.last_mod_time = records[i].dos_time;
        chdr.last_mod_date = records[i].dos_date;
        chdr.crc32 = records[i].crc;
        chdr.compressed_size = records[i].comp_size;
        chdr.uncompressed_size = records[i].size;
        chdr.filename_length = (uint16_t)strlen(records[i].name);
        chdr.relative_offset_local_header = records[i].local_header_offset;
        chdr.external_file_attributes = 0x20; /* Archive */

        if (fwrite(&chdr, 1, sizeof(chdr), zf) != sizeof(chdr) ||
            fwrite(records[i].name, 1, chdr.filename_length, zf) != chdr.filename_length)
            operation_failed = true;
    }
    long cd_end = ftell(zf);

    /* Write End of Central Directory */
    ZipEndOfCentralDir eocd;
    memset(&eocd, 0, sizeof(eocd));
    eocd.signature = 0x06054b50;
    eocd.total_entries_disk = (uint16_t)rec_count;
    eocd.total_entries_cd = (uint16_t)rec_count;
    eocd.cd_size = (uint32_t)(cd_end - cd_start);
    eocd.cd_offset = (uint32_t)cd_start;

    if (fwrite(&eocd, 1, sizeof(eocd), zf) != sizeof(eocd)) operation_failed = true;
    if (fclose(zf) != 0) operation_failed = true;
    free(records);
    return operation_failed ? 1 : 0;
}

int cmd_unzip(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) {
        fprintf(stderr, "usage: unzip [-l] [-q] [-o] [-n] [-d outdir] [-p] zipfile\n");
        return 1;
    }

    bool list = false;
    bool quiet = false;
    bool overwrite = false;
    bool pipe_out = false;
    const char *out_dir = NULL;
    const char *zip_name = NULL;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-l") == 0) list = true;
        else if (strcmp(arg, "-q") == 0) quiet = true;
        else if (strcmp(arg, "-o") == 0) overwrite = true;
        else if (strcmp(arg, "-n") == 0) overwrite = false;
        else if (strcmp(arg, "-p") == 0) pipe_out = true;
        else if (strcmp(arg, "-d") == 0 && i + 1 < argc) out_dir = argv[++i];
        else if (arg[0] != '-') {
            if (!zip_name) zip_name = arg;
        }
    }

    if (!zip_name) {
        fprintf(stderr, "unzip: missing zipfile argument\n");
        return 1;
    }

    char target_zip[MAX_PATH];
    strncpy(target_zip, zip_name, sizeof(target_zip) - 1);
    target_zip[sizeof(target_zip) - 1] = '\0';
    if (!strstr(target_zip, ".zip") && GetFileAttributesA(target_zip) == INVALID_FILE_ATTRIBUTES) {
        strncat(target_zip, ".zip", sizeof(target_zip) - strlen(target_zip) - 1);
    }

    FILE *zf = fopen(target_zip, "rb");
    if (!zf) {
        fprintf(stderr, "unzip: cannot find or open %s\n", target_zip);
        return 1;
    }

    if (list) {
        printf("Archive:  %s\n", target_zip);
        printf("  Length      Date    Time    Name\n");
        printf("---------  ---------- -----   ----\n");
    }

    unsigned long long total_sz = 0;
    int total_files = 0;
    bool operation_failed = false;

    while (1) {
        ZipLocalHeader lhdr;
        size_t header_read = fread(&lhdr, 1, sizeof(lhdr), zf);
        if (header_read != sizeof(lhdr)) {
            if (header_read != 0 && !feof(zf)) operation_failed = true;
            break;
        }
        if (lhdr.signature != 0x04034b50) break;

        char fn[MAX_PATH] = {0};
        size_t to_rd = (lhdr.filename_length < sizeof(fn) - 1) ? lhdr.filename_length : sizeof(fn) - 1;
        if (fread(fn, 1, to_rd, zf) != to_rd ||
            (lhdr.filename_length > to_rd &&
             _fseeki64(zf, (__int64)(lhdr.filename_length - to_rd), SEEK_CUR) != 0) ||
            (lhdr.extra_field_length > 0 &&
             _fseeki64(zf, (__int64)lhdr.extra_field_length, SEEK_CUR) != 0)) {
            operation_failed = true;
            break;
        }
        if (lhdr.filename_length >= sizeof(fn)) {
            fprintf(stderr, "unzip: invalid or overlong member name\n");
            operation_failed = true;
            if (_fseeki64(zf, (__int64)lhdr.compressed_size, SEEK_CUR) != 0) break;
            continue;
        }

        if (list) {
            int year = ((lhdr.last_mod_date >> 9) & 0x7f) + 1980;
            int mon = (lhdr.last_mod_date >> 5) & 0x0f;
            int day = lhdr.last_mod_date & 0x1f;
            int hour = (lhdr.last_mod_time >> 11) & 0x1f;
            int min = (lhdr.last_mod_time >> 5) & 0x3f;
            printf("%9u  %04d-%02d-%02d %02d:%02d   %s\n", lhdr.uncompressed_size, year, mon, day, hour, min, fn);
            total_sz += lhdr.uncompressed_size;
            total_files++;
            if (_fseeki64(zf, (__int64)lhdr.compressed_size, SEEK_CUR) != 0) {
                operation_failed = true;
                break;
            }
            continue;
        }

        char out_path[MAX_PATH];
        if (!pipe_out && !build_extraction_path(out_dir, fn, out_path, sizeof(out_path))) {
            fprintf(stderr, "unzip: skipping unsafe path traversal '%s'\n", fn);
            operation_failed = true;
            if (_fseeki64(zf, (__int64)lhdr.compressed_size, SEEK_CUR) != 0) break;
            continue;
        }
        if (pipe_out && !is_safe_relative_path(fn)) {
            operation_failed = true;
            if (_fseeki64(zf, (__int64)lhdr.compressed_size, SEEK_CUR) != 0) break;
            continue;
        }

        bool is_dir = (fn[strlen(fn) - 1] == '/');
        if (is_dir) {
            if (pipe_out) {
                if (_fseeki64(zf, (__int64)lhdr.compressed_size, SEEK_CUR) != 0) operation_failed = true;
                continue;
            }
            if (!create_dir_recursive(out_path)) {
                fprintf(stderr, "unzip: cannot create directory %s\n", fn);
                operation_failed = true;
            }
            if (_fseeki64(zf, (__int64)lhdr.compressed_size, SEEK_CUR) != 0) operation_failed = true;
        } else {
            if (!pipe_out &&
                (!ensure_dir_exists_for(out_path) || path_has_reparse_component(out_path))) {
                fprintf(stderr, "unzip: unsafe destination %s\n", fn);
                operation_failed = true;
                if (_fseeki64(zf, (__int64)lhdr.compressed_size, SEEK_CUR) != 0) break;
                continue;
            }
            if (!pipe_out && !overwrite && GetFileAttributesA(out_path) != INVALID_FILE_ATTRIBUTES) {
                /* Skip existing */
                if (_fseeki64(zf, (__int64)lhdr.compressed_size, SEEK_CUR) != 0) operation_failed = true;
                continue;
            }

            if (!quiet && !pipe_out) {
                if (lhdr.compression_method == 8) printf("  inflating: %s\n", fn);
                else printf(" extracting: %s\n", fn);
            }

            if (lhdr.compression_method == 8) {
                /* Deflate decompressed (cap single-entry memory to 512 MiB to prevent zip-bomb OOM) */
                const uint32_t MAX_ZIP_ENTRY = 512u * 1024u * 1024u;
                if (lhdr.compressed_size > MAX_ZIP_ENTRY || lhdr.uncompressed_size > MAX_ZIP_ENTRY) {
                    fprintf(stderr, "unzip: entry %s exceeds size limit\n", fn);
                    operation_failed = true;
                    if (_fseeki64(zf, (__int64)lhdr.compressed_size, SEEK_CUR) != 0) break;
                    continue;
                }
                unsigned char *comp_in = (unsigned char *)malloc(lhdr.compressed_size ? lhdr.compressed_size : 1);
                if (comp_in) {
                    if (fread(comp_in, 1, lhdr.compressed_size, zf) != lhdr.compressed_size) {
                        operation_failed = true;
                        free(comp_in);
                        break;
                    }
                    size_t out_sz = lhdr.uncompressed_size;
                    unsigned char *decomp_out = (unsigned char *)malloc(out_sz ? out_sz : 1);
                    if (decomp_out) {
                        if (deflate_decompress(comp_in, lhdr.compressed_size, decomp_out, &out_sz) == 0 &&
                            ((lhdr.flags & 0x08) != 0 || crc32_calc(decomp_out, out_sz, 0) == lhdr.crc32)) {
                            FILE *out = pipe_out ? stdout : fopen(out_path, "wb");
                            if (out) {
                                int old_mode = -1;
                                if (pipe_out) { fflush(stdout); old_mode = _setmode(_fileno(stdout), _O_BINARY); }
                                bool write_ok = fwrite(decomp_out, 1, out_sz, out) == out_sz;
                                if (!pipe_out && fclose(out) != 0) write_ok = false;
                                if (pipe_out) {
                                    if (fflush(stdout) != 0) write_ok = false;
                                    if (old_mode != -1) _setmode(_fileno(stdout), old_mode);
                                }
                                if (!write_ok) {
                                    fprintf(stderr, "unzip: error writing %s\n", fn);
                                    operation_failed = true;
                                }
                            }
                            else {
                                fprintf(stderr, "unzip: cannot create %s\n", fn);
                                operation_failed = true;
                            }
                        } else {
                            fprintf(stderr, "unzip: error decompressing or CRC mismatch %s (method 8)\n", fn);
                            operation_failed = true;
                        }
                        free(decomp_out);
                    } else {
                        operation_failed = true;
                    }
                    free(comp_in);
                } else {
                    operation_failed = true;
                    if (_fseeki64(zf, (__int64)lhdr.compressed_size, SEEK_CUR) != 0) break;
                }
            } else if (lhdr.compression_method == 0) {
                /* Stored (method 0) */
                FILE *out = pipe_out ? stdout : fopen(out_path, "wb");
                if (out) {
                    int old_mode = -1;
                    if (pipe_out) { fflush(stdout); old_mode = _setmode(_fileno(stdout), _O_BINARY); }
                    unsigned char cbuf[8192];
                    uint32_t rem = lhdr.compressed_size;
                    uint32_t crc = 0;
                    bool file_ok = true;
                    while (rem > 0) {
                        size_t chunk = (rem < sizeof(cbuf)) ? rem : sizeof(cbuf);
                        size_t r = fread(cbuf, 1, chunk, zf);
                        if (r != chunk) {
                            rem -= (uint32_t)r;
                            file_ok = false;
                            break;
                        }
                        crc = crc32_calc(cbuf, r, crc);
                        rem -= (uint32_t)r;
                        if (fwrite(cbuf, 1, r, out) != r) {
                            file_ok = false;
                            break;
                        }
                    }
                    if (file_ok && (lhdr.flags & 0x08) == 0 && crc != lhdr.crc32) {
                        fprintf(stderr, "unzip: CRC mismatch for %s\n", fn);
                        file_ok = false;
                    }
                    if (rem > 0) {
                        if (_fseeki64(zf, (__int64)rem, SEEK_CUR) != 0) file_ok = false;
                    }
                    if (!pipe_out && fclose(out) != 0) file_ok = false;
                    if (pipe_out) {
                        if (fflush(stdout) != 0) file_ok = false;
                        if (old_mode != -1) _setmode(_fileno(stdout), old_mode);
                    }
                    if (!file_ok) {
                        fprintf(stderr, "unzip: error extracting %s\n", fn);
                        operation_failed = true;
                    }
                } else {
                    fprintf(stderr, "unzip: cannot create %s\n", fn);
                    operation_failed = true;
                    if (_fseeki64(zf, (__int64)lhdr.compressed_size, SEEK_CUR) != 0) break;
                }
            } else {
                fprintf(stderr, "unzip: unsupported compression method for %s\n", fn);
                operation_failed = true;
                if (_fseeki64(zf, (__int64)lhdr.compressed_size, SEEK_CUR) != 0) break;
            }
        }
    }

    if (list) {
        printf("---------                     -------\n");
        printf("%9llu                     %d files\n", total_sz, total_files);
    }

    if (ferror(zf)) operation_failed = true;
    if (fclose(zf) != 0) operation_failed = true;
    return operation_failed ? 1 : 0;
}
