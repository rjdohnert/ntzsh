/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "batch_engine.h"
#include "batch_parser.h"
#include "../core/shell.h"
#include "../cmd/cmd_builtins.h"
#include "../path/path_utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <io.h>

static void batch_free_args(int argc, char **argv) {
    for (int i = 0; i < argc; i++) free(argv[i]);
    free(argv);
}

static bool batch_parse_call_args(const char *text, int *out_argc, char ***out_argv) {
    *out_argc = 0;
    *out_argv = NULL;
    while (*text == ' ' || *text == '\t') text++;
    while (*text) {
        char value[NTZSH_MAX_INPUT];
        size_t len = 0;
        bool in_quotes = false;
        while (*text) {
            if (*text == '"') {
                in_quotes = !in_quotes;
                text++;
                continue;
            }
            if (!in_quotes && (*text == ' ' || *text == '\t')) break;
            if (len + 1 < sizeof(value)) value[len++] = *text++;
            else {
                batch_free_args(*out_argc, *out_argv);
                *out_argc = 0;
                *out_argv = NULL;
                return false;
            }
        }
        value[len] = '\0';
        while (*text == ' ' || *text == '\t') text++;
        if (len == 0 && !in_quotes) continue;

        char **grown = (char **)realloc(*out_argv, (*out_argc + 1) * sizeof(char *));
        if (!grown) {
            batch_free_args(*out_argc, *out_argv);
            *out_argc = 0;
            *out_argv = NULL;
            return false;
        }
        *out_argv = grown;
        (*out_argv)[*out_argc] = _strdup(value);
        if (!(*out_argv)[*out_argc]) {
            batch_free_args(*out_argc, *out_argv);
            *out_argc = 0;
            *out_argv = NULL;
            return false;
        }
        (*out_argc)++;
    }
    return true;
}

static void batch_eval_var_expr(Shell *self, const char *raw_expr, char *result, size_t res_len) {
    result[0] = '\0';
    char name_buf[128];
    const char *colon = strchr(raw_expr, ':');
    if (!colon) {
        if (_stricmp(raw_expr, "RANDOM") == 0) {
            snprintf(result, res_len, "%d", rand() % 32768);
            return;
        } else if (_stricmp(raw_expr, "DATE") == 0) {
            SYSTEMTIME st;
            GetLocalTime(&st);
            static const char *days[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
            snprintf(result, res_len, "%s %02d/%02d/%04d", days[st.wDayOfWeek % 7], st.wMonth, st.wDay, st.wYear);
            return;
        } else if (_stricmp(raw_expr, "TIME") == 0) {
            SYSTEMTIME st;
            GetLocalTime(&st);
            snprintf(result, res_len, "%2d:%02d:%02d.%02d", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds / 10);
            return;
        } else if (_stricmp(raw_expr, "CD") == 0) {
            char cwd[MAX_PATH] = {0};
            DWORD cn = GetCurrentDirectoryA(sizeof(cwd), cwd);
            if (cn > 0 && cn < sizeof(cwd)) {
                strncpy(result, cwd, res_len - 1);
                result[res_len - 1] = '\0';
            }
            return;
        } else if (_stricmp(raw_expr, "CMDEXTVERSION") == 0) {
            strncpy(result, "2", res_len - 1);
            result[res_len - 1] = '\0';
            return;
        } else if (_stricmp(raw_expr, "ERRORLEVEL") == 0) {
            snprintf(result, res_len, "%d", self ? self->last_exit_code : 0);
            return;
        }
        DWORD en = GetEnvironmentVariableA(raw_expr, result, (DWORD)res_len);
        if (en == 0 || en >= (DWORD)res_len) result[0] = '\0';
        return;
    }
    size_t nlen = (size_t)(colon - raw_expr);
    if (nlen >= sizeof(name_buf)) nlen = sizeof(name_buf) - 1;
    memcpy(name_buf, raw_expr, nlen);
    name_buf[nlen] = '\0';

    char full_val[NTZSH_MAX_INPUT] = {0};
    if (_stricmp(name_buf, "DATE") == 0) {
        SYSTEMTIME st;
        GetLocalTime(&st);
        static const char *days[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
        snprintf(full_val, sizeof(full_val), "%s %02d/%02d/%04d", days[st.wDayOfWeek % 7], st.wMonth, st.wDay, st.wYear);
    } else if (_stricmp(name_buf, "TIME") == 0) {
        SYSTEMTIME st;
        GetLocalTime(&st);
        snprintf(full_val, sizeof(full_val), "%2d:%02d:%02d.%02d", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds / 10);
    } else if (_stricmp(name_buf, "CD") == 0) {
        GetCurrentDirectoryA(sizeof(full_val), full_val);
    } else {
        DWORD len = GetEnvironmentVariableA(name_buf, full_val, sizeof(full_val));
        if (len == 0) return;
    }

    colon++; /* skip ':' */
    if (*colon == '~') {
        /* Substring slice: ~start[,len] */
        colon++;
        int start = atoi(colon);
        int vlen = (int)strlen(full_val);
        if (start < 0) start = vlen + start;
        if (start < 0) start = 0;
        if (start > vlen) start = vlen;

        const char *comma = strchr(colon, ',');
        int take_len = vlen - start;
        if (comma) {
            int req_len = atoi(comma + 1);
            if (req_len < 0) {
                take_len = (vlen - start) + req_len;
                if (take_len < 0) take_len = 0;
            } else {
                take_len = req_len;
            }
        }
        if (take_len > vlen - start) take_len = vlen - start;
        if (take_len < 0) take_len = 0;
        if ((size_t)take_len >= res_len) take_len = (int)res_len - 1;
        memcpy(result, full_val + start, take_len);
        result[take_len] = '\0';
    } else {
        /* Substring replacement: find=replace */
        const char *eq = strchr(colon, '=');
        if (eq) {
            char find_buf[128] = {0};
            size_t flen = (size_t)(eq - colon);
            if (flen >= sizeof(find_buf)) flen = sizeof(find_buf) - 1;
            memcpy(find_buf, colon, flen);
            find_buf[flen] = '\0';
            const char *replace_str = eq + 1;
            size_t rlen = strlen(replace_str);

            if (find_buf[0] == '*') {
                const char *actual_find = find_buf + 1;
                char *pos = strstr(full_val, actual_find);
                if (pos) {
                    pos += strlen(actual_find);
                    snprintf(result, res_len, "%s%s", replace_str, pos);
                } else {
                    strncpy(result, full_val, res_len - 1);
                    result[res_len - 1] = '\0';
                }
            } else if (flen > 0) {
                char *dst = result;
                char *dst_end = result + res_len - 1;
                const char *src = full_val;
                while (*src && dst < dst_end) {
                    if (_strnicmp(src, find_buf, flen) == 0) {
                        for (size_t k = 0; k < rlen && dst < dst_end; k++) *dst++ = replace_str[k];
                        src += flen;
                    } else {
                        *dst++ = *src++;
                    }
                }
                *dst = '\0';
            } else {
                strncpy(result, full_val, res_len - 1);
                result[res_len - 1] = '\0';
            }
        } else {
            strncpy(result, full_val, res_len - 1);
            result[res_len - 1] = '\0';
        }
    }
}

void batch_expand_variables(BatchContext *ctx, const char *input, char *output, size_t max_len) {
    if (!input || !output || max_len == 0) return;
    if (!ctx) {
        strncpy(output, input, max_len - 1);
        output[max_len - 1] = '\0';
        return;
    }

    const char *src = input;
    char *dst = output;
    char *end = output + max_len - 1;

    while (*src && dst < end) {
        /* Check parameter modifier e.g. %~dp0, %~f0, %~nx0, %~z1, %~t1, %~1 */
        if (*src == '%' && *(src + 1) == '~') {
            const char *p = src + 2;
            bool get_d = false, get_p = false, get_n = false, get_x = false;
            bool get_f = false, get_s = false, get_a = false, get_t = false, get_z = false;
            while (*p && !isdigit((unsigned char)*p) && *p != '%') {
                char m = (char)tolower((unsigned char)*p);
                if (m == 'd') get_d = true;
                else if (m == 'p') get_p = true;
                else if (m == 'n') get_n = true;
                else if (m == 'x') get_x = true;
                else if (m == 'f') get_f = true;
                else if (m == 's') get_s = true;
                else if (m == 'a') get_a = true;
                else if (m == 't') get_t = true;
                else if (m == 'z') get_z = true;
                p++;
            }
            if (*p && isdigit((unsigned char)*p)) {
                int arg_idx = *p - '0';
                src = p + 1;
                char target_file[MAX_PATH] = {0};
                int m_argc = ctx->call_stack ? ctx->call_stack->argc : ctx->script_argc;
                char **m_argv = ctx->call_stack ? ctx->call_stack->argv : ctx->script_argv;
                if (arg_idx == 0) {
                    strncpy(target_file, ctx->script_path, sizeof(target_file) - 1);
                } else if (arg_idx <= m_argc && m_argv && m_argv[arg_idx - 1]) {
                    strncpy(target_file, m_argv[arg_idx - 1], sizeof(target_file) - 1);
                }

                char full[MAX_PATH] = {0};
                if (target_file[0]) {
                    DWORD flen = GetFullPathNameA(target_file, sizeof(full), full, NULL);
                    if (flen == 0 || flen >= sizeof(full)) full[0] = '\0';
                }

                if (get_z) {
                    WIN32_FILE_ATTRIBUTE_DATA fad;
                    if (GetFileAttributesExA(full, GetFileExInfoStandard, &fad)) {
                        char sz_buf[32];
                        unsigned long long sz = ((unsigned long long)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
                        snprintf(sz_buf, sizeof(sz_buf), "%llu", sz);
                        const char *h = sz_buf;
                        while (*h && dst < end) *dst++ = *h++;
                    }
                } else if (get_t) {
                    WIN32_FILE_ATTRIBUTE_DATA fad;
                    if (GetFileAttributesExA(full, GetFileExInfoStandard, &fad)) {
                        FILETIME ftLocal;
                        FileTimeToLocalFileTime(&fad.ftLastWriteTime, &ftLocal);
                        SYSTEMTIME st;
                        FileTimeToSystemTime(&ftLocal, &st);
                        char dt_buf[64];
                        snprintf(dt_buf, sizeof(dt_buf), "%02d/%02d/%04d %02d:%02d",
                                 st.wMonth, st.wDay, st.wYear, st.wHour, st.wMinute);
                        const char *h = dt_buf;
                        while (*h && dst < end) *dst++ = *h++;
                    }
                } else if (get_d && get_p) {
                    char *last_slash = strrchr(full, '\\');
                    if (last_slash) *(last_slash + 1) = '\0';
                    const char *h = full;
                    while (*h && dst < end) *dst++ = *h++;
                } else if (get_s) {
                    char short_buf[MAX_PATH];
                    if (GetShortPathNameA(full, short_buf, sizeof(short_buf))) {
                        const char *h = short_buf;
                        while (*h && dst < end) *dst++ = *h++;
                    } else {
                        const char *h = full;
                        while (*h && dst < end) *dst++ = *h++;
                    }
                } else if (get_a) {
                    DWORD dwAttr = GetFileAttributesA(full);
                    char attr_buf[16];
                    snprintf(attr_buf, sizeof(attr_buf), "%c%c%c%c%c%c%c%c%c",
                             (dwAttr != INVALID_FILE_ATTRIBUTES && (dwAttr & FILE_ATTRIBUTE_DIRECTORY)) ? 'd' : '-',
                             (dwAttr != INVALID_FILE_ATTRIBUTES && (dwAttr & FILE_ATTRIBUTE_READONLY)) ? 'r' : '-',
                             (dwAttr != INVALID_FILE_ATTRIBUTES && (dwAttr & FILE_ATTRIBUTE_ARCHIVE)) ? 'a' : '-',
                             (dwAttr != INVALID_FILE_ATTRIBUTES && (dwAttr & FILE_ATTRIBUTE_HIDDEN)) ? 'h' : '-',
                             (dwAttr != INVALID_FILE_ATTRIBUTES && (dwAttr & FILE_ATTRIBUTE_SYSTEM)) ? 's' : '-',
                             (dwAttr != INVALID_FILE_ATTRIBUTES && (dwAttr & FILE_ATTRIBUTE_COMPRESSED)) ? 'c' : '-',
                             (dwAttr != INVALID_FILE_ATTRIBUTES && (dwAttr & FILE_ATTRIBUTE_OFFLINE)) ? 'o' : '-',
                             (dwAttr != INVALID_FILE_ATTRIBUTES && (dwAttr & FILE_ATTRIBUTE_TEMPORARY)) ? 't' : '-',
                             (dwAttr != INVALID_FILE_ATTRIBUTES && (dwAttr & FILE_ATTRIBUTE_REPARSE_POINT)) ? 'l' : '-');
                    const char *h = attr_buf;
                    while (*h && dst < end) *dst++ = *h++;
                } else if (get_f) {
                    const char *h = full;
                    while (*h && dst < end) *dst++ = *h++;
                } else if (get_n && get_x) {
                    char *fname = strrchr(full, '\\');
                    fname = fname ? fname + 1 : full;
                    const char *h = fname;
                    while (*h && dst < end) *dst++ = *h++;
                } else if (get_n) {
                    char *fname = strrchr(full, '\\');
                    fname = fname ? fname + 1 : full;
                    char copy_name[MAX_PATH];
                    strncpy(copy_name, fname, sizeof(copy_name) - 1);
                    copy_name[sizeof(copy_name) - 1] = '\0';
                    char *dot = strrchr(copy_name, '.');
                    if (dot) *dot = '\0';
                    const char *h = copy_name;
                    while (*h && dst < end) *dst++ = *h++;
                } else if (get_x) {
                    char *dot = strrchr(full, '.');
                    if (dot) {
                        const char *h = dot;
                        while (*h && dst < end) *dst++ = *h++;
                    }
                } else {
                    const char *h = target_file;
                    if (*h == '"') {
                        h++;
                        while (*h && *h != '"' && dst < end) *dst++ = *h++;
                    } else {
                        while (*h && dst < end) *dst++ = *h++;
                    }
                }
                continue;
            }
        }

        /* Check %0 - %9 */
        if (*src == '%' && isdigit((unsigned char)*(src + 1))) {
            int arg_idx = *(src + 1) - '0';
            src += 2;
            if (arg_idx == 0) {
                const char *s = ctx->script_path;
                while (*s && dst < end) *dst++ = *s++;
            } else {
                int cur_argc = ctx->call_stack ? ctx->call_stack->argc : ctx->script_argc;
                char **cur_argv = ctx->call_stack ? ctx->call_stack->argv : ctx->script_argv;
                if (arg_idx <= cur_argc && cur_argv && cur_argv[arg_idx - 1]) {
                    const char *a = cur_argv[arg_idx - 1];
                    while (*a && dst < end) *dst++ = *a++;
                }
            }
            continue;
        }

        /* Check %* */
        if (*src == '%' && *(src + 1) == '*') {
            src += 2;
            int cur_argc = ctx->call_stack ? ctx->call_stack->argc : ctx->script_argc;
            char **cur_argv = ctx->call_stack ? ctx->call_stack->argv : ctx->script_argv;
            for (int i = 0; cur_argv && i < cur_argc; i++) {
                const char *a = cur_argv[i];
                while (*a && dst < end) *dst++ = *a++;
                if (i < cur_argc - 1 && dst < end) *dst++ = ' ';
            }
            continue;
        }

        /* Check %% escaped percent */
        if (*src == '%' && *(src + 1) == '%') {
            if (dst < end) *dst++ = '%';
            src += 2;
            continue;
        }

        /* Check %VAR% */
        if (*src == '%') {
            const char *closing = strchr(src + 1, '%');
            if (closing) {
                char var_name[128];
                size_t vlen = closing - (src + 1);
                if (vlen < sizeof(var_name)) {
                    strncpy(var_name, src + 1, vlen);
                    var_name[vlen] = '\0';
                    src = closing + 1;

                    char val_buf[NTZSH_MAX_INPUT] = {0};
                    batch_eval_var_expr(ctx ? ctx->shell : NULL, var_name, val_buf, sizeof(val_buf));
                    if (val_buf[0] != '\0') {
                        const char *v = val_buf;
                        while (*v && dst < end) *dst++ = *v++;
                    }
                    continue;
                }
            }
        }

        /* Check !VAR! (delayed expansion) */
        if (ctx->delayed_expansion && *src == '!') {
            const char *closing = strchr(src + 1, '!');
            if (closing) {
                char var_name[128];
                size_t vlen = closing - (src + 1);
                if (vlen < sizeof(var_name)) {
                    strncpy(var_name, src + 1, vlen);
                    var_name[vlen] = '\0';
                    src = closing + 1;

                    char val_buf[NTZSH_MAX_INPUT] = {0};
                    batch_eval_var_expr(ctx ? ctx->shell : NULL, var_name, val_buf, sizeof(val_buf));
                    if (val_buf[0] != '\0') {
                        const char *v = val_buf;
                        while (*v && dst < end) *dst++ = *v++;
                    }
                    continue;
                }
            }
        }

        if (dst < end) *dst++ = *src++;
        else src++;
    }

    *dst = '\0';
}

static void batch_scan_labels(BatchContext *ctx) {
    ctx->label_count = 0;
    for (int i = 0; i < ctx->line_count; i++) {
        char *l = ctx->lines[i];
        while (*l == ' ' || *l == '\t') l++;
        if (*l == ':' && *(l + 1) != ':') {
            char *name_start = l + 1;
            while (*name_start == ' ' || *name_start == '\t') name_start++;
            char label_name[64];
            size_t k = 0;
            while (*name_start && *name_start != ' ' && *name_start != '\t' && *name_start != '\r' && *name_start != '\n' && k < sizeof(label_name) - 1) {
                label_name[k++] = *name_start++;
            }
            label_name[k] = '\0';
            if (label_name[0] != '\0') {
                if (ctx->label_count == ctx->label_capacity) {
                    int new_cap = ctx->label_capacity ? ctx->label_capacity * 2 : 64;
                    BatchLabel *grown = (BatchLabel *)realloc(ctx->labels, (size_t)new_cap * sizeof(BatchLabel));
                    if (!grown) break;
                    ctx->labels = grown;
                    ctx->label_capacity = new_cap;
                }
                strncpy(ctx->labels[ctx->label_count].name, label_name, sizeof(ctx->labels[0].name) - 1);
                ctx->labels[ctx->label_count].name[sizeof(ctx->labels[0].name) - 1] = '\0';
                ctx->labels[ctx->label_count].line_index = i;
                ctx->label_count++;
            }
        }
    }
}

static int batch_find_label(BatchContext *ctx, const char *label) {
    if (!label) return -1;
    if (*label == ':') label++;
    for (int i = 0; i < ctx->label_count; i++) {
        if (_stricmp(ctx->labels[i].name, label) == 0) {
            return ctx->labels[i].line_index;
        }
    }
    return -1;
}

static void batch_push_env(BatchContext *ctx, const char *arg) {
    int depth = 0;
    for (BatchEnvFrame *it = ctx->env_stack; it; it = it->prev) {
        if (++depth >= 64) {
            fprintf(stderr, "ntzsh: setlocal recursion depth limit exceeded\n");
            return;
        }
    }
    BatchEnvFrame *frame = (BatchEnvFrame *)calloc(1, sizeof(BatchEnvFrame));
    if (!frame) return;
    frame->delayed_expansion = ctx->delayed_expansion;

    LPCH env = GetEnvironmentStringsA();
    if (env) {
        size_t total_len = 0;
        const char *p = env;
        while (*p) {
            size_t slen = strlen(p) + 1;
            total_len += slen;
            p += slen;
        }
        total_len++;
        frame->env_block = (char *)malloc(total_len);
        if (frame->env_block) memcpy(frame->env_block, env, total_len);
        FreeEnvironmentStringsA(env);
    }

    frame->prev = ctx->env_stack;
    ctx->env_stack = frame;

    if (arg) {
        if (strstr(arg, "EnableDelayedExpansion") != NULL) ctx->delayed_expansion = true;
        else if (strstr(arg, "DisableDelayedExpansion") != NULL) ctx->delayed_expansion = false;
    }
}

static void batch_pop_env(BatchContext *ctx) {
    if (!ctx || !ctx->env_stack) return;
    BatchEnvFrame *frame = ctx->env_stack;
    ctx->env_stack = frame->prev;
    ctx->delayed_expansion = frame->delayed_expansion;

    if (frame->env_block) {
        LPCH cur = GetEnvironmentStringsA();
        if (cur) {
            const char *p = cur;
            while (*p) {
                if (*p != '=') {
                    const char *eq = strchr(p, '=');
                    if (eq) {
                        char var[128];
                        size_t n = eq - p;
                        if (n < sizeof(var)) {
                            strncpy(var, p, n);
                            var[n] = '\0';
                            SetEnvironmentVariableA(var, NULL);
                        }
                    }
                }
                p += strlen(p) + 1;
            }
            FreeEnvironmentStringsA(cur);
        }
        const char *p = frame->env_block;
        while (*p) {
            if (*p != '=') {
                const char *eq = strchr(p, '=');
                if (eq) {
                    char var[128];
                    size_t n = eq - p;
                    if (n < sizeof(var)) {
                        strncpy(var, p, n);
                        var[n] = '\0';
                        SetEnvironmentVariableA(var, eq + 1);
                    }
                }
            }
            p += strlen(p) + 1;
        }
        free(frame->env_block);
    }
    free(frame);
}

static void batch_append_sh_quoted(char **dst_p, char *end, const char *val, char quote_ctx) {
    char *dst = *dst_p;
    const char *v = val ? val : "";
    if (quote_ctx == '\'') {
        while (*v && dst < end) {
            if (*v == '\'') {
                if (dst + 4 <= end) { memcpy(dst, "'\\''", 4); dst += 4; }
                else break;
            } else {
                *dst++ = *v;
            }
            v++;
        }
    } else if (quote_ctx == '"') {
        while (*v && dst < end) {
            if (*v == '"' || *v == '\\' || *v == '$' || *v == '`') {
                if (dst + 2 <= end) { *dst++ = '\\'; *dst++ = *v; }
                else break;
            } else {
                *dst++ = *v;
            }
            v++;
        }
    } else {
        if (dst < end) *dst++ = '\'';
        while (*v && dst < end) {
            if (*v == '\'') {
                if (dst + 4 <= end) { memcpy(dst, "'\\''", 4); dst += 4; }
                else break;
            } else {
                *dst++ = *v;
            }
            v++;
        }
        if (dst < end) *dst++ = '\'';
    }
    *dst_p = dst;
}

static void batch_subst_var(const char *cmd_template, char var_char, const char *val, char *out, size_t out_len, bool quote_for_sh) {
    const char *src = cmd_template;
    char *dst = out;
    char *end = out + out_len - 1;
    char vc_lower = (char)tolower((unsigned char)var_char);
    char quote_ctx = 0;

    while (*src && dst < end) {
        if (*src == '%' && *(src + 1) == '%') {
            if ((char)tolower((unsigned char)*(src + 2)) == vc_lower) {
                if (quote_for_sh) {
                    batch_append_sh_quoted(&dst, end, val, quote_ctx);
                } else {
                    const char *v = val;
                    while (*v && dst < end) {
                        if (*v != '\r' && *v != '\n') *dst++ = *v;
                        v++;
                    }
                }
                src += 3;
                continue;
            }
        }
        if (*src == '%' && (char)tolower((unsigned char)*(src + 1)) == vc_lower) {
            if (quote_for_sh) {
                batch_append_sh_quoted(&dst, end, val, quote_ctx);
            } else {
                const char *v = val;
                while (*v && dst < end) {
                    if (*v != '\r' && *v != '\n') *dst++ = *v;
                    v++;
                }
            }
            src += 2;
            continue;
        }
        if (*src == '\'' && quote_ctx != '"') {
            quote_ctx = (quote_ctx == '\'') ? 0 : '\'';
        } else if (*src == '"' && quote_ctx != '\'') {
            quote_ctx = (quote_ctx == '"') ? 0 : '"';
        }
        *dst++ = *src++;
    }
    *dst = '\0';
}

static void safe_append_line(char *buf, size_t max_sz, const char *line) {
    if (!buf || !line || max_sz <= 2) return;
    size_t cur = strlen(buf);
    if (cur + 2 >= max_sz) return;
    size_t avail = max_sz - cur - 2;
    strncat(buf, line, avail);
    strcat(buf, "\n");
}

static int batch_count_parens(const char *line);

static void batch_collect_do_block(BatchContext *ctx, const char *do_cmd, char *out_body, size_t max_body, bool *out_is_block) {
    out_body[0] = '\0';
    *out_is_block = false;
    while (*do_cmd == ' ' || *do_cmd == '\t') do_cmd++;
    if (*do_cmd == '(') {
        *out_is_block = true;
        do_cmd++;
        while (*do_cmd == ' ' || *do_cmd == '\t') do_cmd++;
        if (*do_cmd != '\0' && *do_cmd != ')') {
            safe_append_line(out_body, max_body, do_cmd);
        }
        int depth = 1;
        while (ctx->current_line < ctx->line_count && depth > 0) {
            char *ln = ctx->lines[ctx->current_line++];
            depth += batch_count_parens(ln);
            if (depth <= 0) {
                const char *trimmed = ln;
                while (*trimmed == ' ' || *trimmed == '\t') trimmed++;
                if (*trimmed != ')') {
                    char tmp[NTZSH_MAX_INPUT];
                    strncpy(tmp, ln, sizeof(tmp) - 1);
                    tmp[sizeof(tmp) - 1] = '\0';
                    char *rp = strrchr(tmp, ')');
                    if (rp) *rp = '\0';
                    if (tmp[0]) safe_append_line(out_body, max_body, tmp);
                }
                break;
            }
            safe_append_line(out_body, max_body, ln);
        }
    } else {
        strncpy(out_body, do_cmd, max_body - 1);
        out_body[max_body - 1] = '\0';
    }
}

static void batch_exec_for_cmd(Shell *self, BatchContext *ctx, const char *do_body, bool is_block, char var_char, const char *val, int *last_exit) {
    char *final_cmd = (char *)malloc(NTZSH_MAX_INPUT * 4);
    if (!final_cmd) {
        *last_exit = 1;
        return;
    }
    batch_subst_var(do_body, var_char, val, final_cmd, NTZSH_MAX_INPUT * 4, !is_block);
    if (is_block) {
        *last_exit = batch_engine_execute_string(self, final_cmd, ctx->script_path, ctx->script_argc, ctx->script_argv);
    } else {
        *last_exit = self->vptr->execute_line(self, final_cmd);
    }
    free(final_cmd);
}

static void batch_for_r_walk(Shell *self, BatchContext *ctx, const char *dir, const char *pattern, char var_char, const char *do_body, bool is_block, int *last_exit, int depth) {
    if (depth > 64) return;
    char search_path[MAX_PATH];
    int sn = snprintf(search_path, sizeof(search_path), "%s\\%s", dir, pattern);
    if (sn > 0 && sn < (int)sizeof(search_path)) {
        WIN32_FIND_DATAA fd;
        HANDLE hFind = FindFirstFileA(search_path, &fd);
        if (hFind != INVALID_HANDLE_VALUE) {
            do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                    char full_file[MAX_PATH];
                    int fn = snprintf(full_file, sizeof(full_file), "%s\\%s", dir, fd.cFileName);
                    if (fn > 0 && fn < (int)sizeof(full_file)) {
                        batch_exec_for_cmd(self, ctx, do_body, is_block, var_char, full_file, last_exit);
                    }
                }
            } while (FindNextFileA(hFind, &fd));
            FindClose(hFind);
        }
    }
    sn = snprintf(search_path, sizeof(search_path), "%s\\*.*", dir);
    if (sn <= 0 || sn >= (int)sizeof(search_path)) return;
    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(search_path, &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
                !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
                strcmp(fd.cFileName, ".") != 0 && strcmp(fd.cFileName, "..") != 0) {
                char sub_dir[MAX_PATH];
                int dn = snprintf(sub_dir, sizeof(sub_dir), "%s\\%s", dir, fd.cFileName);
                if (dn > 0 && dn < (int)sizeof(sub_dir)) {
                    batch_for_r_walk(self, ctx, sub_dir, pattern, var_char, do_body, is_block, last_exit, depth + 1);
                }
            }
        } while (FindNextFileA(hFind, &fd));
        FindClose(hFind);
    }
}

typedef struct BatchIfFrame {
    int close_line;
    int skip_to_line;
} BatchIfFrame;

static int batch_count_parens(const char *s) {
    int delta = 0;
    bool in_quotes = false;
    while (s && *s) {
        if (*s == '^' && *(s + 1)) {
            s += 2;
            continue;
        }
        if (*s == '"') {
            in_quotes = !in_quotes;
        } else if (!in_quotes) {
            if (*s == '(') delta++;
            else if (*s == ')') delta--;
        }
        s++;
    }
    return delta;
}

static bool batch_line_has_else_open(const char *line, const char **after_paren) {
    const char *p = line;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == ')') {
        p++;
        while (*p == ' ' || *p == '\t') p++;
    }
    if (_strnicmp(p, "else", 4) == 0 && (p[4] == ' ' || p[4] == '\t' || p[4] == '(')) {
        p += 4;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '(') {
            *after_paren = p + 1;
            return true;
        }
    }
    return false;
}

static int s_batch_depth = 0;

static int batch_engine_execute_string_inner(Shell *self, const char *content, const char *orig_path, int argc, char **argv);

int batch_engine_execute_string(Shell *self, const char *content, const char *orig_path, int argc, char **argv) {
    if (!self || !content) return 0;
    if (s_batch_depth >= 12) {
        fprintf(stderr, "ntzsh: batch block recursion depth limit exceeded\n");
        return 1;
    }
    s_batch_depth++;
    int rc = batch_engine_execute_string_inner(self, content, orig_path, argc, argv);
    s_batch_depth--;
    return rc;
}

static int batch_engine_execute_string_inner(Shell *self, const char *content, const char *orig_path, int argc, char **argv) {
    if (!self || !content) return 0;

    BatchContext ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.echo_on = true;
    ctx.shell = self;

    if (orig_path) {
        GetFullPathNameA(orig_path, sizeof(ctx.script_path), ctx.script_path, NULL);
        strncpy(ctx.script_dir, ctx.script_path, sizeof(ctx.script_dir) - 1);
        char *last = strrchr(ctx.script_dir, '\\');
        if (last) *(last + 1) = '\0';
    } else {
        GetCurrentDirectoryA(sizeof(ctx.script_path), ctx.script_path);
        strncpy(ctx.script_dir, ctx.script_path, sizeof(ctx.script_dir) - 1);
    }

    /* Split script into lines */
    int capacity = 512;
    ctx.lines = (char **)malloc(capacity * sizeof(char *));
    if (!ctx.lines) return 1;
    ctx.line_count = 0;

    if (argc > 0 && argv) {
        ctx.script_argv = (char **)calloc((size_t)argc + 1, sizeof(char *));
        if (!ctx.script_argv) {
            free(ctx.lines);
            return 1;
        }
        for (int a = 0; a < argc; a++) {
            ctx.script_argv[a] = argv[a] ? _strdup(argv[a]) : _strdup("");
            if (!ctx.script_argv[a]) {
                for (int j = 0; j < a; j++) free(ctx.script_argv[j]);
                free(ctx.script_argv);
                free(ctx.lines);
                return 1;
            }
        }
        ctx.script_argc = argc;
    } else {
        ctx.script_argc = 0;
        ctx.script_argv = NULL;
    }

    const char *p = content;
    bool split_ok = true;
    while (*p) {
        const char *line_start = p;
        while (*p && *p != '\n' && *p != '\r') p++;
        size_t line_len = (size_t)(p - line_start);
        if (*p == '\r' && *(p + 1) == '\n') p += 2;
        else if (*p == '\n' || *p == '\r') p++;

        if (ctx.line_count >= capacity) {
            size_t new_cap = capacity * 2;
            char **new_lines = (char **)realloc(ctx.lines, new_cap * sizeof(char *));
            if (!new_lines) {
                split_ok = false;
                break;
            }
            ctx.lines = new_lines;
            capacity = new_cap;
        }
        char *dup = (char *)malloc(line_len + 1);
        if (!dup) {
            split_ok = false;
            break;
        }
        memcpy(dup, line_start, line_len);
        dup[line_len] = '\0';

        if (ctx.line_count > 0) {
            char *prev = ctx.lines[ctx.line_count - 1];
            size_t plen = strlen(prev);
            size_t carets = 0;
            while (carets < plen && prev[plen - 1 - carets] == '^') carets++;
            if ((carets % 2) == 1) {
                prev[plen - 1] = '\0';
                char *joined = (char *)realloc(prev, plen + line_len);
                if (!joined) {
                    free(dup);
                    split_ok = false;
                    break;
                }
                strcat(joined, dup);
                free(dup);
                ctx.lines[ctx.line_count - 1] = joined;
                continue;
            }
        }
        ctx.lines[ctx.line_count++] = dup;
    }
    if (!split_ok) {
        fprintf(stderr, "batch: out of memory while reading script\n");
        for (int i = 0; i < ctx.line_count; i++) free(ctx.lines[i]);
        free(ctx.lines);
        if (ctx.script_argv) {
            for (int a = 0; a < ctx.script_argc; a++) free(ctx.script_argv[a]);
            free(ctx.script_argv);
        }
        return 1;
    }

    batch_scan_labels(&ctx);

    int last_exit = 0;
    ctx.current_line = 0;
    BatchIfFrame if_frames[64];
    int if_top = 0;

    while (ctx.current_line < ctx.line_count && self->running) {
        if (if_top > 0 && ctx.current_line == if_frames[if_top - 1].close_line) {
            ctx.current_line = if_frames[if_top - 1].skip_to_line;
            if_top--;
            continue;
        }
        char *raw = ctx.lines[ctx.current_line];
        ctx.current_line++;

        while (*raw == ' ' || *raw == '\t') raw++;
        if (*raw == '\0' || *raw == ':' || (raw[0] == 'r' && raw[1] == 'e' && raw[2] == 'm' && (raw[3] == ' ' || raw[3] == '\0'))) {
            continue;
        }

        bool suppress_echo = false;
        if (*raw == '@') {
            suppress_echo = true;
            raw++;
            while (*raw == ' ' || *raw == '\t') raw++;
        }

        char expanded[NTZSH_MAX_INPUT];
        if (strlen(raw) >= sizeof(expanded)) {
            fprintf(stderr, "batch: line %d exceeds the supported %d-byte limit\n",
                    ctx.current_line, NTZSH_MAX_INPUT - 1);
            last_exit = 1;
            continue;
        }
        batch_expand_variables(&ctx, raw, expanded, sizeof(expanded));

        if (ctx.echo_on && !suppress_echo) {
            char cur[MAX_PATH] = {0};
            DWORD cn = GetCurrentDirectoryA(sizeof(cur), cur);
            if (cn == 0 || cn >= sizeof(cur)) strcpy(cur, ".");
            printf("%s>%s\n", cur, expanded);
            fflush(stdout);
        }

        /* Check batch-specific keywords */
        if (_strnicmp(expanded, "echo off", 8) == 0 && (expanded[8] == '\0' || expanded[8] == ' ' || expanded[8] == '\t')) {
            ctx.echo_on = false;
            continue;
        }
        if (_strnicmp(expanded, "echo on", 7) == 0 && (expanded[7] == '\0' || expanded[7] == ' ' || expanded[7] == '\t')) {
            ctx.echo_on = true;
            continue;
        }
        if (_strnicmp(expanded, "echo.", 5) == 0 || _strnicmp(expanded, "echo/", 5) == 0) {
            printf("%s\n", expanded + 5);
            fflush(stdout);
            continue;
        }
        if (_strnicmp(expanded, "setlocal", 8) == 0 && (expanded[8] == '\0' || expanded[8] == ' ' || expanded[8] == '\t')) {
            batch_push_env(&ctx, expanded + 8);
            continue;
        }
        if (_strnicmp(expanded, "endlocal", 8) == 0 && (expanded[8] == '\0' || expanded[8] == ' ' || expanded[8] == '\t')) {
            batch_pop_env(&ctx);
            continue;
        }
        if (_strnicmp(expanded, "shift", 5) == 0 && (expanded[5] == ' ' || expanded[5] == '/' || expanded[5] == '\0')) {
            int start_idx = 0;
            const char *sp = expanded + 5;
            while (*sp == ' ' || *sp == '\t') sp++;
            if (*sp == '/') {
                sp++;
                if (isdigit((unsigned char)*sp)) {
                    start_idx = *sp - '0';
                }
            }

            int *p_argc = ctx.call_stack ? &ctx.call_stack->argc : &ctx.script_argc;
            char ***p_argv = ctx.call_stack ? &ctx.call_stack->argv : &ctx.script_argv;

            if (start_idx == 0) {
                if (*p_argc > 0 && *p_argv && (*p_argv)[0]) {
                    strncpy(ctx.script_path, (*p_argv)[0], sizeof(ctx.script_path) - 1);
                    ctx.script_path[sizeof(ctx.script_path) - 1] = '\0';
                    free((*p_argv)[0]);
                    for (int s = 0; s < *p_argc - 1; s++) {
                        (*p_argv)[s] = (*p_argv)[s + 1];
                    }
                    (*p_argv)[*p_argc - 1] = NULL;
                    (*p_argc)--;
                }
            } else if (start_idx > 0 && start_idx <= *p_argc) {
                int shift_pos = start_idx - 1;
                if (*p_argv && (*p_argv)[shift_pos]) {
                    free((*p_argv)[shift_pos]);
                    for (int s = shift_pos; s < *p_argc - 1; s++) {
                        (*p_argv)[s] = (*p_argv)[s + 1];
                    }
                    (*p_argv)[*p_argc - 1] = NULL;
                    (*p_argc)--;
                }
            }
            continue;
        }
        if (_strnicmp(expanded, "exit ", 5) == 0 || _stricmp(expanded, "exit") == 0) {
            const char *p = expanded + 4;
            while (*p == ' ' || *p == '\t') p++;
            bool exit_b = false;
            if (_strnicmp(p, "/b", 2) == 0) {
                exit_b = true;
                p += 2;
                while (*p == ' ' || *p == '\t') p++;
            }
            int code = p[0] ? atoi(p) : 0;
            self->exit_code = code;
            self->last_exit_code = code;
            char code_str[16];
            snprintf(code_str, sizeof(code_str), "%d", code);
            SetEnvironmentVariableA("ERRORLEVEL", code_str);

            if (exit_b) {
                if_top = 0;
                if (ctx.call_stack) {
                    BatchCallFrame *cf = ctx.call_stack;
                    ctx.current_line = cf->return_line_index;
                    ctx.call_stack = cf->prev;
                    for (int a = 0; a < cf->argc; a++) free(cf->argv[a]);
                    if (cf->argv) free(cf->argv);
                    free(cf);
                    continue;
                } else {
                    /* Exit current script but not whole shell */
                    last_exit = code;
                    break;
                }
            } else {
                last_exit = code;
                break;
            }
        }
        if (_strnicmp(expanded, "goto ", 5) == 0) {
            const char *target = expanded + 5;
            while (*target == ' ' || *target == '\t') target++;
            if_top = 0;
            if (_stricmp(target, ":eof") == 0) {
                if (ctx.call_stack) {
                    BatchCallFrame *cf = ctx.call_stack;
                    ctx.current_line = cf->return_line_index;
                    ctx.call_stack = cf->prev;
                    for (int a = 0; a < cf->argc; a++) free(cf->argv[a]);
                    if (cf->argv) free(cf->argv);
                    free(cf);
                    continue;
                } else {
                    break;
                }
            }
            int l_idx = batch_find_label(&ctx, target);
            if (l_idx >= 0) {
                ctx.current_line = l_idx + 1;
            } else {
                printf("The system cannot find the batch label specified - %s\n", target);
            }
            continue;
        }
        if (_strnicmp(expanded, "call :", 6) == 0) {
            int call_depth = 0;
            for (BatchCallFrame *chk = ctx.call_stack; chk; chk = chk->prev) call_depth++;
            if (call_depth >= 256) {
                printf("****** BATCH RECURSION LIMIT EXCEEDED ******\n");
                break;
            }

            const char *target = expanded + 6;
            char target_label[64];
            size_t k = 0;
            while (*target && *target != ' ' && *target != '\t' && k < sizeof(target_label) - 1) {
                target_label[k++] = *target++;
            }
            target_label[k] = '\0';
            int l_idx = batch_find_label(&ctx, target_label);
            if (l_idx >= 0) {
                BatchCallFrame *cf = (BatchCallFrame *)malloc(sizeof(BatchCallFrame));
                if (cf) {
                    if (!batch_parse_call_args(target, &cf->argc, &cf->argv)) {
                        fprintf(stderr, "batch: invalid or overlong call arguments\n");
                        free(cf);
                        last_exit = 1;
                        continue;
                    }
                    cf->return_line_index = ctx.current_line;
                    cf->prev = ctx.call_stack;
                    ctx.call_stack = cf;
                    ctx.current_line = l_idx + 1;
                }
            }
            continue;
        }

        /* Batch IF command handling */
        if (_strnicmp(expanded, "if ", 3) == 0) {
            const char *then_part = NULL;
            const char *else_part = NULL;
            bool cond = batch_eval_if_condition(self, expanded, &then_part, &else_part);

            if (then_part && *then_part == '(') {
                const char *tp = then_part + 1;
                while (*tp == ' ' || *tp == '\t') tp++;

                int depth = 1 + batch_count_parens(tp);
                int then_close = ctx.current_line - 1;
                int scan = ctx.current_line;
                while (scan < ctx.line_count && depth > 0) {
                    depth += batch_count_parens(ctx.lines[scan]);
                    if (depth <= 0) {
                        then_close = scan;
                        break;
                    }
                    scan++;
                }
                if (depth > 0) then_close = ctx.line_count - 1;

                bool has_else = false;
                int else_start = -1;
                int else_close = -1;
                const char *else_inline = NULL;
                int after_all = then_close + 1;

                if (then_close >= 0 && then_close < ctx.line_count &&
                    batch_line_has_else_open(ctx.lines[then_close], &else_inline)) {
                    has_else = true;
                    else_start = then_close + 1;
                } else if (then_close + 1 < ctx.line_count &&
                           batch_line_has_else_open(ctx.lines[then_close + 1], &else_inline)) {
                    has_else = true;
                    then_close = then_close + 1;
                    else_start = then_close + 1;
                }

                if (has_else) {
                    int edepth = 1 + batch_count_parens(else_inline);
                    else_close = else_start - 1;
                    int escan = else_start;
                    while (escan < ctx.line_count && edepth > 0) {
                        edepth += batch_count_parens(ctx.lines[escan]);
                        if (edepth <= 0) {
                            else_close = escan;
                            break;
                        }
                        escan++;
                    }
                    if (edepth > 0) else_close = ctx.line_count - 1;
                    after_all = else_close + 1;
                }

                if (cond) {
                    if (then_close >= ctx.current_line && if_top < 64) {
                        if_frames[if_top].close_line = then_close;
                        if_frames[if_top].skip_to_line = after_all;
                        if_top++;
                    } else if (has_else) {
                        ctx.current_line = after_all;
                    }
                    if (*tp != '\0' && *tp != ')') {
                        char inline_cmd[NTZSH_MAX_INPUT];
                        strncpy(inline_cmd, tp, sizeof(inline_cmd) - 1);
                        inline_cmd[sizeof(inline_cmd) - 1] = '\0';
                        size_t ilen = strlen(inline_cmd);
                        if (then_close == ctx.current_line - 1 && ilen > 0 && inline_cmd[ilen - 1] == ')') {
                            inline_cmd[ilen - 1] = '\0';
                        }
                        last_exit = self->vptr->execute_line(self, inline_cmd);
                    }
                } else {
                    if (has_else) {
                        ctx.current_line = else_start;
                        if (else_close >= else_start && if_top < 64) {
                            if_frames[if_top].close_line = else_close;
                            if_frames[if_top].skip_to_line = after_all;
                            if_top++;
                        }
                        if (else_inline && *else_inline != '\0' && *else_inline != ')') {
                            char inline_cmd[NTZSH_MAX_INPUT];
                            strncpy(inline_cmd, else_inline, sizeof(inline_cmd) - 1);
                            inline_cmd[sizeof(inline_cmd) - 1] = '\0';
                            size_t ilen = strlen(inline_cmd);
                            if (else_close == else_start - 1 && ilen > 0 && inline_cmd[ilen - 1] == ')') {
                                inline_cmd[ilen - 1] = '\0';
                            }
                            last_exit = self->vptr->execute_line(self, inline_cmd);
                        }
                    } else {
                        ctx.current_line = after_all;
                    }
                }
            } else {
                if (cond && then_part) {
                    char cmd_run[NTZSH_MAX_INPUT];
                    strncpy(cmd_run, then_part, sizeof(cmd_run) - 1);
                    cmd_run[sizeof(cmd_run) - 1] = '\0';
                    char *el_pos = strstr(cmd_run, " else ");
                    if (el_pos) *el_pos = '\0';
                    last_exit = self->vptr->execute_line(self, cmd_run);
                } else if (!cond && else_part) {
                    last_exit = self->vptr->execute_line(self, else_part);
                }
            }
            continue;
        }

        /* Batch FOR /F command handling */
        if (_strnicmp(expanded, "for /f", 6) == 0) {
            const char *fp = expanded + 6;
            while (*fp == ' ' || *fp == '\t') fp++;
            char options[256] = {0};
            if (*fp == '"') {
                fp++;
                size_t oi = 0;
                while (*fp && *fp != '"' && oi < sizeof(options) - 1) options[oi++] = *fp++;
                if (*fp == '"') fp++;
                while (*fp == ' ' || *fp == '\t') fp++;
            }
            if (*fp == '%') fp++;
            if (*fp == '%') fp++;
            if (!*fp) { last_exit = 1; continue; }
            char var_char = *fp++;
            while (*fp == ' ' || *fp == '\t') fp++;
            if (_strnicmp(fp, "in", 2) == 0) fp += 2;
            while (*fp == ' ' || *fp == '\t' || *fp == '(') fp++;

            char target_set[MAX_PATH * 2] = {0};
            size_t si = 0;
            while (*fp && *fp != ')' && si < sizeof(target_set) - 1) target_set[si++] = *fp++;
            if (*fp == ')') fp++;
            while (*fp == ' ' || *fp == '\t') fp++;
            if (_strnicmp(fp, "do", 2) == 0) fp += 2;
            while (*fp == ' ' || *fp == '\t') fp++;
            const char *do_cmd = fp;

            char delims[64] = " \t";
            char tokens[64] = "1";
            int skip_lines = 0;
            char eol_char = ';';

            if (options[0] != '\0') {
                char *d_ptr = strstr(options, "delims=");
                if (d_ptr) {
                    d_ptr += 7;
                    size_t di = 0;
                    while (*d_ptr && *d_ptr != '"' && _strnicmp(d_ptr, "tokens=", 7) != 0 && di < sizeof(delims) - 1) {
                        delims[di++] = *d_ptr++;
                    }
                    delims[di] = '\0';
                }
                char *t_ptr = strstr(options, "tokens=");
                if (t_ptr) {
                    t_ptr += 7;
                    size_t ti = 0;
                    while (*t_ptr && *t_ptr != ' ' && *t_ptr != '"' && ti < sizeof(tokens) - 1) tokens[ti++] = *t_ptr++;
                    tokens[ti] = '\0';
                }
                char *s_ptr = strstr(options, "skip=");
                if (s_ptr) skip_lines = atoi(s_ptr + 5);
                char *e_ptr = strstr(options, "eol=");
                if (e_ptr) eol_char = e_ptr[4];
            }

            bool is_cmd = (target_set[0] == '\'');
            bool is_str = (target_set[0] == '"');
            FILE *pipe_fp = NULL;
            char cmd_tmp[MAX_PATH] = {0};
            char *line_buf = (char *)malloc(NTZSH_MAX_INPUT);

            if (is_cmd) {
                char cmd_clean[MAX_PATH * 2];
                strncpy(cmd_clean, target_set + 1, sizeof(cmd_clean) - 1);
                cmd_clean[sizeof(cmd_clean) - 1] = '\0';
                char *endq = strrchr(cmd_clean, '\''); if (endq) *endq = '\0';
                char tdir[MAX_PATH] = {0};
                DWORD tdl = GetTempPathA(sizeof(tdir), tdir);
                if (tdl > 0 && tdl < sizeof(tdir) && GetTempFileNameA(tdir, "bzf", 0, cmd_tmp) != 0) {
                    FILE *cfp = fopen(cmd_tmp, "wb");
                    if (cfp) {
                        fflush(stdout);
                        int saved_out = _dup(_fileno(stdout));
                        if (saved_out >= 0) {
                            _dup2(_fileno(cfp), _fileno(stdout));
                            fclose(cfp);
                            self->vptr->execute_line(self, cmd_clean);
                            fflush(stdout);
                            _dup2(saved_out, _fileno(stdout));
                            _close(saved_out);
                        } else {
                            fclose(cfp);
                        }
                        pipe_fp = fopen(cmd_tmp, "r");
                    }
                }
            } else if (!is_str) {
                char path_clean[MAX_PATH];
                path_to_win32(target_set, path_clean, sizeof(path_clean));
                pipe_fp = fopen(path_clean, "r");
            }

            int line_num = 0;
            while (line_buf) {
                if (is_str) {
                    if (line_num > 0) break;
                    char clean_str[NTZSH_MAX_INPUT] = {0};
                    strncpy(clean_str, target_set + 1, sizeof(clean_str) - 1);
                    char *endq = strrchr(clean_str, '"'); if (endq) *endq = '\0';
                    strncpy(line_buf, clean_str, NTZSH_MAX_INPUT - 1);
                } else if (pipe_fp) {
                    if (!fgets(line_buf, NTZSH_MAX_INPUT, pipe_fp)) break;
                } else {
                    break;
                }
                line_num++;
                if (line_num <= skip_lines) continue;

                char *nl = strchr(line_buf, '\n'); if (nl) *nl = '\0';
                char *cr = strchr(line_buf, '\r'); if (cr) *cr = '\0';
                if (line_buf[0] == eol_char || line_buf[0] == '\0') continue;

                int req_idx[10];
                int req_cnt = 0;
                bool has_star = false;
                const char *tp_spec = tokens;
                while (*tp_spec && req_cnt < 10) {
                    if (*tp_spec == '*') {
                        has_star = true;
                        tp_spec++;
                    } else if (isdigit((unsigned char)*tp_spec)) {
                        int a = (int)strtol(tp_spec, (char **)&tp_spec, 10);
                        if (*tp_spec == '-' && isdigit((unsigned char)*(tp_spec + 1))) {
                            tp_spec++;
                            int b = (int)strtol(tp_spec, (char **)&tp_spec, 10);
                            for (int k = a; k <= b && req_cnt < 10; k++) req_idx[req_cnt++] = k;
                        } else {
                            req_idx[req_cnt++] = a;
                        }
                    } else {
                        tp_spec++;
                    }
                }
                if (req_cnt == 0 && !has_star) {
                    req_idx[req_cnt++] = 1;
                }

                char *tok_ptrs[10] = {0};
                int tok_cnt = 0;
                char *raw_tokens[64] = {0};
                int raw_cnt = 0;
                char *lp = line_buf;
                int max_num_tok = 0;
                for (int r = 0; r < req_cnt; r++) {
                    if (req_idx[r] > max_num_tok) max_num_tok = req_idx[r];
                }

                while (*lp && raw_cnt < 64) {
                    while (*lp && strchr(delims, *lp) != NULL) lp++;
                    if (!*lp) break;
                    if (has_star && raw_cnt == max_num_tok) {
                        raw_tokens[raw_cnt++] = lp;
                        break;
                    }
                    raw_tokens[raw_cnt++] = lp;
                    while (*lp && strchr(delims, *lp) == NULL) lp++;
                    if (*lp) *lp++ = '\0';
                }

                for (int r = 0; r < req_cnt && tok_cnt < 10; r++) {
                    int idx1 = req_idx[r] - 1;
                    tok_ptrs[tok_cnt++] = (idx1 >= 0 && idx1 < raw_cnt) ? raw_tokens[idx1] : "";
                }
                if (has_star && tok_cnt < 10) {
                    tok_ptrs[tok_cnt++] = (max_num_tok < raw_cnt) ? raw_tokens[max_num_tok] : "";
                }

                char *final_cmd = (char *)calloc(1, NTZSH_MAX_INPUT * 2);
                if (!final_cmd) break;
                const char *cp = do_cmd;
                char *cdst = final_cmd;
                char *cend = final_cmd + (NTZSH_MAX_INPUT * 2) - 1;
                char quote_ctx = 0;

                while (*cp && cdst < cend) {
                    if (*cp == '%' && (*(cp + 1) == '%' || isalpha((unsigned char)*(cp + 1)))) {
                        const char *chk = cp;
                        if (*chk == '%') chk++;
                        if (*chk == '%') chk++;
                        int offset = tolower((unsigned char)*chk) - tolower((unsigned char)var_char);
                        if (offset >= 0 && offset < tok_cnt && tok_ptrs[offset]) {
                            batch_append_sh_quoted(&cdst, cend, tok_ptrs[offset], quote_ctx);
                            cp = chk + 1;
                            continue;
                        }
                    }
                    if (*cp == '\'' && quote_ctx != '"') {
                        quote_ctx = (quote_ctx == '\'') ? 0 : '\'';
                    } else if (*cp == '"' && quote_ctx != '\'') {
                        quote_ctx = (quote_ctx == '"') ? 0 : '"';
                    }
                    *cdst++ = *cp++;
                }
                *cdst = '\0';

                last_exit = self->vptr->execute_line(self, final_cmd);
                free(final_cmd);
            }

            if (pipe_fp) fclose(pipe_fp);
            if (cmd_tmp[0]) DeleteFileA(cmd_tmp);
            if (line_buf) free(line_buf);
            continue;
        }

        /* Batch FOR /L numeric step loop */
        if (_strnicmp(expanded, "for /l", 6) == 0) {
            const char *fp = expanded + 6;
            while (*fp == ' ' || *fp == '\t') fp++;
            if (*fp == '%') fp++;
            if (*fp == '%') fp++;
            if (!*fp) { last_exit = 1; continue; }
            char var_char = *fp++;
            while (*fp == ' ' || *fp == '\t') fp++;
            if (_strnicmp(fp, "in", 2) == 0) fp += 2;
            while (*fp == ' ' || *fp == '\t' || *fp == '(') fp++;
            char range_str[128] = {0};
            size_t ri = 0;
            while (*fp && *fp != ')' && ri < sizeof(range_str) - 1) range_str[ri++] = *fp++;
            if (*fp == ')') fp++;
            while (*fp == ' ' || *fp == '\t') fp++;
            if (_strnicmp(fp, "do", 2) == 0) fp += 2;
            while (*fp == ' ' || *fp == '\t') fp++;

            char *do_body = (char *)malloc(NTZSH_MAX_INPUT * 4);
            if (!do_body) { last_exit = 1; continue; }
            bool is_block = false;
            batch_collect_do_block(&ctx, fp, do_body, NTZSH_MAX_INPUT * 4, &is_block);

            long long start = 0, step = 1, end_val = 0;
            char *r_sp = NULL;
            char *tok1 = strtok_s(range_str, " ,\t", &r_sp);
            char *tok2 = strtok_s(NULL, " ,\t", &r_sp);
            char *tok3 = strtok_s(NULL, " ,\t", &r_sp);
            if (tok1) start = _strtoi64(tok1, NULL, 10);
            if (tok2) step = _strtoi64(tok2, NULL, 10);
            if (tok3) end_val = _strtoi64(tok3, NULL, 10);

            if (step != 0) {
                for (long long cur = start; (step > 0 ? (cur <= end_val) : (cur >= end_val)) && self->running; ) {
                    char val_str[32];
                    snprintf(val_str, sizeof(val_str), "%lld", cur);
                    batch_exec_for_cmd(self, &ctx, do_body, is_block, var_char, val_str, &last_exit);
                    if ((step > 0 && cur > LLONG_MAX - step) || (step < 0 && cur < LLONG_MIN - step)) break;
                    cur += step;
                }
            }
            free(do_body);
            continue;
        }

        /* Batch FOR /R recursive directory search */
        if (_strnicmp(expanded, "for /r", 6) == 0) {
            const char *fp = expanded + 6;
            while (*fp == ' ' || *fp == '\t') fp++;
            char root_dir[MAX_PATH] = ".";
            if (*fp != '%') {
                size_t rdi = 0;
                while (*fp && *fp != ' ' && *fp != '\t' && *fp != '%' && rdi < sizeof(root_dir) - 1) {
                    root_dir[rdi++] = *fp++;
                }
                root_dir[rdi] = '\0';
                while (*fp == ' ' || *fp == '\t') fp++;
            }
            if (*fp == '%') fp++;
            if (*fp == '%') fp++;
            if (!*fp) { last_exit = 1; continue; }
            char var_char = *fp++;
            while (*fp == ' ' || *fp == '\t') fp++;
            if (_strnicmp(fp, "in", 2) == 0) fp += 2;
            while (*fp == ' ' || *fp == '\t' || *fp == '(') fp++;
            char target_set[NTZSH_MAX_INPUT] = {0};
            size_t si = 0;
            while (*fp && *fp != ')' && si < sizeof(target_set) - 1) target_set[si++] = *fp++;
            if (*fp == ')') fp++;
            while (*fp == ' ' || *fp == '\t') fp++;
            if (_strnicmp(fp, "do", 2) == 0) fp += 2;
            while (*fp == ' ' || *fp == '\t') fp++;

            char *do_body = (char *)malloc(NTZSH_MAX_INPUT * 4);
            if (!do_body) { last_exit = 1; continue; }
            bool is_block = false;
            batch_collect_do_block(&ctx, fp, do_body, NTZSH_MAX_INPUT * 4, &is_block);

            char *p_sp = NULL;
            char *pat = strtok_s(target_set, " \t", &p_sp);
            while (pat && self->running) {
                batch_for_r_walk(self, &ctx, root_dir, pat, var_char, do_body, is_block, &last_exit, 0);
                pat = strtok_s(NULL, " \t", &p_sp);
            }
            free(do_body);
            continue;
        }

        /* Batch FOR /D directory loop */
        if (_strnicmp(expanded, "for /d", 6) == 0) {
            const char *fp = expanded + 6;
            while (*fp == ' ' || *fp == '\t') fp++;
            if (*fp == '%') fp++;
            if (*fp == '%') fp++;
            if (!*fp) { last_exit = 1; continue; }
            char var_char = *fp++;
            while (*fp == ' ' || *fp == '\t') fp++;
            if (_strnicmp(fp, "in", 2) == 0) fp += 2;
            while (*fp == ' ' || *fp == '\t' || *fp == '(') fp++;
            char target_set[NTZSH_MAX_INPUT] = {0};
            size_t si = 0;
            while (*fp && *fp != ')' && si < sizeof(target_set) - 1) target_set[si++] = *fp++;
            if (*fp == ')') fp++;
            while (*fp == ' ' || *fp == '\t') fp++;
            if (_strnicmp(fp, "do", 2) == 0) fp += 2;
            while (*fp == ' ' || *fp == '\t') fp++;

            char *do_body = (char *)malloc(NTZSH_MAX_INPUT * 4);
            if (!do_body) { last_exit = 1; continue; }
            bool is_block = false;
            batch_collect_do_block(&ctx, fp, do_body, NTZSH_MAX_INPUT * 4, &is_block);

            char *i_sp = NULL;
            char *item = strtok_s(target_set, " \t", &i_sp);
            while (item && self->running) {
                if (strchr(item, '*') || strchr(item, '?')) {
                    WIN32_FIND_DATAA fd;
                    HANDLE hFind = FindFirstFileA(item, &fd);
                    if (hFind != INVALID_HANDLE_VALUE) {
                        do {
                            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
                                strcmp(fd.cFileName, ".") != 0 && strcmp(fd.cFileName, "..") != 0) {
                                batch_exec_for_cmd(self, &ctx, do_body, is_block, var_char, fd.cFileName, &last_exit);
                            }
                        } while (FindNextFileA(hFind, &fd) && self->running);
                        FindClose(hFind);
                    }
                } else {
                    batch_exec_for_cmd(self, &ctx, do_body, is_block, var_char, item, &last_exit);
                }
                item = strtok_s(NULL, " \t", &i_sp);
            }
            free(do_body);
            continue;
        }

        /* Standard Batch FOR loop */
        if (_strnicmp(expanded, "for ", 4) == 0 && _strnicmp(expanded, "for /", 5) != 0) {
            const char *fp = expanded + 4;
            while (*fp == ' ' || *fp == '\t') fp++;
            if (*fp == '%') fp++;
            if (*fp == '%') fp++;
            if (!*fp) { last_exit = 1; continue; }
            char var_char = *fp++;
            while (*fp == ' ' || *fp == '\t') fp++;
            if (_strnicmp(fp, "in", 2) == 0) fp += 2;
            while (*fp == ' ' || *fp == '\t' || *fp == '(') fp++;
            char target_set[NTZSH_MAX_INPUT] = {0};
            size_t si = 0;
            while (*fp && *fp != ')' && si < sizeof(target_set) - 1) target_set[si++] = *fp++;
            if (*fp == ')') fp++;
            while (*fp == ' ' || *fp == '\t') fp++;
            if (_strnicmp(fp, "do", 2) == 0) fp += 2;
            while (*fp == ' ' || *fp == '\t') fp++;

            char *do_body = (char *)malloc(NTZSH_MAX_INPUT * 4);
            if (!do_body) { last_exit = 1; continue; }
            bool is_block = false;
            batch_collect_do_block(&ctx, fp, do_body, NTZSH_MAX_INPUT * 4, &is_block);

            char *i_sp = NULL;
            char *item = strtok_s(target_set, " \t", &i_sp);
            while (item && self->running) {
                if (strchr(item, '*') || strchr(item, '?')) {
                    WIN32_FIND_DATAA fd;
                    HANDLE hFind = FindFirstFileA(item, &fd);
                    if (hFind != INVALID_HANDLE_VALUE) {
                        do {
                            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                                batch_exec_for_cmd(self, &ctx, do_body, is_block, var_char, fd.cFileName, &last_exit);
                            }
                        } while (FindNextFileA(hFind, &fd) && self->running);
                        FindClose(hFind);
                    }
                } else {
                    batch_exec_for_cmd(self, &ctx, do_body, is_block, var_char, item, &last_exit);
                }
                item = strtok_s(NULL, " \t", &i_sp);
            }
            free(do_body);
            continue;
        }

        /* Check parenthesized block grouping: ( ... ) [> output.txt] */
        if (expanded[0] == '(') {
            char *block_body = (char *)calloc(1, NTZSH_MAX_INPUT * 4);
            if (!block_body) { last_exit = 1; continue; }
            char redir_part[NTZSH_MAX_INPUT] = {0};
            const char *inside = expanded + 1;
            while (*inside == ' ' || *inside == '\t') inside++;

            char *close_paren = strrchr(inside, ')');
            if (close_paren) {
                size_t in_len = close_paren - inside;
                if (in_len < NTZSH_MAX_INPUT * 4) {
                    strncpy(block_body, inside, in_len);
                    block_body[in_len] = '\0';
                }
                const char *rp = close_paren + 1;
                while (*rp == ' ' || *rp == '\t') rp++;
                if (*rp) strncpy(redir_part, rp, sizeof(redir_part) - 1);
            } else {
                if (*inside) {
                    safe_append_line(block_body, NTZSH_MAX_INPUT * 4, inside);
                }
                while (ctx.current_line < ctx.line_count) {
                    char ln_buf[NTZSH_MAX_INPUT];
                    strncpy(ln_buf, ctx.lines[ctx.current_line++], sizeof(ln_buf) - 1);
                    ln_buf[sizeof(ln_buf) - 1] = '\0';
                    char *ln = ln_buf;
                    while (*ln == ' ' || *ln == '\t') ln++;
                    char *cp = strrchr(ln, ')');
                    if (cp) {
                        *cp = '\0';
                        if (*ln) {
                            safe_append_line(block_body, NTZSH_MAX_INPUT * 4, ln);
                        }
                        const char *rp = cp + 1;
                        while (*rp == ' ' || *rp == '\t') rp++;
                        if (*rp) {
                            strncpy(redir_part, rp, sizeof(redir_part) - 1);
                            redir_part[sizeof(redir_part) - 1] = '\0';
                        }
                        break;
                    } else {
                        safe_append_line(block_body, NTZSH_MAX_INPUT * 4, ln);
                    }
                }
            }

            int saved_stdout = -1;
            if (redir_part[0] == '>') {
                bool append = (redir_part[1] == '>');
                const char *out_file = redir_part + (append ? 2 : 1);
                while (*out_file == ' ' || *out_file == '\t') out_file++;
                char win_path[MAX_PATH];
                path_to_win32(out_file, win_path, sizeof(win_path));
                FILE *out_fp = fopen(win_path, append ? "a" : "w");
                if (out_fp) {
                    fflush(stdout);
                    saved_stdout = _dup(_fileno(stdout));
                    if (saved_stdout >= 0) {
                        _dup2(_fileno(out_fp), _fileno(stdout));
                    }
                    fclose(out_fp);
                }
            }

            last_exit = batch_engine_execute_string(self, block_body, ctx.script_path, ctx.script_argc, ctx.script_argv);
            free(block_body);

            if (saved_stdout >= 0) {
                fflush(stdout);
                _dup2(saved_stdout, _fileno(stdout));
                _close(saved_stdout);
            }
            continue;
        }

        /* Execute command via pipeline/dispatch */
        last_exit = self->vptr->execute_line(self, expanded);
    }

    while (ctx.env_stack) {
        batch_pop_env(&ctx);
    }

    for (int i = 0; i < ctx.line_count; i++) free(ctx.lines[i]);
    free(ctx.lines);
    free(ctx.labels);
    if (ctx.script_argv) {
        for (int a = 0; a < ctx.script_argc; a++) free(ctx.script_argv[a]);
        free(ctx.script_argv);
    }

    while (ctx.call_stack) {
        BatchCallFrame *cf = ctx.call_stack;
        ctx.call_stack = cf->prev;
        for (int a = 0; a < cf->argc; a++) free(cf->argv[a]);
        if (cf->argv) free(cf->argv);
        free(cf);
    }

    return last_exit;
}

int batch_engine_execute_file(Shell *self, const char *filepath, int argc, char **argv) {
    if (!self || !filepath) return 1;

    char win32_path[MAX_PATH];
    path_to_win32(filepath, win32_path, sizeof(win32_path));

    FILE *fp = fopen(win32_path, "rb");
    if (!fp) {
        printf("The system cannot find the file specified.\n");
        return 1;
    }

    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);

    if (sz < 0 || sz > 64 * 1024 * 1024) {
        fclose(fp);
        return 1;
    }

    char *buf = (char *)malloc(sz + 1);
    if (!buf) {
        fclose(fp);
        return 1;
    }

    size_t nread = fread(buf, 1, sz, fp);
    buf[nread] = '\0';
    fclose(fp);

    int ret = batch_engine_execute_string(self, buf, win32_path, argc, argv);
    free(buf);
    return ret;
}
