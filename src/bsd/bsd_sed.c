/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "bsd_builtins.h"
#include "bsd_regex.h"
#include "../core/shell.h"
#include "../path/path_utils.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>

static int sed_read_line(FILE *fp, char **line, size_t *capacity) {
    if (!*line) {
        *capacity = 256;
        *line = (char *)malloc(*capacity);
        if (!*line) return -1;
    }

    size_t len = 0;
    int ch;
    while ((ch = fgetc(fp)) != EOF) {
        if (len + 1 >= *capacity) {
            if (*capacity > SIZE_MAX / 2) return -1;
            size_t next = *capacity * 2;
            char *grown = (char *)realloc(*line, next);
            if (!grown) return -1;
            *line = grown;
            *capacity = next;
        }
        (*line)[len++] = (char)ch;
        if (ch == '\n') break;
    }
    if (ch == EOF && ferror(fp)) return -1;
    if (ch == EOF && len == 0) return 0;
    (*line)[len] = '\0';
    return 1;
}

static void bsd_trim_ws(char *str) {
    if (!str) return;
    char *start = str;
    while (*start && isspace((unsigned char)*start)) start++;
    if (start != str) memmove(str, start, strlen(start) + 1);
    size_t len = strlen(str);
    while (len > 0 && isspace((unsigned char)str[len - 1])) {
        str[--len] = '\0';
    }
}

typedef enum SedCmdType {
    SED_SUBST,
    SED_DELETE,
    SED_PRINT,
    SED_QUIT,
    SED_TRANSLIT
} SedCmdType;

typedef struct SedCommand {
    SedCmdType type;
    int addr1;
    int addr2;
    bool has_addr1;
    bool has_addr2;
    bool is_last_line;
    char regex_pat[256];
    bool has_regex_addr;
    bool negate;

    /* For s/// */
    regex_t reg;
    bool reg_compiled;
    char replacement[512];
    bool global;
    bool print_on_sub;
    bool ignore_case;

    /* For y/// */
    char y_src[256];
    char y_dst[256];
} SedCommand;

typedef struct SedContext {
    bool extended_regex;
    bool quiet; /* -n */
    bool in_place;
    char inplace_ext[32];
    SedCommand cmds[64];
    int cmd_count;
} SedContext;

static bool parse_sed_command(SedContext *ctx, const char *script) {
    if (!script || !*script) return false;
    const char *p = script;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '\0' || *p == '#') return true;

    if (ctx->cmd_count >= 64) return false;
    SedCommand *cmd = &ctx->cmds[ctx->cmd_count];
    memset(cmd, 0, sizeof(*cmd));

    /* Parse addresses e.g. 5, 1,10, $, /pattern/ */
    if (isdigit((unsigned char)*p)) {
        cmd->has_addr1 = true;
        cmd->addr1 = atoi(p);
        while (*p && isdigit((unsigned char)*p)) p++;
        if (*p == ',') {
            p++;
            if (*p == '$') {
                cmd->has_addr2 = true;
                cmd->is_last_line = true;
                p++;
            } else if (isdigit((unsigned char)*p)) {
                cmd->has_addr2 = true;
                cmd->addr2 = atoi(p);
                while (*p && isdigit((unsigned char)*p)) p++;
            }
        }
    } else if (*p == '$') {
        cmd->has_addr1 = true;
        cmd->is_last_line = true;
        p++;
    } else if (*p == '/') {
        p++;
        const char *end_r = strchr(p, '/');
        if (end_r) {
            cmd->has_regex_addr = true;
            size_t rlen = end_r - p;
            if (rlen >= sizeof(cmd->regex_pat)) rlen = sizeof(cmd->regex_pat) - 1;
            strncpy(cmd->regex_pat, p, rlen);
            cmd->regex_pat[rlen] = '\0';
            p = end_r + 1;
        }
    }

    while (*p == ' ' || *p == '\t') p++;
    if (*p == '!') {
        cmd->negate = true;
        p++;
        while (*p == ' ' || *p == '\t') p++;
    }

    char action = *p++;
    if (action == 'd') {
        cmd->type = SED_DELETE;
    } else if (action == 'p') {
        cmd->type = SED_PRINT;
    } else if (action == 'q') {
        cmd->type = SED_QUIT;
    } else if (action == 's') {
        cmd->type = SED_SUBST;
        char delim = *p++;
        if (delim == '\0') return false;

        const char *p_mid = strchr(p, delim);
        if (!p_mid) return false;
        char pat[512] = {0};
        size_t plen = p_mid - p;
        if (plen >= sizeof(pat)) plen = sizeof(pat) - 1;
        strncpy(pat, p, plen);
        pat[plen] = '\0';

        p = p_mid + 1;
        const char *p_end = strchr(p, delim);
        if (!p_end) {
            strncpy(cmd->replacement, p, sizeof(cmd->replacement) - 1);
            cmd->replacement[sizeof(cmd->replacement) - 1] = '\0';
            p = p + strlen(p);
        } else {
            size_t rplen = p_end - p;
            if (rplen >= sizeof(cmd->replacement)) rplen = sizeof(cmd->replacement) - 1;
            strncpy(cmd->replacement, p, rplen);
            cmd->replacement[rplen] = '\0';
            p = p_end + 1;
        }

        /* Parse flags g, p, i */
        while (*p && *p != ';' && *p != ' ' && *p != '\t') {
            if (*p == 'g' || *p == 'G') cmd->global = true;
            else if (*p == 'p' || *p == 'P') cmd->print_on_sub = true;
            else if (*p == 'i' || *p == 'I') cmd->ignore_case = true;
            p++;
        }

        int cflags = 0;
        if (ctx->extended_regex) cflags |= REG_EXTENDED;
        if (cmd->ignore_case) cflags |= REG_ICASE;
        if (bsd_regcomp(&cmd->reg, pat, cflags) == 0) {
            cmd->reg_compiled = true;
        } else {
            return false;
        }
    } else if (action == 'y') {
        cmd->type = SED_TRANSLIT;
        char delim = *p++;
        if (delim == '\0') return false;
        const char *p_mid = strchr(p, delim);
        if (!p_mid) return false;
        size_t y_slen = p_mid - p;
        if (y_slen >= sizeof(cmd->y_src)) y_slen = sizeof(cmd->y_src) - 1;
        strncpy(cmd->y_src, p, y_slen);
        cmd->y_src[y_slen] = '\0';
        p = p_mid + 1;
        const char *p_end = strchr(p, delim);
        if (!p_end) return false;
        size_t y_dlen = p_end - p;
        if (y_dlen >= sizeof(cmd->y_dst)) y_dlen = sizeof(cmd->y_dst) - 1;
        strncpy(cmd->y_dst, p, y_dlen);
        cmd->y_dst[y_dlen] = '\0';
    } else {
        return false;
    }

    ctx->cmd_count++;
    return true;
}

static bool sed_match_address(const SedCommand *cmd, int line_num, bool is_eof, const char *line, bool ext_regex) {
    bool match = true;
    if (cmd->has_addr1) {
        if (cmd->is_last_line) {
            match = is_eof;
        } else if (cmd->has_addr2) {
            match = (line_num >= cmd->addr1 && line_num <= cmd->addr2);
        } else {
            match = (line_num == cmd->addr1);
        }
    } else if (cmd->has_regex_addr) {
        regex_t r;
        int flags = ext_regex ? REG_EXTENDED : 0;
        if (bsd_regcomp(&r, cmd->regex_pat, flags) == 0) {
            regmatch_t pm;
            match = (bsd_regexec(&r, line, 0, &pm, 0) == 0);
            bsd_regfree(&r);
        } else {
            match = false;
        }
    }
    return cmd->negate ? !match : match;
}

static bool sed_append(char **out, size_t *len, size_t *cap, const char *src, size_t count) {
    if (count > SIZE_MAX - *len - 1) return false;
    size_t needed = *len + count + 1;
    if (needed > *cap) {
        size_t next = *cap ? *cap : 64;
        while (next < needed) {
            if (next > SIZE_MAX / 2) { next = needed; break; }
            next *= 2;
        }
        char *grown = (char *)realloc(*out, next);
        if (!grown) return false;
        *out = grown;
        *cap = next;
    }
    if (count) memcpy(*out + *len, src, count);
    *len += count;
    (*out)[*len] = '\0';
    return true;
}

static bool sed_do_subst(const SedCommand *cmd, char **line, bool *sub_done) {
    if (!cmd->reg_compiled) return true;

    char *out = NULL;
    size_t out_len = 0, out_cap = 0;

    const char *src = *line;
    regmatch_t pmatch[10];

    bool any_match = false;
    while (bsd_regexec(&cmd->reg, src, 10, pmatch, 0) == 0) {
        any_match = true;
        int m_start = pmatch[0].rm_so;
        int m_end = pmatch[0].rm_eo;

        if (!sed_append(&out, &out_len, &out_cap, src, (size_t)m_start)) goto fail;

        /* Expand replacement string with \1..\9 and & */
        for (const char *r = cmd->replacement; *r; r++) {
            if (*r == '&') {
                if (!sed_append(&out, &out_len, &out_cap, src + m_start,
                                (size_t)(m_end - m_start))) goto fail;
            } else if (*r == '\\' && isdigit((unsigned char)*(r + 1))) {
                int grp = *(r + 1) - '0';
                r++;
                if (grp < 10 && pmatch[grp].rm_so >= 0 && pmatch[grp].rm_eo >= pmatch[grp].rm_so) {
                    if (!sed_append(&out, &out_len, &out_cap, src + pmatch[grp].rm_so,
                                    (size_t)(pmatch[grp].rm_eo - pmatch[grp].rm_so))) goto fail;
                }
            } else {
                if (!sed_append(&out, &out_len, &out_cap, r, 1)) goto fail;
            }
        }

        if (m_end == 0) {
            if (!cmd->global || *src == '\0') break;
            if (!sed_append(&out, &out_len, &out_cap, src, 1)) goto fail;
            src++;
        } else {
            src += m_end;
            if (!cmd->global || *src == '\0') break;
        }
    }

    if (!sed_append(&out, &out_len, &out_cap, src, strlen(src))) goto fail;

    if (any_match) {
        free(*line);
        *line = out;
        *sub_done = true;
    } else {
        free(out);
    }
    return true;

fail:
    free(out);
    return false;
}

static bool sed_execute_file(FILE *in, FILE *out, SedContext *ctx) {
    char *cur_line = NULL;
    size_t line_cap = 0;
    int line_num = 0;
    int read_status;
    while ((read_status = sed_read_line(in, &cur_line, &line_cap)) > 0) {
        line_num++;
        size_t len = strlen(cur_line);
        bool had_newline = false;
        if (len > 0 && cur_line[len - 1] == '\n') {
            had_newline = true;
            cur_line[--len] = '\0';
            if (len > 0 && cur_line[len - 1] == '\r') cur_line[--len] = '\0';
        }

        int next_c = fgetc(in);
        bool is_eof = (next_c == EOF);
        if (next_c != EOF && ungetc(next_c, in) == EOF) { free(cur_line); return false; }
        if (next_c == EOF && ferror(in)) { free(cur_line); return false; }

        bool deleted = false;
        bool quit = false;

        for (int c = 0; c < ctx->cmd_count; c++) {
            SedCommand *cmd = &ctx->cmds[c];
            if (!sed_match_address(cmd, line_num, is_eof, cur_line, ctx->extended_regex)) continue;

            if (cmd->type == SED_DELETE) {
                deleted = true;
                break;
            } else if (cmd->type == SED_PRINT) {
                if (fputs(cur_line, out) == EOF ||
                    (had_newline && fputc('\n', out) == EOF)) {
                    free(cur_line);
                    return false;
                }
            } else if (cmd->type == SED_QUIT) {
                quit = true;
                break;
            } else if (cmd->type == SED_SUBST) {
                bool sub_done = false;
                if (!sed_do_subst(cmd, &cur_line, &sub_done)) { free(cur_line); return false; }
                if (sub_done) line_cap = strlen(cur_line) + 1;
                if (sub_done && cmd->print_on_sub) {
                    if (fputs(cur_line, out) == EOF ||
                        (had_newline && fputc('\n', out) == EOF)) {
                        free(cur_line);
                        return false;
                    }
                }
            } else if (cmd->type == SED_TRANSLIT) {
                for (char *p = cur_line; *p; p++) {
                    const char *found = strchr(cmd->y_src, *p);
                    if (found) {
                        size_t idx = found - cmd->y_src;
                        if (idx < strlen(cmd->y_dst)) *p = cmd->y_dst[idx];
                    }
                }
            }
        }

        if (!deleted && !ctx->quiet) {
            if (fputs(cur_line, out) == EOF ||
                (had_newline && fputc('\n', out) == EOF)) {
                free(cur_line);
                return false;
            }
        }

        if (quit) break;
    }
    free(cur_line);
    return read_status == 0;
}

int cmd_sed(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) {
        fprintf(stderr, "usage: sed [-Eanru] [-e command] [-f command_file] [-i [extension]] [command] [file ...]\n");
        return 1;
    }

    SedContext *ctx_heap = (SedContext *)calloc(1, sizeof(SedContext));
    if (!ctx_heap) return 1;
    #define ctx (*ctx_heap)

    char *files[256];
    int file_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '-' && arg[1] != '\0') {
            if (strcmp(arg, "-E") == 0 || strcmp(arg, "-r") == 0) {
                ctx.extended_regex = true;
            } else if (strcmp(arg, "-n") == 0) {
                ctx.quiet = true;
            } else if (strncmp(arg, "-i", 2) == 0) {
                ctx.in_place = true;
                if (arg[2] != '\0') {
                    strncpy(ctx.inplace_ext, arg + 2, sizeof(ctx.inplace_ext) - 1);
                } else if (i + 1 < argc && (argv[i + 1][0] == '.' || argv[i + 1][0] == '\0')) {
                    strncpy(ctx.inplace_ext, argv[++i], sizeof(ctx.inplace_ext) - 1);
                }
            } else if (strcmp(arg, "-e") == 0 && i + 1 < argc) {
                if (!parse_sed_command(&ctx, argv[++i])) {
                    fprintf(stderr, "sed: invalid command: %s\n", argv[i]);
                    free(ctx_heap);
                    return 1;
                }
            } else if (strcmp(arg, "-f") == 0 && i + 1 < argc) {
                FILE *fp = fopen(argv[++i], "r");
                if (fp) {
                    char *sline = NULL;
                    size_t sline_cap = 0;
                    while (sed_read_line(fp, &sline, &sline_cap) > 0) {
                        bsd_trim_ws(sline);
                        if (sline[0] && sline[0] != '#') parse_sed_command(&ctx, sline);
                    }
                    free(sline);
                    fclose(fp);
                }
            }
        } else {
            if (ctx.cmd_count == 0) {
                if (!parse_sed_command(&ctx, arg)) {
                    fprintf(stderr, "sed: invalid command: %s\n", arg);
                    free(ctx_heap);
                    return 1;
                }
            } else if (file_count < 256) {
                files[file_count++] = (char *)arg;
            }
        }
    }

    if (ctx.cmd_count == 0) {
        fprintf(stderr, "sed: no commands specified\n");
        free(ctx_heap);
        return 1;
    }

    if (file_count == 0) {
        if (!sed_execute_file(stdin, stdout, &ctx)) {
            fprintf(stderr, "sed: input/output error\n");
            for (int c = 0; c < ctx.cmd_count; c++)
                if (ctx.cmds[c].reg_compiled) bsd_regfree(&ctx.cmds[c].reg);
            free(ctx_heap);
            return 2;
        }
    } else {
        bool had_error = false;
        for (int f = 0; f < file_count; f++) {
            char win32_path[MAX_PATH];
            path_to_win32(files[f], win32_path, sizeof(win32_path));

            if (ctx.in_place) {
                FILE *in = fopen(win32_path, "r");
                if (!in) {
                    fprintf(stderr, "sed: %s: No such file or directory\n", files[f]);
                    had_error = true;
                    continue;
                }
                char temp_path[MAX_PATH];
                FILE *out = path_create_temp_file(win32_path, temp_path,
                                                  sizeof(temp_path), "w");
                if (!out) {
                    fclose(in);
                    fprintf(stderr, "sed: cannot create temporary file for %s\n", files[f]);
                    had_error = true;
                    continue;
                }
                bool processed = sed_execute_file(in, out, &ctx);
                bool in_ok = (fclose(in) == 0);
                bool out_ok = (fclose(out) == 0);
                if (!processed || !in_ok || !out_ok) {
                    fprintf(stderr, "sed: I/O error processing %s\n", files[f]);
                    DeleteFileA(temp_path);
                    had_error = true;
                    continue;
                }

                if (ctx.inplace_ext[0] != '\0') {
                    char backup_path[MAX_PATH];
                    if (snprintf(backup_path, sizeof(backup_path), "%s%s", win32_path, ctx.inplace_ext) >= (int)sizeof(backup_path) ||
                        !MoveFileA(win32_path, backup_path)) {
                        fprintf(stderr, "sed: cannot back up %s\n", files[f]);
                        DeleteFileA(temp_path);
                        had_error = true;
                        continue;
                    }
                }
                if (!MoveFileExA(temp_path, win32_path, MOVEFILE_REPLACE_EXISTING)) {
                    fprintf(stderr, "sed: cannot replace %s\n", files[f]);
                    DeleteFileA(temp_path);
                    had_error = true;
                    continue;
                }
            } else {
                FILE *in = fopen(win32_path, "r");
                if (!in) {
                    fprintf(stderr, "sed: %s: No such file or directory\n", files[f]);
                    had_error = true;
                    continue;
                }
                if (!sed_execute_file(in, stdout, &ctx) || fclose(in) != 0) {
                    fprintf(stderr, "sed: I/O error processing %s\n", files[f]);
                    had_error = true;
                }
            }
        }
        if (had_error) {
            for (int c = 0; c < ctx.cmd_count; c++)
                if (ctx.cmds[c].reg_compiled) bsd_regfree(&ctx.cmds[c].reg);
            free(ctx_heap);
            return 2;
        }
    }

    for (int c = 0; c < ctx.cmd_count; c++) {
        if (ctx.cmds[c].reg_compiled) bsd_regfree(&ctx.cmds[c].reg);
    }
    #undef ctx
    free(ctx_heap);

    return (fflush(stdout) == 0) ? 0 : 2;
}
