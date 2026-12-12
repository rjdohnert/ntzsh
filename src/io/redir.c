/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "redir.h"
#include "path/path_utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <io.h>
#include <fcntl.h>
#include <sys/stat.h>

static char *s_pending_heredoc = NULL;
static size_t s_pending_heredoc_len = 0;
static size_t s_pending_heredoc_cap = 0;
static bool s_has_pending_heredoc = false;

void redir_clear_pending_heredoc(void) {
    free(s_pending_heredoc);
    s_pending_heredoc = NULL;
    s_pending_heredoc_len = 0;
    s_pending_heredoc_cap = 0;
    s_has_pending_heredoc = false;
}

void redir_set_pending_heredoc(const char *content) {
    redir_clear_pending_heredoc();
    if (!content) return;
    size_t len = strlen(content);
    s_pending_heredoc = (char *)malloc(len + 1);
    if (!s_pending_heredoc) return;
    memcpy(s_pending_heredoc, content, len + 1);
    s_pending_heredoc_len = len;
    s_pending_heredoc_cap = len + 1;
    s_has_pending_heredoc = true;
}

void redir_append_pending_heredoc(const char *line, bool add_newline) {
    if (!line) line = "";
    size_t llen = strlen(line);
    size_t extra = llen + (add_newline ? 1 : 0);
    if (s_pending_heredoc_len + extra + 1 > s_pending_heredoc_cap) {
        size_t new_cap = s_pending_heredoc_cap ? s_pending_heredoc_cap * 2 : 1024;
        while (new_cap < s_pending_heredoc_len + extra + 1) new_cap *= 2;
        char *grown = (char *)realloc(s_pending_heredoc, new_cap);
        if (!grown) return;
        s_pending_heredoc = grown;
        s_pending_heredoc_cap = new_cap;
    }
    memcpy(s_pending_heredoc + s_pending_heredoc_len, line, llen);
    s_pending_heredoc_len += llen;
    if (add_newline) {
        s_pending_heredoc[s_pending_heredoc_len++] = '\n';
    }
    s_pending_heredoc[s_pending_heredoc_len] = '\0';
    s_has_pending_heredoc = true;
}

void redir_info_free(RedirInfo *info) {
    if (!info) return;
    free(info->heredoc_content);
    info->heredoc_content = NULL;
    info->heredoc_len = 0;
}

static bool redir_append_heredoc_content(RedirInfo *info, const char *str, bool add_newline) {
    if (!info || !str) return false;
    size_t slen = strlen(str);
    size_t extra = slen + (add_newline ? 1 : 0);
    char *grown = (char *)realloc(info->heredoc_content, info->heredoc_len + extra + 1);
    if (!grown) return false;
    info->heredoc_content = grown;
    memcpy(info->heredoc_content + info->heredoc_len, str, slen);
    info->heredoc_len += slen;
    if (add_newline) {
        info->heredoc_content[info->heredoc_len++] = '\n';
    }
    info->heredoc_content[info->heredoc_len] = '\0';
    return true;
}

static HANDLE create_heredoc_handle(const char *content) {
    char temp_dir[MAX_PATH];
    if (GetTempPathA(sizeof(temp_dir), temp_dir) == 0) return NULL;

    char target[MAX_PATH];
    snprintf(target, sizeof(target), "%s.ntzsh-heredoc.tmp", temp_dir);
    char temp_path[MAX_PATH];
    FILE *fp = path_create_temp_file(target, temp_path, sizeof(temp_path), "wb");
    if (!fp) return NULL;

    size_t len = content ? strlen(content) : 0;
    bool written = (len == 0 || fwrite(content, 1, len, fp) == len);
    if (fclose(fp) != 0) written = false;
    if (!written) {
        DeleteFileA(temp_path);
        return NULL;
    }

    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = NULL;
    sa.bInheritHandle = TRUE;
    wchar_t temp_w[MAX_PATH];
    HANDLE h = path_utf8_to_wide(temp_path, temp_w, MAX_PATH)
        ? CreateFileW(temp_w, GENERIC_READ,
                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                      &sa, OPEN_EXISTING,
                      FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE,
                      NULL)
        : INVALID_HANDLE_VALUE;
    if (h == INVALID_HANDLE_VALUE) {
        if (temp_w[0]) DeleteFileW(temp_w);
        return NULL;
    }
    return h;
}

static HANDLE create_temp_stream_handle(const unsigned char *data, size_t len) {
    char temp_dir[MAX_PATH];
    if (GetTempPathA(sizeof(temp_dir), temp_dir) == 0) return NULL;
    char target[MAX_PATH];
    snprintf(target, sizeof(target), "%s.ntzsh-dev.tmp", temp_dir);
    char temp_path[MAX_PATH];
    FILE *fp = path_create_temp_file(target, temp_path, sizeof(temp_path), "wb");
    if (!fp) return NULL;
    bool ok = (len == 0 || fwrite(data, 1, len, fp) == len);
    if (fclose(fp) != 0) ok = false;
    wchar_t temp_w[MAX_PATH];
    if (!ok || !path_utf8_to_wide(temp_path, temp_w, MAX_PATH)) {
        if (path_utf8_to_wide(temp_path, temp_w, MAX_PATH)) DeleteFileW(temp_w);
        return NULL;
    }
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    HANDLE h = CreateFileW(temp_w, GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           &sa, OPEN_EXISTING,
                           FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE,
                           NULL);
    if (h == INVALID_HANDLE_VALUE) {
        DeleteFileW(temp_w);
        return NULL;
    }
    return h;
}

static bool is_virtual_dev_path(const char *p) {
    if (!p) return false;
    return (_stricmp(p, "/dev/urandom") == 0 ||
            _stricmp(p, "/dev/random") == 0 ||
            _stricmp(p, "/dev/zero") == 0 ||
            _stricmp(p, "/dev/stdin") == 0 ||
            _stricmp(p, "/dev/stdout") == 0 ||
            _stricmp(p, "/dev/stderr") == 0 ||
            _strnicmp(p, "/dev/fd/", 8) == 0);
}

static HANDLE open_virtual_dev_handle(const char *p, bool is_write) {
    if (!p) return NULL;
    if (_stricmp(p, "/dev/urandom") == 0 || _stricmp(p, "/dev/random") == 0) {
        if (is_write) {
            SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
            return CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        }
        unsigned char buf[4096];
        typedef BOOLEAN (WINAPI *pfnRtlGenRandom)(PVOID, ULONG);
        HMODULE hAdv = GetModuleHandleA("advapi32.dll");
        pfnRtlGenRandom gen = hAdv ? (pfnRtlGenRandom)GetProcAddress(hAdv, "SystemFunction036") : NULL;
        if (gen) {
            gen(buf, sizeof(buf));
        } else {
            memset(buf, 0xA5, sizeof(buf));
        }
        return create_temp_stream_handle(buf, sizeof(buf));
    }
    if (_stricmp(p, "/dev/zero") == 0) {
        if (is_write) {
            SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
            return CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        }
        unsigned char buf[4096];
        memset(buf, 0, sizeof(buf));
        return create_temp_stream_handle(buf, sizeof(buf));
    }
    HANDLE src_h = INVALID_HANDLE_VALUE;
    if (_stricmp(p, "/dev/stdin") == 0) src_h = GetStdHandle(STD_INPUT_HANDLE);
    else if (_stricmp(p, "/dev/stdout") == 0) src_h = GetStdHandle(STD_OUTPUT_HANDLE);
    else if (_stricmp(p, "/dev/stderr") == 0) src_h = GetStdHandle(STD_ERROR_HANDLE);
    else if (_strnicmp(p, "/dev/fd/", 8) == 0) {
        int fd = atoi(p + 8);
        if (fd >= 0) src_h = (HANDLE)_get_osfhandle(fd);
    }
    if (src_h == INVALID_HANDLE_VALUE || src_h == NULL) return NULL;
    HANDLE dup = NULL;
    if (!DuplicateHandle(GetCurrentProcess(), src_h, GetCurrentProcess(), &dup, 0, TRUE, DUPLICATE_SAME_ACCESS)) {
        return NULL;
    }
    return dup;
}

void redir_preprocess(const char *in, char *out, size_t max_len) {
    if (!in || !out || max_len == 0) return;

    const char *src = in;
    char *dst = out;
    char *end = out + max_len - 1;

    bool in_single = false;
    bool in_double = false;

    while (*src && dst < end) {
        if (*src == '\'' && !in_double) {
            in_single = !in_single;
            *dst++ = *src++;
            continue;
        }
        if (*src == '"' && !in_single) {
            in_double = !in_double;
            *dst++ = *src++;
            continue;
        }

        if (in_single || in_double) {
            if (*src == '\\' && *(src + 1) && in_double) {
                *dst++ = *src++;
                if (dst < end) *dst++ = *src++;
            } else {
                *dst++ = *src++;
            }
            continue;
        }

        /* Preserve process substitution <(cmd) and >(cmd) intact */
        if ((src[0] == '<' || src[0] == '>') && src[1] == '(') {
            int pdepth = 0;
            bool p_sq = false, p_dq = false;
            if (dst < end) *dst++ = *src++;
            while (*src && dst < end) {
                char c = *src++;
                *dst++ = c;
                if (c == '\\' && !p_sq && *src && dst < end) {
                    *dst++ = *src++;
                    continue;
                }
                if (c == '\'' && !p_dq) p_sq = !p_sq;
                else if (c == '"' && !p_sq) p_dq = !p_dq;
                else if (!p_sq && !p_dq) {
                    if (c == '(') pdepth++;
                    else if (c == ')') {
                        pdepth--;
                        if (pdepth == 0) break;
                    }
                }
            }
            continue;
        }

        /* Check for 2>&1 or 1>&2 */
        if ((src[0] == '2' && src[1] == '>' && src[2] == '&' && src[3] == '1') ||
            (src[0] == '1' && src[1] == '>' && src[2] == '&' && src[3] == '2')) {
            if (dst > out && *(dst - 1) != ' ' && *(dst - 1) != '\t' && dst < end) *dst++ = ' ';
            if (dst < end) *dst++ = *src++;
            if (dst < end) *dst++ = *src++;
            if (dst < end) *dst++ = *src++;
            if (dst < end) *dst++ = *src++;
            if (dst < end && *src != ' ' && *src != '\t' && *src != '\0') *dst++ = ' ';
            continue;
        }

        /* Check for &>> */
        if (src[0] == '&' && src[1] == '>' && src[2] == '>') {
            if (dst > out && *(dst - 1) != ' ' && *(dst - 1) != '\t' && dst < end) *dst++ = ' ';
            if (dst < end) *dst++ = *src++;
            if (dst < end) *dst++ = *src++;
            if (dst < end) *dst++ = *src++;
            if (dst < end && *src != ' ' && *src != '\t' && *src != '\0') *dst++ = ' ';
            continue;
        }

        /* Check for &> or >& */
        if ((src[0] == '&' && src[1] == '>') || (src[0] == '>' && src[1] == '&')) {
            if (dst > out && *(dst - 1) != ' ' && *(dst - 1) != '\t' && dst < end) *dst++ = ' ';
            if (dst < end) *dst++ = *src++;
            if (dst < end) *dst++ = *src++;
            if (dst < end && *src != ' ' && *src != '\t' && *src != '\0') *dst++ = ' ';
            continue;
        }

        /* Check for 2>> or 1>> */
        if ((src[0] == '2' || src[0] == '1') && src[1] == '>' && src[2] == '>') {
            if (dst > out && *(dst - 1) != ' ' && *(dst - 1) != '\t' && dst < end) *dst++ = ' ';
            if (dst < end) *dst++ = *src++;
            if (dst < end) *dst++ = *src++;
            if (dst < end) *dst++ = *src++;
            if (dst < end && *src != ' ' && *src != '\t' && *src != '\0') *dst++ = ' ';
            continue;
        }

        /* Check for 2> or 1> or 0< */
        if ((src[0] == '2' && src[1] == '>') || (src[0] == '1' && src[1] == '>') || (src[0] == '0' && src[1] == '<')) {
            if (dst > out && *(dst - 1) != ' ' && *(dst - 1) != '\t' && dst < end) *dst++ = ' ';
            if (dst < end) *dst++ = *src++;
            if (dst < end) *dst++ = *src++;
            if (dst < end && *src != ' ' && *src != '\t' && *src != '\0') *dst++ = ' ';
            continue;
        }

        /* Check for >> */
        if (src[0] == '>' && src[1] == '>') {
            if (dst > out && *(dst - 1) != ' ' && *(dst - 1) != '\t' && dst < end) *dst++ = ' ';
            if (dst < end) *dst++ = *src++;
            if (dst < end) *dst++ = *src++;
            if (dst < end && *src != ' ' && *src != '\t' && *src != '\0') *dst++ = ' ';
            continue;
        }

        /* Check for <<< */
        if (src[0] == '<' && src[1] == '<' && src[2] == '<') {
            if (dst > out && *(dst - 1) != ' ' && *(dst - 1) != '\t' && dst < end) *dst++ = ' ';
            if (dst < end) *dst++ = *src++;
            if (dst < end) *dst++ = *src++;
            if (dst < end) *dst++ = *src++;
            if (dst < end && *src != ' ' && *src != '\t' && *src != '\0') *dst++ = ' ';
            continue;
        }

        /* Check for <<- */
        if (src[0] == '<' && src[1] == '<' && src[2] == '-') {
            if (dst > out && *(dst - 1) != ' ' && *(dst - 1) != '\t' && dst < end) *dst++ = ' ';
            if (dst < end) *dst++ = *src++;
            if (dst < end) *dst++ = *src++;
            if (dst < end) *dst++ = *src++;
            if (dst < end && *src != ' ' && *src != '\t' && *src != '\0') *dst++ = ' ';
            continue;
        }

        /* Check for << */
        if (src[0] == '<' && src[1] == '<') {
            if (dst > out && *(dst - 1) != ' ' && *(dst - 1) != '\t' && dst < end) *dst++ = ' ';
            if (dst < end) *dst++ = *src++;
            if (dst < end) *dst++ = *src++;
            if (dst < end && *src != ' ' && *src != '\t' && *src != '\0') *dst++ = ' ';
            continue;
        }

        /* Check for > or < */
        if (src[0] == '>' || src[0] == '<') {
            if (dst > out && *(dst - 1) != ' ' && *(dst - 1) != '\t' && dst < end) *dst++ = ' ';
            if (dst < end) *dst++ = *src++;
            if (dst < end && *src != ' ' && *src != '\t' && *src != '\0') *dst++ = ' ';
            continue;
        }

        *dst++ = *src++;
    }

    *dst = '\0';
}

bool redir_extract(int *argc_ptr, char **argv, RedirInfo *info) {
    if (!argc_ptr || !argv || !info) return false;

    memset(info, 0, sizeof(RedirInfo));
    int argc = *argc_ptr;
    int i = 0;

    while (i < argc) {
        char *tok = argv[i];
        if (!tok) { i++; continue; }

        if (strcmp(tok, "2>&1") == 0) {
            info->stderr_to_stdout = true;
            for (int k = i; k < argc; k++) argv[k] = argv[k + 1];
            argc--;
            continue;
        }
        if (strcmp(tok, "1>&2") == 0) {
            info->stdout_to_stderr = true;
            for (int k = i; k < argc; k++) argv[k] = argv[k + 1];
            argc--;
            continue;
        }

        bool is_herestring = (strcmp(tok, "<<<") == 0);
        bool is_heredoc = (strcmp(tok, "<<") == 0 || strcmp(tok, "<<-") == 0);
        bool is_stdout = (strcmp(tok, ">") == 0 || strcmp(tok, "1>") == 0);
        bool is_stdout_app = (strcmp(tok, ">>") == 0 || strcmp(tok, "1>>") == 0);
        bool is_stdin = (strcmp(tok, "<") == 0 || strcmp(tok, "0<") == 0);
        bool is_stderr = (strcmp(tok, "2>") == 0);
        bool is_stderr_app = (strcmp(tok, "2>>") == 0);
        bool is_all = (strcmp(tok, "&>") == 0 || strcmp(tok, ">&") == 0);
        bool is_all_app = (strcmp(tok, "&>>") == 0);

        if (is_herestring || is_heredoc || is_stdout || is_stdout_app || is_stdin || is_stderr || is_stderr_app || is_all || is_all_app) {
            if (i + 1 >= argc) {
                fprintf(stderr, "ntzsh: parse error near `\\n`\n");
                return false;
            }

            if (is_herestring) {
                const char *val = argv[i + 1];
                free(info->heredoc_content);
                info->heredoc_content = NULL;
                info->heredoc_len = 0;
                if (!redir_append_heredoc_content(info, val, true)) {
                    redir_info_free(info);
                    return false;
                }
                info->has_heredoc = true;
            } else if (is_heredoc) {
                if (s_has_pending_heredoc) {
                    free(info->heredoc_content);
                    info->heredoc_content = s_pending_heredoc;
                    info->heredoc_len = s_pending_heredoc_len;
                    s_pending_heredoc = NULL;
                    s_pending_heredoc_len = 0;
                    s_pending_heredoc_cap = 0;
                    s_has_pending_heredoc = false;
                    info->has_heredoc = true;
                } else {
                    /* Read interactively from stdin */
                    char delim[128];
                    strncpy(delim, argv[i + 1], sizeof(delim) - 1);
                    delim[sizeof(delim) - 1] = '\0';
                    if (delim[0] == '"' || delim[0] == '\'') {
                        size_t dlen = strlen(delim);
                        if (dlen > 1 && delim[dlen - 1] == delim[0]) {
                            delim[dlen - 1] = '\0';
                            memmove(delim, delim + 1, dlen);
                        }
                    }
                    bool strip_tabs = (strcmp(tok, "<<-") == 0);
                    free(info->heredoc_content);
                    info->heredoc_content = _strdup("");
                    info->heredoc_len = 0;
                    char line_in[NTZSH_MAX_INPUT];
                    while (1) {
                        if (_isatty(_fileno(stdin))) {
                            printf("heredoc> ");
                            fflush(stdout);
                        }
                        if (!fgets(line_in, sizeof(line_in), stdin)) break;
                        char check_line[NTZSH_MAX_INPUT];
                        strncpy(check_line, line_in, sizeof(check_line) - 1);
                        check_line[sizeof(check_line) - 1] = '\0';
                        char *nl = strchr(check_line, '\n'); if (nl) *nl = '\0';
                        char *cr = strchr(check_line, '\r'); if (cr) *cr = '\0';
                        char *pcheck = check_line;
                        if (strip_tabs) while (*pcheck == '\t') pcheck++;
                        if (strcmp(pcheck, delim) == 0) break;

                        const char *ptake = line_in;
                        if (strip_tabs) while (*ptake == '\t') ptake++;
                        redir_append_heredoc_content(info, ptake, false);
                    }
                    info->has_heredoc = true;
                }
            } else {
                char target_win32[NTZSH_MAX_PATH];
                if (_stricmp(argv[i + 1], "/dev/null") == 0) {
                    strcpy(target_win32, "NUL");
                } else if (_stricmp(argv[i + 1], "/dev/tty") == 0) {
                    strcpy(target_win32, is_stdin ? "CONIN$" : "CONOUT$");
                } else if (is_virtual_dev_path(argv[i + 1])) {
                    strncpy(target_win32, argv[i + 1], sizeof(target_win32) - 1);
                    target_win32[sizeof(target_win32) - 1] = '\0';
                } else {
                    path_to_win32(argv[i + 1], target_win32, sizeof(target_win32));
                }

                if (is_stdout || is_stdout_app) {
                    strncpy(info->stdout_file, target_win32, sizeof(info->stdout_file) - 1);
                    info->stdout_append = is_stdout_app;
                    info->has_stdout = true;
                } else if (is_stdin) {
                    strncpy(info->stdin_file, target_win32, sizeof(info->stdin_file) - 1);
                    info->has_stdin = true;
                } else if (is_stderr || is_stderr_app) {
                    strncpy(info->stderr_file, target_win32, sizeof(info->stderr_file) - 1);
                    info->stderr_append = is_stderr_app;
                    info->has_stderr = true;
                } else if (is_all || is_all_app) {
                    strncpy(info->stdout_file, target_win32, sizeof(info->stdout_file) - 1);
                    info->stdout_append = is_all_app;
                    info->has_stdout = true;
                    info->stderr_to_stdout = true;
                }
            }

            /* Shift argv left by 2 positions */
            for (int k = i; k < argc - 1; k++) {
                argv[k] = argv[k + 2];
            }
            argc -= 2;
            continue;
        }

        i++;
    }

    *argc_ptr = argc;
    return true;
}

bool redir_apply_crt(const RedirInfo *info, RedirContext *ctx) {
    if (!info || !ctx) return false;

    memset(ctx, 0, sizeof(RedirContext));
    ctx->saved_stdin = -1;
    ctx->saved_stdout = -1;
    ctx->saved_stderr = -1;
    ctx->is_active = true;

    if (fflush(stdout) != 0 || fflush(stderr) != 0) {
        redir_restore_crt(ctx);
        return false;
    }

    if (info->has_heredoc) {
        HANDLE h_read = create_heredoc_handle(info->heredoc_content);
        if (!h_read) goto fail;

        int fd = _open_osfhandle((intptr_t)h_read, _O_RDONLY);
        if (fd < 0) {
            CloseHandle(h_read);
            goto fail;
        }
        int saved = _dup(_fileno(stdin));
        if (saved < 0) {
            _close(fd);
            goto fail;
        }
        ctx->saved_stdin = saved;
        if (_dup2(fd, _fileno(stdin)) != 0) {
            _close(fd);
            goto fail;
        }
        _close(fd);
    } else if (info->has_stdin) {
        int fd = -1;
        if (is_virtual_dev_path(info->stdin_file)) {
            HANDLE hv = open_virtual_dev_handle(info->stdin_file, false);
            if (hv) {
                fd = _open_osfhandle((intptr_t)hv, _O_RDONLY);
                if (fd < 0) CloseHandle(hv);
            }
        } else {
            wchar_t wpath[NTZSH_MAX_PATH];
            if (path_utf8_to_wide(info->stdin_file, wpath, NTZSH_MAX_PATH)) {
                fd = _wopen(wpath, _O_RDONLY);
            }
        }
        if (fd < 0) {
            fprintf(stderr, "ntzsh: cannot open input file: %s\n", info->stdin_file);
            goto fail;
        }
        int saved = _dup(_fileno(stdin));
        if (saved < 0) {
            _close(fd);
            goto fail;
        }
        ctx->saved_stdin = saved;
        if (_dup2(fd, _fileno(stdin)) != 0) {
            _close(fd);
            goto fail;
        }
        _close(fd);
    }

    if (info->has_stdout) {
        int mode = _O_WRONLY | _O_CREAT | (info->stdout_append ? _O_APPEND : _O_TRUNC);
        int fd = -1;
        if (is_virtual_dev_path(info->stdout_file)) {
            HANDLE hv = open_virtual_dev_handle(info->stdout_file, true);
            if (hv) {
                fd = _open_osfhandle((intptr_t)hv, _O_WRONLY);
                if (fd < 0) CloseHandle(hv);
            }
        } else {
            wchar_t wpath[NTZSH_MAX_PATH];
            if (path_utf8_to_wide(info->stdout_file, wpath, NTZSH_MAX_PATH)) {
                fd = _wopen(wpath, mode, _S_IREAD | _S_IWRITE);
            }
        }
        if (fd < 0) {
            fprintf(stderr, "ntzsh: cannot open output file: %s\n", info->stdout_file);
            goto fail;
        }
        int saved = _dup(_fileno(stdout));
        if (saved < 0) {
            _close(fd);
            goto fail;
        }
        ctx->saved_stdout = saved;
        if (_dup2(fd, _fileno(stdout)) != 0) {
            _close(fd);
            goto fail;
        }
        _close(fd);
    }

    if (info->has_stderr) {
        int mode = _O_WRONLY | _O_CREAT | (info->stderr_append ? _O_APPEND : _O_TRUNC);
        int fd = -1;
        if (is_virtual_dev_path(info->stderr_file)) {
            HANDLE hv = open_virtual_dev_handle(info->stderr_file, true);
            if (hv) {
                fd = _open_osfhandle((intptr_t)hv, _O_WRONLY);
                if (fd < 0) CloseHandle(hv);
            }
        } else {
            wchar_t wpath[NTZSH_MAX_PATH];
            if (path_utf8_to_wide(info->stderr_file, wpath, NTZSH_MAX_PATH)) {
                fd = _wopen(wpath, mode, _S_IREAD | _S_IWRITE);
            }
        }
        if (fd < 0) {
            fprintf(stderr, "ntzsh: cannot open error file: %s\n", info->stderr_file);
            goto fail;
        }
        int saved = _dup(_fileno(stderr));
        if (saved < 0) {
            _close(fd);
            goto fail;
        }
        ctx->saved_stderr = saved;
        if (_dup2(fd, _fileno(stderr)) != 0) {
            _close(fd);
            goto fail;
        }
        _close(fd);
    }

    if (info->stderr_to_stdout) {
        if (ctx->saved_stderr < 0) {
            ctx->saved_stderr = _dup(_fileno(stderr));
            if (ctx->saved_stderr < 0) goto fail;
        }
        if (_dup2(_fileno(stdout), _fileno(stderr)) != 0) goto fail;
    } else if (info->stdout_to_stderr) {
        if (ctx->saved_stdout < 0) {
            ctx->saved_stdout = _dup(_fileno(stdout));
            if (ctx->saved_stdout < 0) goto fail;
        }
        if (_dup2(_fileno(stderr), _fileno(stdout)) != 0) goto fail;
    }

    return true;

fail:
    redir_restore_crt(ctx);
    return false;
}

void redir_restore_crt(RedirContext *ctx) {
    if (!ctx || !ctx->is_active) return;

    fflush(stdout);
    fflush(stderr);

    if (ctx->saved_stdin >= 0) {
        _dup2(ctx->saved_stdin, _fileno(stdin));
        _close(ctx->saved_stdin);
        ctx->saved_stdin = -1;
        if (_isatty(_fileno(stdin))) {
            setvbuf(stdin, NULL, _IONBF, 0);
        }
    }
    if (ctx->saved_stdout >= 0) {
        _dup2(ctx->saved_stdout, _fileno(stdout));
        _close(ctx->saved_stdout);
        ctx->saved_stdout = -1;
        if (_isatty(_fileno(stdout))) {
            setvbuf(stdout, NULL, _IONBF, 0);
        }
    }
    if (ctx->saved_stderr >= 0) {
        _dup2(ctx->saved_stderr, _fileno(stderr));
        _close(ctx->saved_stderr);
        ctx->saved_stderr = -1;
        if (_isatty(_fileno(stderr))) {
            setvbuf(stderr, NULL, _IONBF, 0);
        }
    }

    ctx->is_active = false;
}

bool redir_setup_handles(const RedirInfo *info, RedirHandles *hdls) {
    if (!info || !hdls) return false;

    memset(hdls, 0, sizeof(RedirHandles));
    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    sa.lpSecurityDescriptor = NULL;

    if (info->has_heredoc) {
        hdls->h_in = create_heredoc_handle(info->heredoc_content);
        if (!hdls->h_in) {
            fprintf(stderr, "ntzsh: cannot create here-document temporary file\n");
            return false;
        }
        hdls->should_close_in = true;
    } else if (info->has_stdin) {
        if (is_virtual_dev_path(info->stdin_file)) {
            hdls->h_in = open_virtual_dev_handle(info->stdin_file, false);
        } else {
            wchar_t wpath[NTZSH_MAX_PATH];
            hdls->h_in = path_utf8_to_wide(info->stdin_file, wpath, NTZSH_MAX_PATH)
                ? CreateFileW(wpath, GENERIC_READ, FILE_SHARE_READ, &sa,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL)
                : INVALID_HANDLE_VALUE;
        }
        if (!hdls->h_in || hdls->h_in == INVALID_HANDLE_VALUE) {
            fprintf(stderr, "ntzsh: cannot open input file: %s\n", info->stdin_file);
            hdls->h_in = NULL;
            return false;
        }
        hdls->should_close_in = true;
    }

    if (info->has_stdout) {
        if (is_virtual_dev_path(info->stdout_file)) {
            hdls->h_out = open_virtual_dev_handle(info->stdout_file, true);
        } else {
            DWORD disp = info->stdout_append ? OPEN_ALWAYS : CREATE_ALWAYS;
            wchar_t wpath[NTZSH_MAX_PATH];
            hdls->h_out = path_utf8_to_wide(info->stdout_file, wpath, NTZSH_MAX_PATH)
                ? CreateFileW(wpath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              &sa, disp, FILE_ATTRIBUTE_NORMAL, NULL)
                : INVALID_HANDLE_VALUE;
        }
        if (!hdls->h_out || hdls->h_out == INVALID_HANDLE_VALUE) {
            fprintf(stderr, "ntzsh: cannot open output file: %s\n", info->stdout_file);
            hdls->h_out = NULL;
            redir_cleanup_handles(hdls);
            return false;
        }
        if (info->stdout_append && !is_virtual_dev_path(info->stdout_file)) {
            SetFilePointer(hdls->h_out, 0, NULL, FILE_END);
        }
        hdls->should_close_out = true;
    }

    if (info->has_stderr) {
        if (is_virtual_dev_path(info->stderr_file)) {
            hdls->h_err = open_virtual_dev_handle(info->stderr_file, true);
        } else {
            DWORD disp = info->stderr_append ? OPEN_ALWAYS : CREATE_ALWAYS;
            wchar_t wpath[NTZSH_MAX_PATH];
            hdls->h_err = path_utf8_to_wide(info->stderr_file, wpath, NTZSH_MAX_PATH)
                ? CreateFileW(wpath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              &sa, disp, FILE_ATTRIBUTE_NORMAL, NULL)
                : INVALID_HANDLE_VALUE;
        }
        if (!hdls->h_err || hdls->h_err == INVALID_HANDLE_VALUE) {
            fprintf(stderr, "ntzsh: cannot open error file: %s\n", info->stderr_file);
            hdls->h_err = NULL;
            redir_cleanup_handles(hdls);
            return false;
        }
        if (info->stderr_append && !is_virtual_dev_path(info->stderr_file)) {
            SetFilePointer(hdls->h_err, 0, NULL, FILE_END);
        }
        hdls->should_close_err = true;
    }

    if (info->stderr_to_stdout) {
        if (hdls->should_close_err && hdls->h_err) {
            CloseHandle(hdls->h_err);
            hdls->h_err = NULL;
        }
        HANDLE h_target = hdls->h_out ? hdls->h_out : GetStdHandle(STD_OUTPUT_HANDLE);
        DuplicateHandle(GetCurrentProcess(), h_target, GetCurrentProcess(),
                        &hdls->h_err, 0, TRUE, DUPLICATE_SAME_ACCESS);
        hdls->should_close_err = true;
    } else if (info->stdout_to_stderr) {
        if (hdls->should_close_out && hdls->h_out) {
            CloseHandle(hdls->h_out);
            hdls->h_out = NULL;
        }
        HANDLE h_target = hdls->h_err ? hdls->h_err : GetStdHandle(STD_ERROR_HANDLE);
        DuplicateHandle(GetCurrentProcess(), h_target, GetCurrentProcess(),
                        &hdls->h_out, 0, TRUE, DUPLICATE_SAME_ACCESS);
        hdls->should_close_out = true;
    }

    return true;
}

void redir_cleanup_handles(RedirHandles *hdls) {
    if (!hdls) return;
    if (hdls->should_close_in && hdls->h_in) {
        CloseHandle(hdls->h_in);
        hdls->h_in = NULL;
        hdls->should_close_in = false;
    }
    if (hdls->should_close_out && hdls->h_out) {
        CloseHandle(hdls->h_out);
        hdls->h_out = NULL;
        hdls->should_close_out = false;
    }
    if (hdls->should_close_err && hdls->h_err) {
        CloseHandle(hdls->h_err);
        hdls->h_err = NULL;
        hdls->should_close_err = false;
    }
}
