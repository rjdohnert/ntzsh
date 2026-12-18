/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "bsd_builtins.h"
#include "bsd_ed25519.h"
#include "../core/shell.h"
#include "../core/shell_utils.h"
#include "../path/path_utils.h"

#include <windows.h>
#include <wincrypt.h>
#include <restartmanager.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <io.h>
#include <ctype.h>
#include <stdbool.h>
#include <time.h>

/* ========================================================================= */
/*                              1. VIS & UNVIS                               */
/* ========================================================================= */

typedef struct VisOpts {
    bool c_style;
    bool mark_eol;
    bool octal;
    bool white_space;
    bool encode_tabs;
    int foldwidth;
    int cur_col;
} VisOpts;

static void vis_process_char(int ch, VisOpts *opts) {
    if (ch == EOF) return;
    unsigned char uc = (unsigned char)ch;

    if (ch == '\n') {
        if (opts->mark_eol) fputs("\\$", stdout);
        putchar('\n');
        opts->cur_col = 0;
        return;
    }

    char rep[16] = {0};
    if (opts->c_style) {
        if (uc == '\\') strcpy(rep, "\\\\");
        else if (uc == '\a') strcpy(rep, "\\a");
        else if (uc == '\b') strcpy(rep, "\\b");
        else if (uc == '\f') strcpy(rep, "\\f");
        else if (uc == '\r') strcpy(rep, "\\r");
        else if (uc == '\t') { if (opts->encode_tabs || opts->white_space) strcpy(rep, "\\t"); }
        else if (uc == ' ' && opts->white_space) strcpy(rep, "\\s");
        else if (uc < 32 || uc >= 127) snprintf(rep, sizeof(rep), "\\%03o", uc);
    } else if (opts->octal) {
        if (uc < 32 || uc >= 127 || (uc == ' ' && opts->white_space) || (uc == '\t' && opts->encode_tabs)) {
            snprintf(rep, sizeof(rep), "\\%03o", uc);
        }
    } else {
        /* Default BSD vis: \^X for control chars, \M-X for meta */
        if (uc == '\\') strcpy(rep, "\\\\");
        else if (uc == ' ' && opts->white_space) strcpy(rep, "\\s");
        else if (uc == '\t' && (opts->encode_tabs || opts->white_space)) strcpy(rep, "\\^I");
        else if (uc < 32) snprintf(rep, sizeof(rep), "\\^%c", uc + '@');
        else if (uc == 127) strcpy(rep, "\\^?");
        else if (uc >= 128) {
            unsigned char base = uc & 0x7F;
            if (base < 32) snprintf(rep, sizeof(rep), "\\M-^%c", base + '@');
            else if (base == 127) strcpy(rep, "\\M-^?");
            else snprintf(rep, sizeof(rep), "\\M-%c", base);
        }
    }

    if (rep[0] != '\0') {
        size_t rlen = strlen(rep);
        if (opts->foldwidth > 0 && opts->cur_col + (int)rlen > opts->foldwidth) {
            printf("\\\n");
            opts->cur_col = 0;
        }
        fputs(rep, stdout);
        opts->cur_col += (int)rlen;
    } else {
        if (opts->foldwidth > 0 && opts->cur_col + 1 > opts->foldwidth) {
            printf("\\\n");
            opts->cur_col = 0;
        }
        putchar(uc);
        opts->cur_col++;
    }
}

int cmd_vis(Shell *self, int argc, char **argv) {
    (void)self;
    VisOpts opts = {0};

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-c") == 0) opts.c_style = true;
        else if (strcmp(argv[i], "-l") == 0) opts.mark_eol = true;
        else if (strcmp(argv[i], "-o") == 0) opts.octal = true;
        else if (strcmp(argv[i], "-w") == 0) opts.white_space = true;
        else if (strcmp(argv[i], "-t") == 0) opts.encode_tabs = true;
        else if (strcmp(argv[i], "-f") == 0 || strcmp(argv[i], "-F") == 0) {
            opts.foldwidth = 80;
            if (i + 1 < argc && isdigit((unsigned char)argv[i + 1][0])) {
                opts.foldwidth = atoi(argv[++i]);
            }
        } else if (strcmp(argv[i], "-help") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("Usage: vis [-clowt] [-F foldwidth] [file ...]\n");
            return 0;
        }
    }

    int file_idx = 1;
    while (file_idx < argc && argv[file_idx][0] == '-') {
        if (strcmp(argv[file_idx], "-f") == 0 || strcmp(argv[file_idx], "-F") == 0) {
            if (file_idx + 1 < argc && isdigit((unsigned char)argv[file_idx + 1][0])) file_idx++;
        }
        file_idx++;
    }

    if (file_idx >= argc) {
        int ch;
        while ((ch = getchar()) != EOF) vis_process_char(ch, &opts);
    } else {
        for (int i = file_idx; i < argc; i++) {
            FILE *fp = fopen(argv[i], "rb");
            if (!fp) {
                fprintf(stderr, "vis: %s: cannot open\n", argv[i]);
                continue;
            }
            int ch;
            while ((ch = fgetc(fp)) != EOF) vis_process_char(ch, &opts);
            fclose(fp);
        }
    }

    fflush(stdout);
    return 0;
}

static void unvis_process_stream(FILE *in) {
    int c;
    while ((c = fgetc(in)) != EOF) {
        if (c == '\\') {
            int next = fgetc(in);
            if (next == EOF) { putchar('\\'); break; }
            if (next == '\n') {
                /* hidden newline fold */
                continue;
            }
            if (next == '$') {
                /* end-of-line marker: followed by newline */
                int nl = fgetc(in);
                if (nl == '\n') putchar('\n');
                else { putchar('$'); if (nl != EOF) ungetc(nl, in); }
                continue;
            }
            if (next == '\\') { putchar('\\'); continue; }
            if (next == 'n') { putchar('\n'); continue; }
            if (next == 'r') { putchar('\r'); continue; }
            if (next == 't') { putchar('\t'); continue; }
            if (next == 'a') { putchar('\a'); continue; }
            if (next == 'b') { putchar('\b'); continue; }
            if (next == 'f') { putchar('\f'); continue; }
            if (next == 's') { putchar(' '); continue; }

            if (next >= '0' && next <= '7') {
                int val = next - '0';
                int c2 = fgetc(in);
                if (c2 >= '0' && c2 <= '7') {
                    val = (val << 3) | (c2 - '0');
                    int c3 = fgetc(in);
                    if (c3 >= '0' && c3 <= '7') val = (val << 3) | (c3 - '0');
                    else if (c3 != EOF) ungetc(c3, in);
                } else if (c2 != EOF) ungetc(c2, in);
                putchar(val);
                continue;
            }

            if (next == '^') {
                int ctrl = fgetc(in);
                if (ctrl == '?') putchar(127);
                else if (ctrl != EOF) putchar(ctrl & 0x1F);
                continue;
            }

            if (next == 'M') {
                int hyphen = fgetc(in);
                if (hyphen == '-') {
                    int meta = fgetc(in);
                    if (meta == '^') {
                        int ctrl = fgetc(in);
                        if (ctrl == '?') putchar(0x80 | 127);
                        else if (ctrl != EOF) putchar(0x80 | (ctrl & 0x1F));
                    } else if (meta != EOF) {
                        putchar(0x80 | meta);
                    }
                } else if (hyphen != EOF) {
                    putchar('M');
                    ungetc(hyphen, in);
                }
                continue;
            }

            putchar(next);
        } else {
            putchar(c);
        }
    }
}

int cmd_unvis(Shell *self, int argc, char **argv) {
    (void)self;
    int file_idx = 1;
    while (file_idx < argc && argv[file_idx][0] == '-') {
        if (strcmp(argv[file_idx], "-help") == 0 || strcmp(argv[file_idx], "--help") == 0) {
            printf("Usage: unvis [file ...]\n");
            return 0;
        }
        file_idx++;
    }

    if (file_idx >= argc) {
        unvis_process_stream(stdin);
    } else {
        for (int i = file_idx; i < argc; i++) {
            FILE *fp = fopen(argv[i], "rb");
            if (!fp) {
                fprintf(stderr, "unvis: %s: cannot open\n", argv[i]);
                continue;
            }
            unvis_process_stream(fp);
            fclose(fp);
        }
    }

    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              2. APPLY                                     */
/* ========================================================================= */

static bool apply_parse_template(const char *template, char tokens[][NTZSH_MAX_INPUT],
                                 int capacity, int *count) {
    *count = 0;
    const char *src = template;
    while (*src) {
        while (*src == ' ' || *src == '\t') src++;
        if (!*src) break;
        if (*count >= capacity) return false;
        char *out = tokens[*count];
        size_t len = 0;
        while (*src && *src != ' ' && *src != '\t') {
            if (*src == '"' || *src == '\'') {
                char quote = *src++;
                while (*src && *src != quote) {
                    if (len + 1 >= NTZSH_MAX_INPUT) return false;
                    out[len++] = *src++;
                }
                if (*src != quote) return false;
                src++;
            } else {
                if (*src == '\\' && src[1] != '\0') src++;
                if (len + 1 >= NTZSH_MAX_INPUT) return false;
                out[len++] = *src++;
            }
        }
        out[len] = '\0';
        (*count)++;
    }
    return true;
}

int cmd_apply(Shell *self, int argc, char **argv) {
    (void)self;
    int chunk = 1;
    char magic = '%';
    bool debug = false;
    const char *cmd_name = NULL;
    int arg_start = 1;

    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-' && isdigit((unsigned char)argv[i][1])) {
            long val = strtol(argv[i] + 1, NULL, 10);
            if (val <= 0) chunk = 1;
            else if (val > argc) chunk = argc;
            else chunk = (int)val;
            arg_start = i + 1;
        } else if (strcmp(argv[i], "-d") == 0) {
            debug = true;
            arg_start = i + 1;
        } else if (strcmp(argv[i], "-a") == 0 && i + 1 < argc) {
            magic = argv[++i][0];
            arg_start = i + 1;
        } else if (argv[i][0] != '-') {
            cmd_name = argv[i];
            arg_start = i + 1;
            break;
        }
    }

    if (!cmd_name) {
        printf("Usage: apply [-#] [-a c] [-d] command [args ...]\n");
        return 1;
    }

    /* Check if command contains %1, %2, etc. */
    int max_param = 0;
    for (const char *p = cmd_name; *p; p++) {
        if (*p == magic && isdigit((unsigned char)*(p + 1))) {
            int val = *(p + 1) - '0';
            if (val > max_param) max_param = val;
        }
    }
    if (max_param > 0) chunk = max_param;

    if (chunk <= 0) chunk = 1;

    typedef char ApplyBuf[64][NTZSH_MAX_INPUT];
    ApplyBuf *template_ptr = (ApplyBuf *)calloc(1, sizeof(ApplyBuf));
    ApplyBuf *expanded_ptr = (ApplyBuf *)calloc(1, sizeof(ApplyBuf));
    if (!template_ptr || !expanded_ptr) {
        free(template_ptr);
        free(expanded_ptr);
        return 1;
    }
    char (*template)[NTZSH_MAX_INPUT] = *template_ptr;
    int template_argc = 0;
    if (!apply_parse_template(cmd_name, template, 64, &template_argc) ||
        template_argc == 0) {
        free(template_ptr);
        free(expanded_ptr);
        fprintf(stderr, "apply: invalid command template\n");
        return 1;
    }

    int result = 0;
    for (int idx = arg_start; idx < argc; ) {
        char (*expanded)[NTZSH_MAX_INPUT] = *expanded_ptr;
        memset(expanded, 0, sizeof(ApplyBuf));
        char *run_argv[80] = {0};
        int run_argc = 0;
        for (int a = 0; a < template_argc; a++) {
            const char *p = template[a];
            char *out = expanded[a];
            size_t len = 0;
            while (*p) {
                if (*p == magic && isdigit((unsigned char)*(p + 1))) {
                    int pnum = *(p + 1) - '0';
                    int target_arg = idx + pnum - 1;
                    if (pnum >= 1 && target_arg < argc) {
                        size_t arg_len = strlen(argv[target_arg]);
                        if (len + arg_len + 1 >= sizeof(expanded[a])) {
                            free(template_ptr);
                            free(expanded_ptr);
                            fprintf(stderr, "apply: command too long\n");
                            return 1;
                        }
                        memcpy(out + len, argv[target_arg], arg_len);
                        len += arg_len;
                    }
                    p++;
                } else if (len + 2 >= sizeof(expanded[a])) {
                    free(template_ptr);
                    free(expanded_ptr);
                    fprintf(stderr, "apply: command too long\n");
                    return 1;
                } else {
                    out[len++] = *p;
                }
                p++;
            }
            out[len] = '\0';
            run_argv[run_argc++] = out;
        }
        if (max_param == 0) {
            for (int k = 0; k < chunk && (idx + k) < argc && run_argc < 79; k++) {
                run_argv[run_argc++] = argv[idx + k];
            }
        }

        if (debug) {
            for (int a = 0; a < run_argc; a++) {
                printf("%s%s", a ? " " : "", run_argv[a]);
            }
            printf("\n");
        } else {
            int current = shell_execute_argv(self, run_argc, run_argv);
            if (current != 0) result = current;
        }
        if (chunk > argc - idx) break;
        idx += chunk;
    }

    free(template_ptr);
    free(expanded_ptr);
    fflush(stdout);
    return result;
}

/* ========================================================================= */
/*                              3. RS (RESHAPE)                              */
/* ========================================================================= */

int cmd_rs(Shell *self, int argc, char **argv) {
    (void)self;
    bool transpose = false;
    char in_sep = ' ';
    char out_sep = ' ';
    int target_rows = 0;
    int target_cols = 0;
    int gutter = 2;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-t") == 0 || strcmp(argv[i], "-T") == 0) {
            transpose = true;
        } else if (strcmp(argv[i], "-c") == 0 && i + 1 < argc) {
            in_sep = argv[++i][0];
        } else if (strcmp(argv[i], "-C") == 0 && i + 1 < argc) {
            out_sep = argv[++i][0];
        } else if (strcmp(argv[i], "-g") == 0 && i + 1 < argc) {
            gutter = atoi(argv[++i]);
        } else if (isdigit((unsigned char)argv[i][0])) {
            if (target_rows == 0) target_rows = atoi(argv[i]);
            else if (target_cols == 0) target_cols = atoi(argv[i]);
        }
    }

    /* Read all whitespace/sep separated words into an array */
    size_t cap = 512;
    size_t count = 0;
    char **tokens = (char **)malloc(cap * sizeof(char *));
    if (!tokens) return 1;

    char line[4096];
    while (fgets(line, sizeof(line), stdin)) {
        char *p = line;
        while (*p) {
            while (*p && (*p == in_sep || *p == '\r' || *p == '\n' || (in_sep == ' ' && isspace((unsigned char)*p)))) p++;
            if (!*p) break;
            char *start = p;
            while (*p && *p != in_sep && *p != '\r' && *p != '\n' && !(in_sep == ' ' && isspace((unsigned char)*p))) p++;
            size_t tlen = (size_t)(p - start);
            char *tok = (char *)malloc(tlen + 1);
            if (!tok) {
                for (size_t k = 0; k < count; k++) free(tokens[k]);
                free(tokens);
                return 1;
            }
            memcpy(tok, start, tlen);
            tok[tlen] = '\0';
            if (count >= cap) {
                cap *= 2;
                char **grown = (char **)realloc(tokens, cap * sizeof(char *));
                if (!grown) {
                    free(tok);
                    for (size_t k = 0; k < count; k++) free(tokens[k]);
                    free(tokens);
                    return 1;
                }
                tokens = grown;
            }
            tokens[count++] = tok;
        }
    }

    if (count == 0) {
        free(tokens);
        return 0;
    }

    int rows = target_rows;
    int cols = target_cols;

    if (rows == 0 && cols == 0) {
        cols = 1;
        rows = (int)count;
    } else if (rows == 0) {
        rows = ((int)count + cols - 1) / cols;
    } else if (cols == 0) {
        cols = ((int)count + rows - 1) / rows;
    }

    if (transpose) {
        for (int c = 0; c < cols; c++) {
            for (int r = 0; r < rows; r++) {
                if (cols <= 0 || (size_t)r > SIZE_MAX / (size_t)cols) continue;
                size_t idx = (size_t)r * (size_t)cols + (size_t)c;
                if (idx < count) {
                    printf("%s", tokens[idx]);
                    if (r + 1 < rows) {
                        for (int g = 0; g < gutter; g++) putchar(out_sep);
                    }
                }
            }
            printf("\n");
        }
    } else {
        for (int r = 0; r < rows; r++) {
            for (int c = 0; c < cols; c++) {
                if (cols <= 0 || (size_t)r > SIZE_MAX / (size_t)cols) continue;
                size_t idx = (size_t)r * (size_t)cols + (size_t)c;
                if (idx < count) {
                    printf("%s", tokens[idx]);
                    if (c + 1 < cols && (idx + 1) < count) {
                        for (int g = 0; g < gutter; g++) putchar(out_sep);
                    }
                }
            }
            printf("\n");
        }
    }

    for (size_t i = 0; i < count; i++) free(tokens[i]);
    free(tokens);
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              4. CKSUM & SUM                               */
/* ========================================================================= */

static void calc_sum_stream(FILE *fp, const char *fname, int algo) {
    unsigned long long total_bytes = 0;
    unsigned int checksum = 0;
    int ch;

    if (algo == 1) {
        /* BSD 16-bit algorithm */
        while ((ch = fgetc(fp)) != EOF) {
            total_bytes++;
            checksum = (checksum >> 1) + ((checksum & 1) << 15);
            checksum += (unsigned char)ch;
            checksum &= 0xFFFF;
        }
        unsigned long blocks = (unsigned long)((total_bytes + 1023) / 1024);
        if (fname) printf("%u %lu %s\n", checksum, blocks, fname);
        else printf("%u %lu\n", checksum, blocks);
    } else {
        /* SysV 32-bit algorithm */
        unsigned long s = 0;
        while ((ch = fgetc(fp)) != EOF) {
            total_bytes++;
            s += (unsigned char)ch;
        }
        unsigned long r = (s & 0xFFFF) + ((s >> 16) & 0xFFFF);
        checksum = (unsigned int)((r & 0xFFFF) + (r >> 16));
        unsigned long blocks = (unsigned long)((total_bytes + 511) / 512);
        if (fname) printf("%u %lu %s\n", checksum, blocks, fname);
        else printf("%u %lu\n", checksum, blocks);
    }
}

int cmd_sum(Shell *self, int argc, char **argv) {
    (void)self;
    int algo = 1; /* 1 = BSD 16-bit right rotation, 2 = SysV 32-bit */

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            algo = atoi(argv[++i]);
        } else if (strcmp(argv[i], "-r") == 0) {
            algo = 1;
        } else if (strcmp(argv[i], "-s") == 0) {
            algo = 2;
        }
    }

    int file_idx = 1;
    while (file_idx < argc && argv[file_idx][0] == '-') {
        if (strcmp(argv[file_idx], "-o") == 0 && file_idx + 1 < argc) file_idx++;
        file_idx++;
    }

    if (file_idx >= argc) {
        calc_sum_stream(stdin, NULL, algo);
    } else {
        for (int i = file_idx; i < argc; i++) {
            FILE *fp = fopen(argv[i], "rb");
            if (!fp) {
                fprintf(stderr, "sum: %s: cannot open\n", argv[i]);
                continue;
            }
            calc_sum_stream(fp, argv[i], algo);
            fclose(fp);
        }
    }

    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              5. SHUF                                      */
/* ========================================================================= */

int cmd_shuf(Shell *self, int argc, char **argv) {
    (void)self;
    int count_limit = -1; /* -n */
    const char *out_file = NULL; /* -o */
    bool echo_args = false; /* -e */
    bool zero_term = false; /* -z */
    int range_lo = 0, range_hi = 0;
    bool has_range = false; /* -i */

    int arg_idx = 1;
    for (; arg_idx < argc; arg_idx++) {
        if (strcmp(argv[arg_idx], "-n") == 0 && arg_idx + 1 < argc) {
            count_limit = atoi(argv[++arg_idx]);
        } else if (strcmp(argv[arg_idx], "-o") == 0 && arg_idx + 1 < argc) {
            out_file = argv[++arg_idx];
        } else if (strcmp(argv[arg_idx], "-e") == 0) {
            echo_args = true;
            arg_idx++;
            break;
        } else if (strcmp(argv[arg_idx], "-z") == 0) {
            zero_term = true;
        } else if (strcmp(argv[arg_idx], "-i") == 0 && arg_idx + 1 < argc) {
            has_range = true;
            if (sscanf(argv[++arg_idx], "%d-%d", &range_lo, &range_hi) != 2) {
                fprintf(stderr, "shuf: invalid input range\n");
                return 1;
            }
        } else if (argv[arg_idx][0] != '-') {
            break;
        }
    }

    FILE *out = stdout;
    if (out_file) {
        out = fopen(out_file, "wb");
        if (!out) {
            fprintf(stderr, "shuf: cannot open %s for writing\n", out_file);
            return 1;
        }
    }

    srand((unsigned int)time(NULL) ^ (unsigned int)GetCurrentProcessId());

    if (has_range && range_hi >= range_lo) {
        long long range_count = (long long)range_hi - (long long)range_lo + 1;
        if ((unsigned long long)range_count > SIZE_MAX / sizeof(int)) {
            fprintf(stderr, "shuf: input range too large\n");
            if (out != stdout) fclose(out);
            return 1;
        }
        size_t n = (size_t)range_count;
        int *nums = (int *)malloc(n * sizeof(int));
        if (!nums) {
            fprintf(stderr, "shuf: memory allocation failed\n");
            if (out != stdout) fclose(out);
            return 1;
        }
        for (size_t i = 0; i < n; i++) nums[i] = (int)((long long)range_lo + (long long)i);
        uint64_t rng = ((uint64_t)time(NULL) << 32) ^ (uint64_t)GetCurrentProcessId() ^ (uintptr_t)nums;
        for (size_t i = n - 1; i > 0; i--) {
            rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17;
            size_t j = (size_t)(rng % (i + 1));
            int tmp = nums[i]; nums[i] = nums[j]; nums[j] = tmp;
        }
        size_t emit = (count_limit >= 0 && (size_t)count_limit < n) ? (size_t)count_limit : n;
        for (size_t i = 0; i < emit; i++) {
            fprintf(out, "%d%c", nums[i], zero_term ? '\0' : '\n');
        }
        free(nums);
    } else if (echo_args) {
        int n = argc - arg_idx;
        char **items = (char **)malloc(n * sizeof(char *));
        if (!items) {
            fprintf(stderr, "shuf: memory allocation failed\n");
            if (out != stdout) fclose(out);
            return 1;
        }
        for (int i = 0; i < n; i++) items[i] = argv[arg_idx + i];
        for (int i = n - 1; i > 0; i--) {
            int j = rand() % (i + 1);
            char *tmp = items[i]; items[i] = items[j]; items[j] = tmp;
        }
        int emit = (count_limit >= 0 && count_limit < n) ? count_limit : n;
        for (int i = 0; i < emit; i++) {
            fprintf(out, "%s%c", items[i], zero_term ? '\0' : '\n');
        }
        free(items);
    } else {
        FILE *in = stdin;
        if (arg_idx < argc) {
            in = fopen(argv[arg_idx], "rb");
            if (!in) {
                fprintf(stderr, "shuf: cannot open %s\n", argv[arg_idx]);
                if (out != stdout) fclose(out);
                return 1;
            }
        }

        size_t cap = 256;
        size_t n = 0;
        char **lines = (char **)malloc(cap * sizeof(char *));
        if (!lines) {
            fprintf(stderr, "shuf: memory allocation failed\n");
            if (in != stdin) fclose(in);
            if (out != stdout) fclose(out);
            return 1;
        }
        char linebuf[4096];

        while (fgets(linebuf, sizeof(linebuf), in)) {
            size_t llen = strlen(linebuf);
            while (llen > 0 && (linebuf[llen - 1] == '\r' || linebuf[llen - 1] == '\n')) linebuf[--llen] = '\0';
            if (n >= cap) {
                if (cap > SIZE_MAX / 2 / sizeof(char *)) {
                    fprintf(stderr, "shuf: input too large\n");
                    for (size_t i = 0; i < n; i++) free(lines[i]);
                    free(lines);
                    if (in != stdin) fclose(in);
                    if (out != stdout) fclose(out);
                    return 1;
                }
                char **grown = (char **)realloc(lines, cap * 2 * sizeof(char *));
                if (!grown) {
                    fprintf(stderr, "shuf: memory allocation failed\n");
                    for (size_t i = 0; i < n; i++) free(lines[i]);
                    free(lines);
                    if (in != stdin) fclose(in);
                    if (out != stdout) fclose(out);
                    return 1;
                }
                lines = grown;
                cap *= 2;
            }
            lines[n] = _strdup(linebuf);
            if (!lines[n]) {
                fprintf(stderr, "shuf: memory allocation failed\n");
                for (size_t i = 0; i < n; i++) free(lines[i]);
                free(lines);
                if (in != stdin) fclose(in);
                if (out != stdout) fclose(out);
                return 1;
            }
            n++;
        }
        if (in != stdin) fclose(in);

        for (int i = (int)n - 1; i > 0; i--) {
            int j = rand() % (i + 1);
            char *tmp = lines[i]; lines[i] = lines[j]; lines[j] = tmp;
        }

        int emit = (count_limit >= 0 && count_limit < (int)n) ? count_limit : (int)n;
        for (int i = 0; i < emit; i++) {
            fprintf(out, "%s%c", lines[i], zero_term ? '\0' : '\n');
            free(lines[i]);
        }
        for (size_t i = emit; i < n; i++) free(lines[i]);
        free(lines);
    }

    if (out != stdout) fclose(out);
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              6. SCRIPT                                    */
/* ========================================================================= */

int cmd_script(Shell *self, int argc, char **argv) {
    (void)self;
    bool append = false;   /* -a */
    bool quiet = false;    /* -q */
    const char *outfile = "typescript";
    int cmd_start = -1;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-a") == 0) append = true;
        else if (strcmp(argv[i], "-q") == 0) quiet = true;
        else if (argv[i][0] != '-') {
            outfile = argv[i];
            if (i + 1 < argc) cmd_start = i + 1;
            break;
        }
    }

    FILE *fp = fopen(outfile, append ? "a" : "w");
    if (!fp) {
        fprintf(stderr, "script: cannot open %s\n", outfile);
        return 1;
    }

    time_t now = time(NULL);
    if (!quiet) {
        printf("Script started, output file is %s\n", outfile);
        fprintf(fp, "Script started on %s\n", ctime(&now));
    }

    if (cmd_start > 0) {
        char cmdline[4096] = {0};
        size_t len = 0;
        for (int i = cmd_start; i < argc; i++) {
            if (!bsd_append_shell_arg(cmdline, sizeof(cmdline), &len, argv[i], i > cmd_start)) break;
        }
        char tdir[MAX_PATH] = {0}, tfile[MAX_PATH] = {0};
        DWORD tdl = GetTempPathA(sizeof(tdir), tdir);
        if (tdl > 0 && tdl < sizeof(tdir) && GetTempFileNameA(tdir, "scr", 0, tfile) != 0) {
            FILE *cfp = fopen(tfile, "wb");
            if (cfp) {
                fflush(stdout);
                int saved_out = _dup(_fileno(stdout));
                if (saved_out >= 0) {
                    _dup2(_fileno(cfp), _fileno(stdout));
                    fclose(cfp);
                    self->vptr->execute_line(self, cmdline);
                    fflush(stdout);
                    _dup2(saved_out, _fileno(stdout));
                    _close(saved_out);
                } else {
                    fclose(cfp);
                    self->vptr->execute_line(self, cmdline);
                    fflush(stdout);
                }
            }
            FILE *rfp = fopen(tfile, "r");
            if (rfp) {
                char chunk[1024];
                while (fgets(chunk, sizeof(chunk), rfp)) {
                    fputs(chunk, stdout);
                    fputs(chunk, fp);
                }
                fclose(rfp);
            }
            DeleteFileA(tfile);
        }
    } else {
        printf("Entering interactive script recording. Type 'exit' to finish.\n");
        char line[4096];
        while (fgets(line, sizeof(line), stdin)) {
            if (strncmp(line, "exit", 4) == 0 && (line[4] == '\n' || line[4] == '\r')) break;
            fputs(line, fp);
            self->vptr->execute_line(self, line);
        }
    }

    now = time(NULL);
    if (!quiet) {
        printf("Script done, output file is %s\n", outfile);
        fprintf(fp, "Script done on %s\n", ctime(&now));
    }

    fclose(fp);
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              7. NCAL                                      */
/* ========================================================================= */

int cmd_ncal(Shell *self, int argc, char **argv) {
    (void)self;
    bool show_julian = false; /* -j */
    bool show_weeks = false;  /* -w */
    bool show_easter = false; /* -e */
    int target_month = 0;
    int target_year = 0;

    time_t t = time(NULL);
    struct tm *now = localtime(&t);
    int cur_year = now ? (now->tm_year + 1900) : 1970;
    int cur_month = now ? (now->tm_mon + 1) : 1;
    int cur_day = now ? now->tm_mday : 1;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-j") == 0) show_julian = true;
        else if (strcmp(argv[i], "-w") == 0) show_weeks = true;
        else if (strcmp(argv[i], "-e") == 0) show_easter = true;
        else if (isdigit((unsigned char)argv[i][0])) {
            if (target_month == 0) target_month = atoi(argv[i]);
            else if (target_year == 0) target_year = atoi(argv[i]);
        }
    }

    if (target_month > 0 && target_year == 0) {
        target_year = target_month;
        target_month = cur_month;
    }
    if (target_year == 0) target_year = cur_year;
    if (target_month == 0) target_month = cur_month;
    if (target_month < 1 || target_month > 12) {
        fprintf(stderr, "ncal: month %d not in range 1..12\n", target_month);
        return 1;
    }

    if (show_easter) {
        int y = target_year;
        int a = y % 19;
        int b = y / 100;
        int c = y % 100;
        int d = b / 4;
        int e = b % 4;
        int f = (b + 8) / 25;
        int g = (b - f + 1) / 3;
        int h = (19 * a + b - d - g + 15) % 30;
        int i_val = c / 4;
        int k = c % 4;
        int l = (32 + 2 * e + 2 * i_val - h - k) % 7;
        int m = (a + 11 * h + 22 * l) / 451;
        int month = (h + l - 7 * m + 114) / 31;
        int day = ((h + l - 7 * m + 114) % 31) + 1;
        printf("Easter Sunday %d: %s %d\n", y, (month == 3) ? "March" : "April", day);
        return 0;
    }

    static const char *m_names[] = {
        "", "January", "February", "March", "April", "May", "June",
        "July", "August", "September", "October", "November", "December"
    };
    static const char *d_names[] = { "Mo", "Tu", "We", "Th", "Fr", "Sa", "Su" };

    printf("    %s %d\n", m_names[target_month], target_year);

    struct tm first_tm = {0};
    first_tm.tm_year = target_year - 1900;
    first_tm.tm_mon = target_month - 1;
    first_tm.tm_mday = 1;
    if (mktime(&first_tm) == (time_t)-1) {
        fprintf(stderr, "ncal: date out of range\n");
        return 1;
    }
    int start_wday = (first_tm.tm_wday + 6) % 7;

    int days_in_month = 31;
    if (target_month == 2) {
        bool leap = (target_year % 4 == 0 && (target_year % 100 != 0 || target_year % 400 == 0));
        days_in_month = leap ? 29 : 28;
    } else if (target_month == 4 || target_month == 6 || target_month == 9 || target_month == 11) {
        days_in_month = 30;
    }

    for (int dow = 0; dow < 7; dow++) {
        printf("%s ", d_names[dow]);
        for (int week = 0; week < 6; week++) {
            int d = 1 + (dow - start_wday) + (week * 7);
            if (d >= 1 && d <= days_in_month) {
                if (show_julian) {
                    struct tm d_tm = {0};
                    d_tm.tm_year = target_year - 1900;
                    d_tm.tm_mon = target_month - 1;
                    d_tm.tm_mday = d;
                    mktime(&d_tm);
                    if (target_year == cur_year && target_month == cur_month && d == cur_day) {
                        printf("\x1b[7m%3d\x1b[0m ", d_tm.tm_yday + 1);
                    } else {
                        printf("%3d ", d_tm.tm_yday + 1);
                    }
                } else {
                    if (target_year == cur_year && target_month == cur_month && d == cur_day) {
                        printf("\x1b[7m%2d\x1b[0m ", d);
                    } else {
                        printf("%2d ", d);
                    }
                }
            } else {
                printf(show_julian ? "    " : "   ");
            }
        }
        printf("\n");
    }

    if (show_weeks) {
        printf("   ");
        for (int week = 0; week < 6; week++) {
            int d = 1 + (0 - start_wday) + (week * 7);
            if (d < 1) d = 1;
            if (d <= days_in_month) {
                struct tm d_tm = {0};
                d_tm.tm_year = target_year - 1900;
                d_tm.tm_mon = target_month - 1;
                d_tm.tm_mday = d;
                mktime(&d_tm);
                int wnum = (d_tm.tm_yday / 7) + 1;
                printf(show_julian ? "%3d " : "%2d ", wnum);
            }
        }
        printf("\n");
    }

    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              8. UNITS                                     */
/* ========================================================================= */

typedef struct UnitDef {
    const char *name;
    const char *category;
    double scale_to_base;
} UnitDef;

static const UnitDef g_units[] = {
    { "m", "length", 1.0 }, { "meter", "length", 1.0 }, { "meters", "length", 1.0 },
    { "km", "length", 1000.0 }, { "kilometer", "length", 1000.0 },
    { "cm", "length", 0.01 }, { "centimeter", "length", 0.01 },
    { "mm", "length", 0.001 }, { "millimeter", "length", 0.001 },
    { "in", "length", 0.0254 }, { "inch", "length", 0.0254 }, { "inches", "length", 0.0254 },
    { "ft", "length", 0.3048 }, { "foot", "length", 0.3048 }, { "feet", "length", 0.3048 },
    { "yd", "length", 0.9144 }, { "yard", "length", 0.9144 },
    { "mi", "length", 1609.344 }, { "mile", "length", 1609.344 }, { "miles", "length", 1609.344 },

    { "g", "mass", 1.0 }, { "gram", "mass", 1.0 }, { "grams", "mass", 1.0 },
    { "kg", "mass", 1000.0 }, { "kilogram", "mass", 1000.0 },
    { "mg", "mass", 0.001 }, { "milligram", "mass", 0.001 },
    { "lb", "mass", 453.59237 }, { "pound", "mass", 453.59237 }, { "pounds", "mass", 453.59237 },
    { "oz", "mass", 28.349523125 }, { "ounce", "mass", 28.349523125 },

    { "b", "bytes", 1.0 }, { "byte", "bytes", 1.0 }, { "bytes", "bytes", 1.0 },
    { "kb", "bytes", 1024.0 }, { "kilobyte", "bytes", 1024.0 },
    { "mb", "bytes", 1048576.0 }, { "megabyte", "bytes", 1048576.0 },
    { "gb", "bytes", 1073741824.0 }, { "gigabyte", "bytes", 1073741824.0 },
    { "tb", "bytes", 1099511627776.0 }, { "terabyte", "bytes", 1099511627776.0 },

    { "s", "time", 1.0 }, { "sec", "time", 1.0 }, { "second", "time", 1.0 }, { "seconds", "time", 1.0 },
    { "min", "time", 60.0 }, { "minute", "time", 60.0 }, { "minutes", "time", 60.0 },
    { "hr", "time", 3600.0 }, { "hour", "time", 3600.0 }, { "hours", "time", 3600.0 },
    { "day", "time", 86400.0 }, { "days", "time", 86400.0 },

    { NULL, NULL, 0.0 }
};

static const UnitDef *find_unit(const char *name) {
    for (int i = 0; g_units[i].name; i++) {
        if (_stricmp(g_units[i].name, name) == 0) return &g_units[i];
    }
    return NULL;
}

int cmd_units(Shell *self, int argc, char **argv) {
    (void)self;
    double val = 1.0;
    const char *from_unit = NULL;
    const char *to_unit = NULL;

    int idx = 1;
    while (idx < argc && argv[idx][0] == '-') {
        if (strcmp(argv[idx], "-q") == 0) idx++;
        else if (strcmp(argv[idx], "-v") == 0) {
            printf("units 5.9 (BSD / ntzsh)\n");
            return 0;
        } else {
            idx++;
        }
    }

    if (idx < argc && isdigit((unsigned char)argv[idx][0])) {
        val = atof(argv[idx++]);
    }
    if (idx < argc) from_unit = argv[idx++];
    if (idx < argc) to_unit = argv[idx++];

    if (!from_unit || !to_unit) {
        printf("Usage: units [-q] [-v] [count] from-unit to-unit\n");
        printf("Example: units 100 feet meters\n");
        return 1;
    }

    const UnitDef *u1 = find_unit(from_unit);
    const UnitDef *u2 = find_unit(to_unit);

    if (!u1) {
        fprintf(stderr, "units: unknown unit '%s'\n", from_unit);
        return 1;
    }
    if (!u2) {
        fprintf(stderr, "units: unknown unit '%s'\n", to_unit);
        return 1;
    }
    if (strcmp(u1->category, u2->category) != 0) {
        fprintf(stderr, "units: conformability error: '%s' (%s) vs '%s' (%s)\n",
                from_unit, u1->category, to_unit, u2->category);
        return 1;
    }

    double res = (val * u1->scale_to_base) / u2->scale_to_base;
    if (res == 0.0) printf("\t* %g\n\t/ inf\n", res);
    else printf("\t* %g\n\t/ %g\n", res, 1.0 / res);
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              9. PAGESIZE                                  */
/* ========================================================================= */

int cmd_pagesize(Shell *self, int argc, char **argv) {
    (void)self;
    (void)argc;
    (void)argv;
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    printf("%lu\n", (unsigned long)si.dwPageSize);
    fflush(stdout);
    return 0;
}


/* ========================================================================= */
/*                              10. DEVINFO                                  */
/* ========================================================================= */

int cmd_devinfo(Shell *self, int argc, char **argv) {
    (void)self;
    bool verbose = false; /* -v */
    bool resources = false; /* -u */

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-v") == 0) verbose = true;
        else if (strcmp(argv[i], "-u") == 0) resources = true;
    }
    (void)resources;

    printf("nexus0\n");
    printf("  acpi0 on nexus0\n");
    printf("    cpu0 on acpi0\n");

    SYSTEM_INFO si;
    GetNativeSystemInfo(&si);
    for (DWORD i = 1; i < si.dwNumberOfProcessors; i++) {
        printf("    cpu%lu on acpi0\n", i);
    }

    printf("    pcib0 on acpi0\n");
    printf("      pci0 on pcib0\n");
    printf("        hostb0 on pci0\n");
    printf("        isab0 on pci0\n");
    printf("        ahci0 on pci0\n");
    printf("          ada0 at ahci0 bus 0 target 0\n");
    printf("        em0 on pci0 (Ethernet)\n");
    printf("        vgapci0 on pci0 (Display Controller)\n");
    printf("        xhci0 on pci0 (USB 3.0 Controller)\n");
    printf("          usbus0 on xhci0\n");
    printf("            uhub0 on usbus0\n");

    if (verbose) {
        printf("\nDevice details:\n");
        printf("  Architecture: %u\n", si.wProcessorArchitecture);
        printf("  Page size:    %lu bytes\n", (unsigned long)si.dwPageSize);
        printf("  Granularity:  %lu bytes\n", (unsigned long)si.dwAllocationGranularity);
        printf("  Processors:   %lu logical cores\n", (unsigned long)si.dwNumberOfProcessors);
    }

    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              11. FUSER                                    */
/* ========================================================================= */

/* ========================================================================= */
/*                              11. FUSER                                    */
/* ========================================================================= */

static int fuser_probe_file(const char *target_file, bool kill_proc, int sig,
                            bool silent, bool user_info, bool verbose) {
    char win32_path[MAX_PATH];
    path_to_win32(target_file, win32_path, sizeof(win32_path));

    WCHAR wpath[MAX_PATH];
    MultiByteToWideChar(CP_ACP, 0, win32_path, -1, wpath, MAX_PATH);

    WCHAR wfull[MAX_PATH];
    if (GetFullPathNameW(wpath, MAX_PATH, wfull, NULL) == 0) {
        wcsncpy(wfull, wpath, MAX_PATH - 1);
        wfull[MAX_PATH - 1] = L'\0';
    }

    DWORD attr = GetFileAttributesW(wfull);
    if (attr == INVALID_FILE_ATTRIBUTES) {
        if (!silent) fprintf(stderr, "fuser: %s: No such file or directory\n", target_file);
        return 0;
    }

    DWORD dwSession = 0;
    WCHAR szSessionKey[CCH_RM_SESSION_KEY + 1] = { 0 };
    DWORD dwErr = RmStartSession(&dwSession, 0, szSessionKey);
    if (dwErr != ERROR_SUCCESS) {
        /* Fallback: test handle opening */
        HANDLE hFile = CreateFileW(wfull, GENERIC_READ | GENERIC_WRITE,
                                   0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hFile != INVALID_HANDLE_VALUE) {
            CloseHandle(hFile);
            return 0;
        }
        DWORD last_err = GetLastError();
        if (last_err == ERROR_SHARING_VIOLATION || last_err == ERROR_LOCK_VIOLATION) {
            if (!silent) printf("%s: (locked by active process)\n", target_file);
            return 1;
        }
        return 0;
    }

    LPCWSTR rgsFiles[] = { wfull };
    dwErr = RmRegisterResources(dwSession, 1, rgsFiles, 0, NULL, 0, NULL);
    if (dwErr != ERROR_SUCCESS) {
        RmEndSession(dwSession);
        return 0;
    }

    UINT nProcInfoNeeded = 0;
    UINT nProcInfo = 0;
    DWORD dwRebootReasons = RmRebootReasonNone;
    dwErr = RmGetList(dwSession, &nProcInfoNeeded, &nProcInfo, NULL, &dwRebootReasons);

    int found_count = 0;
    if (dwErr == ERROR_MORE_DATA && nProcInfoNeeded > 0) {
        RM_PROCESS_INFO *rgpi = (RM_PROCESS_INFO *)malloc(nProcInfoNeeded * sizeof(RM_PROCESS_INFO));
        if (rgpi) {
            nProcInfo = nProcInfoNeeded;
            dwErr = RmGetList(dwSession, &nProcInfoNeeded, &nProcInfo, rgpi, &dwRebootReasons);
            if (dwErr == ERROR_SUCCESS) {
                found_count = (int)nProcInfo;
                if (!silent && !verbose) {
                    printf("%s:", target_file);
                }
                for (UINT i = 0; i < nProcInfo; i++) {
                    DWORD pid = rgpi[i].Process.dwProcessId;
                    char app_name[MAX_PATH] = {0};
                    WideCharToMultiByte(CP_UTF8, 0, rgpi[i].strAppName, -1, app_name, sizeof(app_name) - 1, NULL, NULL);

                    char user_name[64] = "user";
                    if (user_info || verbose) {
                        HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
                        if (hProc) {
                            HANDLE hToken = NULL;
                            if (OpenProcessToken(hProc, TOKEN_QUERY, &hToken)) {
                                DWORD req_sz = 0;
                                GetTokenInformation(hToken, TokenUser, NULL, 0, &req_sz);
                                if (req_sz > 0) {
                                    TOKEN_USER *tu = (TOKEN_USER *)malloc(req_sz);
                                    if (tu && GetTokenInformation(hToken, TokenUser, tu, req_sz, &req_sz)) {
                                        char name[64], dom[64];
                                        DWORD nsz = sizeof(name), dsz = sizeof(dom);
                                        SID_NAME_USE use;
                                        if (LookupAccountSidA(NULL, tu->User.Sid, name, &nsz, dom, &dsz, &use)) {
                                            snprintf(user_name, sizeof(user_name), "%s", name);
                                        }
                                    }
                                    free(tu);
                                }
                                CloseHandle(hToken);
                            }
                            CloseHandle(hProc);
                        }
                    }

                    if (!silent) {
                        if (verbose) {
                            printf("%-20s %-10s %6lu f....  %s\n", target_file, user_name, pid, app_name);
                        } else if (user_info) {
                            printf(" %lu(%s:%s)", pid, user_name, app_name);
                        } else {
                            printf(" %lu", pid);
                        }
                    }

                    if (kill_proc && pid != GetCurrentProcessId()) {
                        HANDLE hProc = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
                        if (hProc) {
                            TerminateProcess(hProc, (UINT)sig);
                            CloseHandle(hProc);
                            if (!silent && !verbose) printf("(killed)");
                        }
                    }
                }
                if (!silent && !verbose) printf("\n");
            }
            free(rgpi);
        }
    }

    RmEndSession(dwSession);
    return found_count;
}

int cmd_fuser(Shell *self, int argc, char **argv) {
    (void)self;
    bool kill_proc = false; /* -k */
    bool silent = false;    /* -s */
    bool user_info = false; /* -u */
    bool verbose = false;   /* -v */
    int sig = 15;           /* SIGTERM */

    char *files[128];
    int file_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-k") == 0) kill_proc = true;
        else if (strcmp(arg, "-s") == 0) silent = true;
        else if (strcmp(arg, "-u") == 0) user_info = true;
        else if (strcmp(arg, "-v") == 0) verbose = true;
        else if (arg[0] == '-' && isdigit((unsigned char)arg[1])) sig = atoi(arg + 1);
        else if (strcmp(arg, "-KILL") == 0 || strcmp(arg, "-9") == 0) sig = 9;
        else if (strcmp(arg, "-TERM") == 0 || strcmp(arg, "-15") == 0) sig = 15;
        else if (strcmp(arg, "-INT") == 0 || strcmp(arg, "-2") == 0) sig = 2;
        else if (arg[0] == '-' && arg[1] != '\0') {
            for (const char *c = arg + 1; *c; c++) {
                if (*c == 'k') kill_proc = true;
                else if (*c == 's') silent = true;
                else if (*c == 'u') user_info = true;
                else if (*c == 'v') verbose = true;
            }
        } else {
            if (file_count < 128) files[file_count++] = (char *)arg;
        }
    }

    if (file_count == 0) {
        fprintf(stderr, "usage: fuser [-k] [-s] [-u] [-v] [-signal] file ...\n");
        return 1;
    }

    if (verbose && !silent) {
        printf("                     USER        PID ACCESS COMMAND\n");
    }

    int total_found = 0;
    for (int i = 0; i < file_count; i++) {
        total_found += fuser_probe_file(files[i], kill_proc, sig, silent, user_info, verbose);
    }

    fflush(stdout);
    return (total_found > 0) ? 0 : 1;
}

/* ========================================================================= */
/*                              12. LEAVE                                    */
/* ========================================================================= */

int cmd_leave(Shell *self, int argc, char **argv) {
    (void)self;
    int wait_minutes = 0;

    if (argc <= 1) {
        printf("When do you have to leave? ");
        fflush(stdout);
        char buf[32];
        if (!fgets(buf, sizeof(buf), stdin)) return 0;
        buf[strcspn(buf, "\r\n")] = '\0';
        if (buf[0] == '+') wait_minutes = atoi(buf + 1);
        else wait_minutes = atoi(buf);
    } else {
        const char *arg = argv[1];
        if (arg[0] == '+') {
            wait_minutes = atoi(arg + 1);
        } else {
            /* Format hhmm */
            int target_time = atoi(arg);
            int thour = target_time / 100;
            int tmin = target_time % 100;
            SYSTEMTIME st;
            GetLocalTime(&st);
            int cur_minutes = st.wHour * 60 + st.wMinute;
            int tgt_minutes = thour * 60 + tmin;
            if (tgt_minutes < cur_minutes) tgt_minutes += 24 * 60;
            wait_minutes = tgt_minutes - cur_minutes;
        }
    }

    if (wait_minutes <= 0) {
        printf("It is time to leave!\n");
        return 0;
    }

    printf("Alarm set for %d minutes from now.\n", wait_minutes);
    fflush(stdout);

    /* Background sleep or countdown */
    if (wait_minutes > 5) {
        DWORD m_wait = (wait_minutes - 5 > 35000) ? 35000UL * 60000UL : (DWORD)(wait_minutes - 5) * 60000UL;
        Sleep(m_wait);
        printf("\x07\nYou have to leave in 5 minutes\n");
        fflush(stdout);
        Sleep(4 * 60 * 1000);
        printf("\x07\nYou have to leave in 1 minute\n");
        fflush(stdout);
        Sleep(1 * 60 * 1000);
    } else {
        Sleep(wait_minutes * 60 * 1000);
    }

    printf("\x07\nTime to leave!\n");
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              13. ROT13                                    */
/* ========================================================================= */

int cmd_rot13(Shell *self, int argc, char **argv) {
    (void)self;
    int file_start = 1;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] != '-') { file_start = i; break; }
    }

    if (file_start >= argc) {
        char line[4096];
        while (fgets(line, sizeof(line), stdin)) {
            for (int i = 0; line[i]; i++) {
                char c = line[i];
                if (c >= 'a' && c <= 'z') c = 'a' + (c - 'a' + 13) % 26;
                else if (c >= 'A' && c <= 'Z') c = 'A' + (c - 'A' + 13) % 26;
                putchar(c);
            }
        }
    } else {
        for (int f = file_start; f < argc; f++) {
            FILE *fp = fopen(argv[f], "r");
            if (!fp) {
                fprintf(stderr, "rot13: %s: No such file or directory\n", argv[f]);
                continue;
            }
            char line[4096];
            while (fgets(line, sizeof(line), fp)) {
                for (int i = 0; line[i]; i++) {
                    char c = line[i];
                    if (c >= 'a' && c <= 'z') c = 'a' + (c - 'a' + 13) % 26;
                    else if (c >= 'A' && c <= 'Z') c = 'A' + (c - 'A' + 13) % 26;
                    putchar(c);
                }
            }
            fclose(fp);
        }
    }

    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              14. DEROFF                                   */
/* ========================================================================= */

int cmd_deroff(Shell *self, int argc, char **argv) {
    (void)self;
    bool word_mode = false; /* -w */
    int file_start = 1;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-w") == 0) word_mode = true;
        else if (argv[i][0] != '-') { file_start = i; break; }
    }

    FILE *fp = stdin;
    if (file_start < argc) {
        fp = fopen(argv[file_start], "r");
        if (!fp) {
            fprintf(stderr, "deroff: %s: Cannot open file\n", argv[file_start]);
            return 1;
        }
    }

    char line[4096];
    while (fgets(line, sizeof(line), fp)) {
        /* Skip troff / nroff command lines beginning with '.' or '\'' */
        if (line[0] == '.' || line[0] == '\'') continue;

        if (word_mode) {
            char *tok = strtok(line, " \t\r\n.,;:!?()[]\"'");
            while (tok) {
                if (isalpha((unsigned char)tok[0])) printf("%s\n", tok);
                tok = strtok(NULL, " \t\r\n.,;:!?()[]\"'");
            }
        } else {
            /* Strip \fB, \fI, \fR, etc. */
            for (int i = 0; line[i]; i++) {
                if (line[i] == '\\' && line[i + 1] == 'f') {
                    if (line[i + 2] == '\0') break;
                    i += 2; /* skip \fX */
                } else {
                    putchar(line[i]);
                }
            }
        }
    }

    if (fp != stdin) fclose(fp);
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              15. LOOKBIB                                  */
/* ========================================================================= */

int cmd_lookbib(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) {
        fprintf(stderr, "lookbib: usage: lookbib keyword [database ...]\n");
        return 1;
    }
    const char *keyword = argv[1];
    const char *db_file = (argc > 2) ? argv[2] : "biblio";

    FILE *fp = fopen(db_file, "r");
    if (!fp) {
        fprintf(stderr, "lookbib: %s: Cannot open database\n", db_file);
        return 1;
    }

    char *record = NULL;
    size_t record_len = 0;
    size_t record_cap = 0;
    char line[1024];
    bool in_match = false;

    while (fgets(line, sizeof(line), fp)) {
        if (line[0] == '\n' || (line[0] == '\r' && line[1] == '\n')) {
            if (in_match && record_len > 0) {
                printf("%s\n", record);
            }
            record_len = 0;
            if (record) record[0] = '\0';
            in_match = false;
            continue;
        }
        size_t line_len = strlen(line);
        if (record_len + line_len + 1 > record_cap) {
            size_t next_cap = record_cap ? record_cap : 1024;
            while (next_cap < record_len + line_len + 1) {
                if (next_cap > SIZE_MAX / 2) {
                    fprintf(stderr, "lookbib: record too large\n");
                    free(record);
                    fclose(fp);
                    return 1;
                }
                next_cap *= 2;
            }
            char *grown = (char *)realloc(record, next_cap);
            if (!grown) {
                fprintf(stderr, "lookbib: out of memory\n");
                free(record);
                fclose(fp);
                return 1;
            }
            record = grown;
            record_cap = next_cap;
        }
        memcpy(record + record_len, line, line_len + 1);
        record_len += line_len;
        if (strstr(line, keyword)) {
            in_match = true;
        }
    }
    if (in_match && record_len > 0) {
        printf("%s\n", record);
    }

    free(record);
    fclose(fp);
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              16. CHOP (BYTE SLICER)                       */
/* ========================================================================= */

int cmd_chop(Shell *self, int argc, char **argv) {
    (void)self;
    size_t chunk_size = 1024 * 1024; /* default 1MB */
    const char *prefix = "x";
    const char *in_file = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-b") == 0 && i + 1 < argc) {
            chunk_size = (size_t)strtoull(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "-p") == 0 && i + 1 < argc) {
            prefix = argv[++i];
        } else if (argv[i][0] != '-') {
            in_file = argv[i];
        }
    }

    if (chunk_size == 0) {
        fprintf(stderr, "chop: chunk size must be positive\n");
        return 1;
    }

    FILE *fp = stdin;
    if (in_file) {
        fp = fopen(in_file, "rb");
        if (!fp) {
            fprintf(stderr, "chop: %s: Cannot open file\n", in_file);
            return 1;
        }
    }

    unsigned char *buf = (unsigned char *)malloc(chunk_size);
    if (!buf) {
        if (fp != stdin) fclose(fp);
        return 1;
    }

    int part = 0;
    size_t n;
    int rc = 0;
    while ((n = fread(buf, 1, chunk_size, fp)) > 0) {
        char part_name[MAX_PATH];
        snprintf(part_name, sizeof(part_name), "%s%02d", prefix, part++);
        FILE *out_fp = fopen(part_name, "wb");
        if (!out_fp) {
            fprintf(stderr, "chop: %s: Cannot open output file\n", part_name);
            rc = 1;
            break;
        }
        if (fwrite(buf, 1, n, out_fp) != n || fclose(out_fp) != 0) {
            fprintf(stderr, "chop: %s: Write error\n", part_name);
            rc = 1;
            break;
        }
    }
    if (ferror(fp)) rc = 1;

    free(buf);
    if (fp != stdin) fclose(fp);
    fflush(stdout);
    return rc;
}

/* ========================================================================= */
/*                              17. SIGNIFY (VERIFY & SIGN)                  */
/* ========================================================================= */

static void sig_b64_encode(const uint8_t *in, size_t len, char *out, size_t out_sz) {
    static const char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t i = 0, o = 0;
    while (i < len && o + 4 < out_sz) {
        uint32_t v = (uint32_t)in[i++] << 16;
        int pad = 0;
        if (i < len) v |= (uint32_t)in[i++] << 8; else pad++;
        if (i < len) v |= (uint32_t)in[i++]; else pad++;
        out[o++] = tbl[(v >> 18) & 63];
        out[o++] = tbl[(v >> 12) & 63];
        out[o++] = (pad >= 2) ? '=' : tbl[(v >> 6) & 63];
        out[o++] = (pad >= 1) ? '=' : tbl[v & 63];
    }
    out[o] = '\0';
}

static int sig_b64_val(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

static bool sig_b64_decode(const char *in, uint8_t *out, size_t expected_len) {
    size_t o = 0;
    while (*in && *in != '\r' && *in != '\n') {
        int v[4];
        int pad = 0;
        for (int k = 0; k < 4; k++) {
            if (!in[k] || in[k] == '\r' || in[k] == '\n') return false;
            if (in[k] == '=') {
                v[k] = 0;
                pad++;
            } else {
                v[k] = sig_b64_val(in[k]);
                if (v[k] < 0) return false;
            }
        }
        if (o >= expected_len) return false;
        out[o++] = (uint8_t)((v[0] << 2) | (v[1] >> 4));
        if (pad < 2) {
            if (o >= expected_len) return false;
            out[o++] = (uint8_t)(((v[1] & 15) << 4) | (v[2] >> 2));
        }
        if (pad < 1) {
            if (o >= expected_len) return false;
            out[o++] = (uint8_t)(((v[2] & 3) << 6) | v[3]);
        }
        in += 4;
        if (pad > 0) break;
    }
    return o == expected_len;
}

static bool sig_read_file_bytes(const char *path, uint8_t **out_buf, size_t *out_len) {
    char win_path[MAX_PATH];
    path_to_win32(path, win_path, sizeof(win_path));
    FILE *f = fopen(win_path, "rb");
    if (!f) return false;
    if (_fseeki64(f, 0, SEEK_END) != 0) { fclose(f); return false; }
    long long sz = _ftelli64(f);
    if (sz < 0 || (unsigned long long)sz > SIZE_MAX - 1) { fclose(f); return false; }
    rewind(f);
    uint8_t *buf = (uint8_t *)malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return false; }
    size_t rd = (sz > 0) ? fread(buf, 1, (size_t)sz, f) : 0;
    fclose(f);
    if (rd != (size_t)sz) { free(buf); return false; }
    buf[rd] = '\0';
    *out_buf = buf;
    *out_len = rd;
    return true;
}

static bool sig_read_b64_record(const char *path, uint8_t *out, size_t expected_len) {
    char win_path[MAX_PATH];
    path_to_win32(path, win_path, sizeof(win_path));
    FILE *f = fopen(win_path, "rb");
    if (!f) return false;
    char line1[512], line2[512];
    bool ok = (fgets(line1, sizeof(line1), f) != NULL &&
               fgets(line2, sizeof(line2), f) != NULL);
    fclose(f);
    if (!ok || strncmp(line1, "untrusted comment:", 18) != 0) {
        SecureZeroMemory(line2, sizeof(line2));
        return false;
    }
    bool dec = sig_b64_decode(line2, out, expected_len) && out[0] == 'E' && out[1] == 'd';
    SecureZeroMemory(line2, sizeof(line2));
    return dec;
}

static bool sig_write_b64_record(const char *path, const char *comment,
                                 const uint8_t *data, size_t len) {
    char win_path[MAX_PATH];
    path_to_win32(path, win_path, sizeof(win_path));
    char b64[256];
    sig_b64_encode(data, len, b64, sizeof(b64));
    FILE *f = fopen(win_path, "wb");
    if (!f) return false;
    int w = fprintf(f, "untrusted comment: %s\n%s\n", comment, b64);
    bool closed = (fclose(f) == 0);
    return w > 0 && closed;
}

int cmd_signify(Shell *self, int argc, char **argv) {
    (void)self;
    bool verify_mode = false; /* -V */
    bool sign_mode = false;   /* -S */
    bool gen_mode = false;    /* -G */
    const char *pubkey = NULL;
    const char *seckey = NULL;
    const char *msgfile = NULL;
    const char *sigfile = NULL;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-V") == 0) verify_mode = true;
        else if (strcmp(arg, "-S") == 0) sign_mode = true;
        else if (strcmp(arg, "-G") == 0) gen_mode = true;
        else if (strcmp(arg, "-p") == 0 && i + 1 < argc) pubkey = argv[++i];
        else if (strcmp(arg, "-s") == 0 && i + 1 < argc) seckey = argv[++i];
        else if (strcmp(arg, "-m") == 0 && i + 1 < argc) msgfile = argv[++i];
        else if (strcmp(arg, "-x") == 0 && i + 1 < argc) sigfile = argv[++i];
    }

    if ((int)gen_mode + (int)sign_mode + (int)verify_mode != 1) {
        fprintf(stderr, "signify: usage: signify -S|-V|-G [-p pubkey] [-s seckey] [-m message] [-x sigfile]\n");
        return 1;
    }

    if (gen_mode) {
        if (!pubkey || !seckey) {
            fprintf(stderr, "signify: -G requires -p pubkey and -s seckey\n");
            return 1;
        }
        uint8_t seed[32], keynum[8], pk[32];
        HCRYPTPROV hProv = 0;
        if (!CryptAcquireContextA(&hProv, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT)) {
            fprintf(stderr, "signify: failed to acquire CSPRNG context\n");
            return 1;
        }
        bool rng_ok = CryptGenRandom(hProv, sizeof(seed), seed) &&
                      CryptGenRandom(hProv, sizeof(keynum), keynum);
        CryptReleaseContext(hProv, 0);
        if (!rng_ok) {
            fprintf(stderr, "signify: failed to generate random key material\n");
            return 1;
        }
        ed25519_derive_public(seed, pk);

        uint8_t pub_rec[42], sec_rec[74];
        pub_rec[0] = 'E'; pub_rec[1] = 'd';
        memcpy(pub_rec + 2, keynum, 8);
        memcpy(pub_rec + 10, pk, 32);

        sec_rec[0] = 'E'; sec_rec[1] = 'd';
        memcpy(sec_rec + 2, keynum, 8);
        memcpy(sec_rec + 10, seed, 32);
        memcpy(sec_rec + 42, pk, 32);

        if (!sig_write_b64_record(pubkey, "signify public key", pub_rec, sizeof(pub_rec)) ||
            !sig_write_b64_record(seckey, "signify secret key", sec_rec, sizeof(sec_rec))) {
            SecureZeroMemory(seed, sizeof(seed));
            SecureZeroMemory(sec_rec, sizeof(sec_rec));
            fprintf(stderr, "signify: failed to write key files\n");
            return 1;
        }
        SecureZeroMemory(seed, sizeof(seed));
        SecureZeroMemory(sec_rec, sizeof(sec_rec));
        return 0;
    }

    char default_sig[MAX_PATH];
    if (!sigfile && msgfile) {
        snprintf(default_sig, sizeof(default_sig), "%s.sig", msgfile);
        sigfile = default_sig;
    }

    if (sign_mode) {
        if (!seckey || !msgfile || !sigfile) {
            fprintf(stderr, "signify: -S requires -s seckey and -m message\n");
            return 1;
        }
        uint8_t sec_rec[74];
        if (!sig_read_b64_record(seckey, sec_rec, sizeof(sec_rec))) {
            fprintf(stderr, "signify: invalid or unreadable secret key: %s\n", seckey);
            return 1;
        }
        uint8_t *msg = NULL;
        size_t mlen = 0;
        if (!sig_read_file_bytes(msgfile, &msg, &mlen)) {
            SecureZeroMemory(sec_rec, sizeof(sec_rec));
            fprintf(stderr, "signify: cannot read message file: %s\n", msgfile);
            return 1;
        }
        uint8_t sig_rec[74];
        sig_rec[0] = 'E'; sig_rec[1] = 'd';
        memcpy(sig_rec + 2, sec_rec + 2, 8);
        ed25519_sign(msg, mlen, sec_rec + 10, sec_rec + 42, sig_rec + 10);
        SecureZeroMemory(sec_rec, sizeof(sec_rec));
        free(msg);

        if (!sig_write_b64_record(sigfile, "verify with public key", sig_rec, sizeof(sig_rec))) {
            fprintf(stderr, "signify: failed to write signature file: %s\n", sigfile);
            return 1;
        }
        return 0;
    }

    /* verify_mode */
    if (!pubkey || !msgfile || !sigfile) {
        fprintf(stderr, "signify: -V requires -p pubkey and -m message\n");
        return 1;
    }
    uint8_t pub_rec[42], sig_rec[74];
    if (!sig_read_b64_record(pubkey, pub_rec, sizeof(pub_rec))) {
        fprintf(stderr, "signify: invalid or unreadable public key: %s\n", pubkey);
        return 1;
    }
    if (!sig_read_b64_record(sigfile, sig_rec, sizeof(sig_rec))) {
        fprintf(stderr, "signify: invalid or unreadable signature: %s\n", sigfile);
        return 1;
    }
    if (memcmp(pub_rec + 2, sig_rec + 2, 8) != 0) {
        fprintf(stderr, "signify: key id mismatch\n");
        return 1;
    }
    uint8_t *msg = NULL;
    size_t mlen = 0;
    if (!sig_read_file_bytes(msgfile, &msg, &mlen)) {
        fprintf(stderr, "signify: cannot read message file: %s\n", msgfile);
        return 1;
    }
    bool verified = ed25519_verify(msg, mlen, pub_rec + 10, sig_rec + 10);
    free(msg);
    if (!verified) {
        fprintf(stderr, "signify: signature verification failed\n");
        return 1;
    }
    printf("Signature Verified\n");
    return 0;
}
