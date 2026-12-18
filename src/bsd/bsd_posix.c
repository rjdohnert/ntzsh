/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "bsd_builtins.h"
#include "bsd_regex.h"
#include "../core/shell.h"
#include "../path/path_utils.h"

#include <windows.h>
#include <ctype.h>
#include <io.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ========================================================================= */
/*                          1. CP / MV / RM                                  */
/* ========================================================================= */

static bool posix_confirm(const char *prompt) {
    fprintf(stderr, "%s", prompt);
    fflush(stderr);
    char buf[32] = {0};
    if (!fgets(buf, sizeof(buf), stdin)) return false;
    return (buf[0] == 'y' || buf[0] == 'Y');
}

static bool cp_copy_file(const char *src_w32, const char *dst_w32, bool force, bool preserve, bool interactive) {
    DWORD dst_attr = GetFileAttributesA(dst_w32);
    if (dst_attr != INVALID_FILE_ATTRIBUTES) {
        if (interactive) {
            char msg[MAX_PATH + 64];
            snprintf(msg, sizeof(msg), "cp: overwrite '%s'? ", dst_w32);
            if (!posix_confirm(msg)) return true;
        }
        if (force && (dst_attr & FILE_ATTRIBUTE_READONLY)) {
            SetFileAttributesA(dst_w32, dst_attr & ~FILE_ATTRIBUTE_READONLY);
        }
    }
    if (!CopyFileA(src_w32, dst_w32, FALSE)) {
        fprintf(stderr, "cp: cannot copy '%s' to '%s' (error %lu)\n", src_w32, dst_w32, (unsigned long)GetLastError());
        return false;
    }
    if (preserve) {
        HANDLE hs = CreateFileA(src_w32, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hs != INVALID_HANDLE_VALUE) {
            FILETIME c, a, w;
            if (GetFileTime(hs, &c, &a, &w)) {
                HANDLE hd = CreateFileA(dst_w32, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
                if (hd != INVALID_HANDLE_VALUE) {
                    SetFileTime(hd, &c, &a, &w);
                    CloseHandle(hd);
                }
            }
            CloseHandle(hs);
        }
    }
    return true;
}

static bool cp_copy_recursive(const char *src_w32, const char *dst_w32, bool force, bool preserve, bool interactive) {
    DWORD sattr = GetFileAttributesA(src_w32);
    if (sattr == INVALID_FILE_ATTRIBUTES) {
        fprintf(stderr, "cp: cannot stat '%s': No such file or directory\n", src_w32);
        return false;
    }
    if (!(sattr & FILE_ATTRIBUTE_DIRECTORY)) {
        return cp_copy_file(src_w32, dst_w32, force, preserve, interactive);
    }
    CreateDirectoryA(dst_w32, NULL);
    char pattern[MAX_PATH];
    snprintf(pattern, sizeof(pattern), "%s\\*", src_w32);
    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(pattern, &fd);
    if (hFind == INVALID_HANDLE_VALUE) return true;
    bool ok = true;
    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
        char cs[MAX_PATH], cd[MAX_PATH];
        snprintf(cs, sizeof(cs), "%s\\%s", src_w32, fd.cFileName);
        snprintf(cd, sizeof(cd), "%s\\%s", dst_w32, fd.cFileName);
        if (!cp_copy_recursive(cs, cd, force, preserve, interactive)) ok = false;
    } while (FindNextFileA(hFind, &fd));
    FindClose(hFind);
    return ok;
}

int cmd_cp(Shell *self, int argc, char **argv) {
    (void)self;
    bool recursive = false, force = false, preserve = false, interactive = false;
    int idx = 1;
    while (idx < argc && argv[idx][0] == '-' && argv[idx][1] != '\0') {
        if (strcmp(argv[idx], "--") == 0) { idx++; break; }
        for (const char *p = argv[idx] + 1; *p; p++) {
            if (*p == 'r' || *p == 'R') recursive = true;
            else if (*p == 'f') force = true;
            else if (*p == 'p') preserve = true;
            else if (*p == 'i') interactive = true;
            else if (*p == 'a') { recursive = true; preserve = true; }
            else { fprintf(stderr, "cp: invalid option -- '%c'\n", *p); return 1; }
        }
        idx++;
    }
    if (argc - idx < 2) {
        fprintf(stderr, "usage: cp [-fipRr] source ... target\n");
        return 1;
    }
    char dst_w32[MAX_PATH];
    path_to_win32(argv[argc - 1], dst_w32, sizeof(dst_w32));
    DWORD dattr = GetFileAttributesA(dst_w32);
    bool dst_is_dir = (dattr != INVALID_FILE_ATTRIBUTES && (dattr & FILE_ATTRIBUTE_DIRECTORY));
    if (argc - idx > 2 && !dst_is_dir) {
        fprintf(stderr, "cp: target '%s' is not a directory\n", argv[argc - 1]);
        return 1;
    }
    int ret = 0;
    for (int i = idx; i < argc - 1; i++) {
        char src_w32[MAX_PATH], final_dst[MAX_PATH];
        path_to_win32(argv[i], src_w32, sizeof(src_w32));
        DWORD sattr = GetFileAttributesA(src_w32);
        if (sattr == INVALID_FILE_ATTRIBUTES) {
            fprintf(stderr, "cp: cannot stat '%s': No such file or directory\n", argv[i]);
            ret = 1;
            continue;
        }
        if ((sattr & FILE_ATTRIBUTE_DIRECTORY) && !recursive) {
            fprintf(stderr, "cp: -r not specified; omitting directory '%s'\n", argv[i]);
            ret = 1;
            continue;
        }
        if (dst_is_dir) {
            const char *base = strrchr(src_w32, '\\');
            base = base ? base + 1 : src_w32;
            snprintf(final_dst, sizeof(final_dst), "%s\\%s", dst_w32, base);
        } else {
            strncpy(final_dst, dst_w32, sizeof(final_dst) - 1);
            final_dst[sizeof(final_dst) - 1] = '\0';
        }
        if (!(sattr & FILE_ATTRIBUTE_DIRECTORY)) {
            if (!cp_copy_file(src_w32, final_dst, force, preserve, interactive)) ret = 1;
        } else {
            if (!cp_copy_recursive(src_w32, final_dst, force, preserve, interactive)) ret = 1;
        }
    }
    return ret;
}

int cmd_mv(Shell *self, int argc, char **argv) {
    (void)self;
    bool force = false, interactive = false;
    int idx = 1;
    while (idx < argc && argv[idx][0] == '-' && argv[idx][1] != '\0') {
        if (strcmp(argv[idx], "--") == 0) { idx++; break; }
        for (const char *p = argv[idx] + 1; *p; p++) {
            if (*p == 'f') { force = true; interactive = false; }
            else if (*p == 'i') { interactive = true; force = false; }
            else { fprintf(stderr, "mv: invalid option -- '%c'\n", *p); return 1; }
        }
        idx++;
    }
    if (argc - idx < 2) {
        fprintf(stderr, "usage: mv [-fi] source ... target\n");
        return 1;
    }
    char dst_w32[MAX_PATH];
    path_to_win32(argv[argc - 1], dst_w32, sizeof(dst_w32));
    DWORD dattr = GetFileAttributesA(dst_w32);
    bool dst_is_dir = (dattr != INVALID_FILE_ATTRIBUTES && (dattr & FILE_ATTRIBUTE_DIRECTORY));
    if (argc - idx > 2 && !dst_is_dir) {
        fprintf(stderr, "mv: target '%s' is not a directory\n", argv[argc - 1]);
        return 1;
    }
    int ret = 0;
    for (int i = idx; i < argc - 1; i++) {
        char src_w32[MAX_PATH], final_dst[MAX_PATH];
        path_to_win32(argv[i], src_w32, sizeof(src_w32));
        if (dst_is_dir) {
            const char *base = strrchr(src_w32, '\\');
            base = base ? base + 1 : src_w32;
            snprintf(final_dst, sizeof(final_dst), "%s\\%s", dst_w32, base);
        } else {
            strncpy(final_dst, dst_w32, sizeof(final_dst) - 1);
            final_dst[sizeof(final_dst) - 1] = '\0';
        }
        DWORD fattr = GetFileAttributesA(final_dst);
        if (fattr != INVALID_FILE_ATTRIBUTES && interactive) {
            char msg[MAX_PATH + 64];
            snprintf(msg, sizeof(msg), "mv: overwrite '%s'? ", final_dst);
            if (!posix_confirm(msg)) continue;
        }
        (void)force;
        if (!MoveFileExA(src_w32, final_dst, MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) {
            fprintf(stderr, "mv: cannot move '%s' to '%s' (error %lu)\n", argv[i], argv[argc - 1], (unsigned long)GetLastError());
            ret = 1;
        }
    }
    return ret;
}

static bool rm_recursive(const char *path_w32, bool force, bool recursive, bool interactive) {
    DWORD attr = GetFileAttributesA(path_w32);
    if (attr == INVALID_FILE_ATTRIBUTES) {
        if (!force) fprintf(stderr, "rm: cannot remove '%s': No such file or directory\n", path_w32);
        return force;
    }
    if (attr & FILE_ATTRIBUTE_DIRECTORY) {
        if (!recursive) {
            fprintf(stderr, "rm: cannot remove '%s': Is a directory\n", path_w32);
            return false;
        }
        char pattern[MAX_PATH];
        snprintf(pattern, sizeof(pattern), "%s\\*", path_w32);
        WIN32_FIND_DATAA fd;
        HANDLE hFind = FindFirstFileA(pattern, &fd);
        bool ok = true;
        if (hFind != INVALID_HANDLE_VALUE) {
            do {
                if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
                char child[MAX_PATH];
                snprintf(child, sizeof(child), "%s\\%s", path_w32, fd.cFileName);
                if (!rm_recursive(child, force, true, interactive)) ok = false;
            } while (FindNextFileA(hFind, &fd));
            FindClose(hFind);
        }
        if (attr & FILE_ATTRIBUTE_READONLY) SetFileAttributesA(path_w32, attr & ~FILE_ATTRIBUTE_READONLY);
        if (!RemoveDirectoryA(path_w32)) {
            if (!force) fprintf(stderr, "rm: cannot remove directory '%s'\n", path_w32);
            ok = false;
        }
        return ok;
    }
    if (interactive) {
        char msg[MAX_PATH + 64];
        snprintf(msg, sizeof(msg), "rm: remove '%s'? ", path_w32);
        if (!posix_confirm(msg)) return true;
    }
    if (attr & FILE_ATTRIBUTE_READONLY) SetFileAttributesA(path_w32, attr & ~FILE_ATTRIBUTE_READONLY);
    if (!DeleteFileA(path_w32)) {
        if (!force) fprintf(stderr, "rm: cannot remove '%s' (error %lu)\n", path_w32, (unsigned long)GetLastError());
        return false;
    }
    return true;
}

int cmd_rm(Shell *self, int argc, char **argv) {
    (void)self;
    bool force = false, recursive = false, interactive = false;
    int idx = 1;
    while (idx < argc && argv[idx][0] == '-' && argv[idx][1] != '\0') {
        if (strcmp(argv[idx], "--") == 0) { idx++; break; }
        for (const char *p = argv[idx] + 1; *p; p++) {
            if (*p == 'f') { force = true; interactive = false; }
            else if (*p == 'r' || *p == 'R') recursive = true;
            else if (*p == 'i') { interactive = true; force = false; }
            else { fprintf(stderr, "rm: invalid option -- '%c'\n", *p); return 1; }
        }
        idx++;
    }
    if (idx >= argc) {
        if (force) return 0;
        fprintf(stderr, "usage: rm [-fRr] file ...\n");
        return 1;
    }
    int ret = 0;
    for (int i = idx; i < argc; i++) {
        char w32[MAX_PATH];
        path_to_win32(argv[i], w32, sizeof(w32));
        if (!rm_recursive(w32, force, recursive, interactive)) ret = 1;
    }
    return ret;
}

/* ========================================================================= */
/*                          2. DATE / TTY / LOGNAME                          */
/* ========================================================================= */

int cmd_date(Shell *self, int argc, char **argv) {
    (void)self;
    bool utc = false;
    const char *fmt = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-u") == 0) utc = true;
        else if (argv[i][0] == '+') fmt = argv[i] + 1;
        else if (strcmp(argv[i], "--") == 0) {
            if (i + 1 < argc && argv[i + 1][0] == '+') fmt = argv[i + 1] + 1;
            break;
        }
    }
    time_t now = time(NULL);
    struct tm tmbuf;
    struct tm *tm_p = utc ? gmtime(&now) : localtime(&now);
    if (!tm_p) return 1;
    tmbuf = *tm_p;
    if (fmt && strcmp(fmt, "%s") == 0) {
        printf("%lld\n", (long long)now);
        return 0;
    }
    char out[512];
    const char *use_fmt = fmt ? fmt : "%a %b %e %H:%M:%S %Z %Y";
    if (strftime(out, sizeof(out), use_fmt, &tmbuf) == 0 && fmt && *fmt) {
        out[0] = '\0';
    }
    printf("%s\n", out);
    return 0;
}

int cmd_tty(Shell *self, int argc, char **argv) {
    (void)self;
    bool silent = (argc > 1 && strcmp(argv[1], "-s") == 0);
    if (_isatty(_fileno(stdin))) {
        if (!silent) printf("/dev/tty\n");
        return 0;
    }
    if (!silent) printf("not a tty\n");
    return 1;
}

int cmd_logname(Shell *self, int argc, char **argv) {
    (void)self; (void)argc; (void)argv;
    char uname[256] = {0};
    DWORD len = sizeof(uname);
    if (GetUserNameA(uname, &len) && uname[0]) {
        printf("%s\n", uname);
        return 0;
    }
    if (GetEnvironmentVariableA("USERNAME", uname, sizeof(uname)) > 0) {
        printf("%s\n", uname);
        return 0;
    }
    fprintf(stderr, "logname: no login name\n");
    return 1;
}

/* ========================================================================= */
/*                          3. PATHCHK / GETCONF                             */
/* ========================================================================= */

int cmd_pathchk(Shell *self, int argc, char **argv) {
    (void)self;
    bool posix_port = false, extra_port = false;
    int idx = 1;
    while (idx < argc && argv[idx][0] == '-' && argv[idx][1] != '\0') {
        if (strcmp(argv[idx], "--") == 0) { idx++; break; }
        for (const char *p = argv[idx] + 1; *p; p++) {
            if (*p == 'p') posix_port = true;
            else if (*p == 'P') extra_port = true;
            else { fprintf(stderr, "pathchk: invalid option -- '%c'\n", *p); return 1; }
        }
        idx++;
    }
    if (idx >= argc) { fprintf(stderr, "pathchk: missing operand\n"); return 1; }
    int ret = 0;
    for (int i = idx; i < argc; i++) {
        const char *path = argv[i];
        size_t len = strlen(path);
        if (extra_port && len == 0) {
            fprintf(stderr, "pathchk: empty file name\n");
            ret = 1;
            continue;
        }
        size_t max_len = posix_port ? 256 : MAX_PATH;
        if (len > max_len) {
            fprintf(stderr, "pathchk: limit %zu exceeded by length %zu of file name '%s'\n", max_len, len, path);
            ret = 1;
            continue;
        }
        const char *p = path;
        while (*p) {
            while (*p == '/' || *p == '\\') p++;
            if (!*p) break;
            const char *cstart = p;
            while (*p && *p != '/' && *p != '\\') {
                if (posix_port && !isalnum((unsigned char)*p) && *p != '.' && *p != '_' && *p != '-') {
                    fprintf(stderr, "pathchk: nonportable character '%c' in file name '%s'\n", *p, path);
                    ret = 1;
                    break;
                }
                p++;
            }
            size_t clen = (size_t)(p - cstart);
            if (extra_port && cstart[0] == '-') {
                fprintf(stderr, "pathchk: leading '-' in a component of file name '%s'\n", path);
                ret = 1;
            }
            if (posix_port && clen > 14) {
                fprintf(stderr, "pathchk: limit 14 exceeded by length %zu of file name component\n", clen);
                ret = 1;
            }
        }
    }
    return ret;
}

int cmd_getconf(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) { fprintf(stderr, "usage: getconf system_var [pathname]\n"); return 1; }
    const char *v = argv[1];
    if (strcmp(v, "PATH_MAX") == 0 || strcmp(v, "_POSIX_PATH_MAX") == 0) printf("%d\n", MAX_PATH);
    else if (strcmp(v, "NAME_MAX") == 0 || strcmp(v, "_POSIX_NAME_MAX") == 0) printf("255\n");
    else if (strcmp(v, "ARG_MAX") == 0) printf("32767\n");
    else if (strcmp(v, "LINE_MAX") == 0) printf("%d\n", NTZSH_MAX_INPUT);
    else if (strcmp(v, "OPEN_MAX") == 0) printf("512\n");
    else if (strcmp(v, "PAGESIZE") == 0 || strcmp(v, "PAGE_SIZE") == 0) {
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        printf("%lu\n", (unsigned long)si.dwPageSize);
    } else if (strcmp(v, "_NPROCESSORS_ONLN") == 0 || strcmp(v, "NPROCESSORS_ONLN") == 0) {
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        printf("%lu\n", (unsigned long)si.dwNumberOfProcessors);
    } else if (strcmp(v, "_POSIX_VERSION") == 0) printf("200809\n");
    else if (strcmp(v, "PATH") == 0) printf("C:\\Windows\\System32;C:\\Windows\n");
    else {
        fprintf(stderr, "getconf: unrecognized variable '%s'\n", v);
        return 1;
    }
    return 0;
}

/* ========================================================================= */
/*                          4. EXPR                                          */
/* ========================================================================= */

typedef struct ExprCtx {
    char **argv;
    int argc;
    int pos;
    bool err;
} ExprCtx;

static char *expr_eval_or(ExprCtx *c);

static bool expr_is_int(const char *s, long long *out) {
    if (!s || !*s) return false;
    char *ep = NULL;
    long long v = _strtoi64(s, &ep, 10);
    if (ep && *ep == '\0') { *out = v; return true; }
    return false;
}

static bool expr_is_true(const char *s) {
    if (!s || !*s) return false;
    long long iv = 0;
    if (expr_is_int(s, &iv)) return iv != 0;
    return true;
}

static char *expr_eval_primary(ExprCtx *c) {
    if (c->pos >= c->argc) { c->err = true; return _strdup(""); }
    const char *tok = c->argv[c->pos++];
    if (strcmp(tok, "(") == 0) {
        char *val = expr_eval_or(c);
        if (c->pos < c->argc && strcmp(c->argv[c->pos], ")") == 0) c->pos++;
        else c->err = true;
        return val;
    }
    return _strdup(tok);
}

static char *expr_eval_match(ExprCtx *c) {
    char *left = expr_eval_primary(c);
    while (!c->err && c->pos < c->argc && strcmp(c->argv[c->pos], ":") == 0) {
        c->pos++;
        char *pat = expr_eval_primary(c);
        regex_t re;
        char anchored[512];
        snprintf(anchored, sizeof(anchored), "^%s", pat);
        free(pat);
        if (bsd_regcomp(&re, anchored, 0) == 0) {
            regmatch_t m[2];
            if (bsd_regexec(&re, left, 2, m, 0) == 0) {
                char res[64];
                if (m[1].rm_so >= 0) {
                    int len = m[1].rm_eo - m[1].rm_so;
                    char *sres = (char *)malloc((size_t)len + 1);
                    if (sres) {
                        memcpy(sres, left + m[1].rm_so, (size_t)len);
                        sres[len] = '\0';
                        free(left);
                        left = sres;
                    }
                } else {
                    snprintf(res, sizeof(res), "%d", m[0].rm_eo - m[0].rm_so);
                    free(left);
                    left = _strdup(res);
                }
            } else {
                free(left);
                left = _strdup("0");
            }
            bsd_regfree(&re);
        } else {
            c->err = true;
        }
    }
    return left;
}

static char *expr_eval_mul(ExprCtx *c) {
    char *left = expr_eval_match(c);
    while (!c->err && c->pos < c->argc) {
        const char *op = c->argv[c->pos];
        if (strcmp(op, "*") != 0 && strcmp(op, "/") != 0 && strcmp(op, "%") != 0) break;
        c->pos++;
        char *right = expr_eval_match(c);
        long long a = 0, b = 0;
        if (!expr_is_int(left, &a) || !expr_is_int(right, &b)) { c->err = true; free(right); break; }
        if ((op[0] == '/' || op[0] == '%') && b == 0) { c->err = true; free(right); break; }
        long long r = (op[0] == '*') ? (a * b) : (op[0] == '/') ? (a / b) : (a % b);
        char buf[64];
        snprintf(buf, sizeof(buf), "%lld", r);
        free(left); free(right);
        left = _strdup(buf);
    }
    return left;
}

static char *expr_eval_add(ExprCtx *c) {
    char *left = expr_eval_mul(c);
    while (!c->err && c->pos < c->argc) {
        const char *op = c->argv[c->pos];
        if (strcmp(op, "+") != 0 && strcmp(op, "-") != 0) break;
        c->pos++;
        char *right = expr_eval_mul(c);
        long long a = 0, b = 0;
        if (!expr_is_int(left, &a) || !expr_is_int(right, &b)) { c->err = true; free(right); break; }
        long long r = (op[0] == '+') ? (a + b) : (a - b);
        char buf[64];
        snprintf(buf, sizeof(buf), "%lld", r);
        free(left); free(right);
        left = _strdup(buf);
    }
    return left;
}

static char *expr_eval_cmp(ExprCtx *c) {
    char *left = expr_eval_add(c);
    while (!c->err && c->pos < c->argc) {
        const char *op = c->argv[c->pos];
        if (strcmp(op, "=") != 0 && strcmp(op, "!=") != 0 && strcmp(op, "<") != 0 &&
            strcmp(op, "<=") != 0 && strcmp(op, ">") != 0 && strcmp(op, ">=") != 0) break;
        c->pos++;
        char *right = expr_eval_add(c);
        long long a = 0, b = 0;
        int cmp;
        if (expr_is_int(left, &a) && expr_is_int(right, &b)) cmp = (a < b) ? -1 : (a > b) ? 1 : 0;
        else cmp = strcmp(left, right);
        bool res = false;
        if (strcmp(op, "=") == 0) res = (cmp == 0);
        else if (strcmp(op, "!=") == 0) res = (cmp != 0);
        else if (strcmp(op, "<") == 0) res = (cmp < 0);
        else if (strcmp(op, "<=") == 0) res = (cmp <= 0);
        else if (strcmp(op, ">") == 0) res = (cmp > 0);
        else if (strcmp(op, ">=") == 0) res = (cmp >= 0);
        free(left); free(right);
        left = _strdup(res ? "1" : "0");
    }
    return left;
}

static char *expr_eval_and(ExprCtx *c) {
    char *left = expr_eval_cmp(c);
    while (!c->err && c->pos < c->argc && strcmp(c->argv[c->pos], "&") == 0) {
        c->pos++;
        char *right = expr_eval_cmp(c);
        if (!expr_is_true(left) || !expr_is_true(right)) {
            free(left);
            left = _strdup("0");
        }
        free(right);
    }
    return left;
}

static char *expr_eval_or(ExprCtx *c) {
    char *left = expr_eval_and(c);
    while (!c->err && c->pos < c->argc && strcmp(c->argv[c->pos], "|") == 0) {
        c->pos++;
        char *right = expr_eval_and(c);
        if (expr_is_true(left)) {
            free(right);
        } else {
            free(left);
            left = expr_is_true(right) ? right : (free(right), _strdup("0"));
        }
    }
    return left;
}

int cmd_expr(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) { fprintf(stderr, "expr: missing operand\n"); return 2; }
    ExprCtx ctx = { argv, argc, 1, false };
    char *res = expr_eval_or(&ctx);
    if (ctx.err || ctx.pos < argc) {
        fprintf(stderr, "expr: syntax error\n");
        free(res);
        return 2;
    }
    printf("%s\n", res);
    int rc = expr_is_true(res) ? 0 : 1;
    free(res);
    return rc;
}

/* ========================================================================= */
/*                          5. DD                                            */
/* ========================================================================= */

static size_t dd_parse_size(const char *s) {
    char *ep = NULL;
    unsigned long long val = _strtoui64(s, &ep, 10);
    if (ep && *ep) {
        if (*ep == 'b') val *= 512ULL;
        else if (*ep == 'w') val *= 2ULL;
        else if (*ep == 'k' || *ep == 'K') val *= 1024ULL;
        else if (*ep == 'm' || *ep == 'M') val *= 1024ULL * 1024ULL;
        else if (*ep == 'g' || *ep == 'G') val *= 1024ULL * 1024ULL * 1024ULL;
    }
    return (size_t)val;
}

int cmd_dd(Shell *self, int argc, char **argv) {
    (void)self;
    const char *in_file = NULL, *out_file = NULL;
    size_t ibs = 512, obs = 512;
    long long count = -1, skip = 0, seek = 0;
    bool notrunc = false, conv_lcase = false, conv_ucase = false;

    for (int i = 1; i < argc; i++) {
        if (strncmp(argv[i], "if=", 3) == 0) in_file = argv[i] + 3;
        else if (strncmp(argv[i], "of=", 3) == 0) out_file = argv[i] + 3;
        else if (strncmp(argv[i], "bs=", 3) == 0) { ibs = obs = dd_parse_size(argv[i] + 3); }
        else if (strncmp(argv[i], "ibs=", 4) == 0) ibs = dd_parse_size(argv[i] + 4);
        else if (strncmp(argv[i], "obs=", 4) == 0) obs = dd_parse_size(argv[i] + 4);
        else if (strncmp(argv[i], "count=", 6) == 0) count = _strtoi64(argv[i] + 6, NULL, 10);
        else if (strncmp(argv[i], "skip=", 5) == 0) skip = _strtoi64(argv[i] + 5, NULL, 10);
        else if (strncmp(argv[i], "seek=", 5) == 0) seek = _strtoi64(argv[i] + 5, NULL, 10);
        else if (strncmp(argv[i], "conv=", 5) == 0) {
            if (strstr(argv[i] + 5, "notrunc")) notrunc = true;
            if (strstr(argv[i] + 5, "lcase")) conv_lcase = true;
            if (strstr(argv[i] + 5, "ucase")) conv_ucase = true;
        }
    }
    if (ibs == 0) ibs = 512;
    if (obs == 0) obs = 512;

    FILE *fin = stdin, *fout = stdout;
    if (in_file) {
        char w32[MAX_PATH];
        path_to_win32(in_file, w32, sizeof(w32));
        fin = fopen(w32, "rb");
        if (!fin) { fprintf(stderr, "dd: failed to open '%s'\n", in_file); return 1; }
    }
    if (out_file) {
        char w32[MAX_PATH];
        path_to_win32(out_file, w32, sizeof(w32));
        fout = fopen(w32, notrunc ? "r+b" : "wb");
        if (!fout && notrunc) fout = fopen(w32, "wb");
        if (!fout) { if (in_file) fclose(fin); fprintf(stderr, "dd: failed to open '%s'\n", out_file); return 1; }
    }

    char *buf = (char *)malloc(ibs > obs ? ibs : obs);
    if (!buf) { if (in_file) fclose(fin); if (out_file) fclose(fout); return 1; }

    for (long long s = 0; s < skip; s++) {
        if (fread(buf, 1, ibs, fin) == 0) break;
    }
    if (seek > 0 && out_file) _fseeki64(fout, seek * (long long)obs, SEEK_SET);

    long long full_in = 0, part_in = 0, full_out = 0, part_out = 0;
    unsigned long long total_bytes = 0;
    for (long long blk = 0; count < 0 || blk < count; blk++) {
        size_t n = fread(buf, 1, ibs, fin);
        if (n == 0) break;
        if (n == ibs) full_in++; else part_in++;
        if (conv_lcase) for (size_t k = 0; k < n; k++) buf[k] = (char)tolower((unsigned char)buf[k]);
        if (conv_ucase) for (size_t k = 0; k < n; k++) buf[k] = (char)toupper((unsigned char)buf[k]);
        size_t w = fwrite(buf, 1, n, fout);
        total_bytes += w;
        if (w == obs) full_out++; else part_out++;
        if (w < n) break;
    }
    fflush(fout);
    free(buf);
    if (in_file) fclose(fin);
    if (out_file) fclose(fout);

    fprintf(stderr, "%lld+%lld records in\n%lld+%lld records out\n%llu bytes copied\n",
            full_in, part_in, full_out, part_out, total_bytes);
    return 0;
}
