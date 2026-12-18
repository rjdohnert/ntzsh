/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "bsd_builtins.h"
#include "../core/shell.h"
#include "../path/path_utils.h"

#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdbool.h>

/* ========================================================================= */
/*                                1. CAT                                     */
/* ========================================================================= */

int cmd_cat(Shell *self, int argc, char **argv) {
    (void)self;
    bool num_lines = false;        /* -n */
    bool num_nonblank = false;     /* -b */
    bool squeeze_blank = false;    /* -s */
    bool show_ends = false;        /* -e / -E */
    bool show_tabs = false;        /* -t / -T */
    bool show_nonprint = false;    /* -v */

    char *files[128];
    int file_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '-' && arg[1] != '\0' && strcmp(arg, "-") != 0) {
            for (const char *c = arg + 1; *c; c++) {
                if (*c == 'n') num_lines = true;
                else if (*c == 'b') { num_nonblank = true; num_lines = true; }
                else if (*c == 's') squeeze_blank = true;
                else if (*c == 'e' || *c == 'E') { show_ends = true; show_nonprint = true; }
                else if (*c == 't' || *c == 'T') { show_tabs = true; show_nonprint = true; }
                else if (*c == 'v') show_nonprint = true;
                else if (*c == 'u') { /* unbuffered - default */ }
            }
        } else {
            if (file_count < 128) files[file_count++] = (char *)arg;
        }
    }

    if (file_count == 0) files[file_count++] = "-";

    int line_num = 1;
    bool last_was_blank = false;

    for (int f = 0; f < file_count; f++) {
        FILE *fp = (strcmp(files[f], "-") == 0) ? stdin : NULL;
        if (!fp) {
            char win32_path[MAX_PATH];
            path_to_win32(files[f], win32_path, sizeof(win32_path));
            fp = fopen(win32_path, "rb");
            if (!fp) {
                fprintf(stderr, "cat: %s: No such file or directory\n", files[f]);
                continue;
            }
        }

        int c;
        bool at_bol = true;
        while ((c = fgetc(fp)) != EOF) {
            if (c == '\r') {
                int next = fgetc(fp);
                if (next == '\n') {
                    c = '\n';
                } else {
                    if (next != EOF) ungetc(next, fp);
                }
            }
            if (at_bol) {
                bool is_blank = (c == '\n');
                if (squeeze_blank && is_blank && last_was_blank) {
                    continue;
                }
                last_was_blank = is_blank;
                if (num_lines && (!num_nonblank || !is_blank)) {
                    printf("%6d\t", line_num++);
                }
                at_bol = false;
            }
            if (c == '\n') {
                if (show_ends) putchar('$');
                putchar('\n');
                at_bol = true;
            } else {
                unsigned char uc = (unsigned char)c;
                if (uc == '\t' && show_tabs) {
                    printf("^I");
                } else if (show_nonprint && (uc < 32 || uc >= 127) && uc != '\t') {
                    if (uc < 32) printf("^%c", uc + '@');
                    else if (uc == 127) printf("^?");
                    else printf("M-^%c", (uc & 0x7F) + '@');
                } else {
                    putchar(uc);
                }
            }
        }

        if (fp != stdin) fclose(fp);
    }
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                                2. WC                                      */
/* ========================================================================= */

int cmd_wc(Shell *self, int argc, char **argv) {
    (void)self;
    bool count_lines = false;  /* -l */
    bool count_words = false;  /* -w */
    bool count_bytes = false;  /* -c */
    bool count_chars = false;  /* -m */

    char *files[128];
    int file_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '-' && arg[1] != '\0' && strcmp(arg, "-") != 0) {
            for (const char *c = arg + 1; *c; c++) {
                if (*c == 'l') count_lines = true;
                else if (*c == 'w') count_words = true;
                else if (*c == 'c') count_bytes = true;
                else if (*c == 'm') count_chars = true;
            }
        } else {
            if (file_count < 128) files[file_count++] = (char *)arg;
        }
    }

    if (!count_lines && !count_words && !count_bytes && !count_chars) {
        count_lines = count_words = count_bytes = true;
    }

    if (file_count == 0) files[file_count++] = "-";

    unsigned long long tot_l = 0, tot_w = 0, tot_c = 0;

    for (int f = 0; f < file_count; f++) {
        FILE *fp = (strcmp(files[f], "-") == 0) ? stdin : NULL;
        if (!fp) {
            char win32_path[MAX_PATH];
            path_to_win32(files[f], win32_path, sizeof(win32_path));
            fp = fopen(win32_path, "rb");
            if (!fp) {
                fprintf(stderr, "wc: %s: No such file or directory\n", files[f]);
                continue;
            }
        }

        unsigned long long lines = 0, words = 0, bytes = 0;
        bool in_word = false;
        int ch;

        while ((ch = fgetc(fp)) != EOF) {
            bytes++;
            if (ch == '\n') lines++;
            if (isspace(ch)) {
                in_word = false;
            } else if (!in_word) {
                in_word = true;
                words++;
            }
        }

        tot_l += lines;
        tot_w += words;
        tot_c += bytes;

        if (count_lines) printf("%8llu", lines);
        if (count_words) printf("%8llu", words);
        if (count_bytes || count_chars) printf("%8llu", bytes);
        if (strcmp(files[f], "-") != 0) printf(" %s", files[f]);
        printf("\n");

        if (fp != stdin) fclose(fp);
    }

    if (file_count > 1) {
        if (count_lines) printf("%8llu", tot_l);
        if (count_words) printf("%8llu", tot_w);
        if (count_bytes || count_chars) printf("%8llu", tot_c);
        printf(" total\n");
    }

    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                                3. HEAD                                    */
/* ========================================================================= */

int cmd_head(Shell *self, int argc, char **argv) {
    (void)self;
    long long max_lines = 10;
    long long max_bytes = -1;
    bool quiet = false;
    bool verbose = false;

    char *files[128];
    int file_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '-' && isdigit((unsigned char)arg[1])) {
            max_lines = _strtoi64(arg + 1, NULL, 10);
        } else if (arg[0] == '-' && arg[1] != '\0' && strcmp(arg, "-") != 0) {
            if (strcmp(arg, "-n") == 0 && i + 1 < argc) max_lines = _strtoi64(argv[++i], NULL, 10);
            else if (strcmp(arg, "-c") == 0 && i + 1 < argc) max_bytes = _strtoi64(argv[++i], NULL, 10);
            else if (strcmp(arg, "-q") == 0) quiet = true;
            else if (strcmp(arg, "-v") == 0) verbose = true;
        } else {
            if (file_count < 128) files[file_count++] = (char *)arg;
        }
    }

    if (file_count == 0) files[file_count++] = "-";
    bool print_headers = (file_count > 1 && !quiet) || verbose;

    for (int f = 0; f < file_count; f++) {
        FILE *fp = (strcmp(files[f], "-") == 0) ? stdin : NULL;
        if (!fp) {
            char win32_path[MAX_PATH];
            path_to_win32(files[f], win32_path, sizeof(win32_path));
            fp = fopen(win32_path, "rb");
            if (!fp) {
                fprintf(stderr, "head: %s: No such file or directory\n", files[f]);
                continue;
            }
        }

        if (print_headers) {
            if (f > 0) printf("\n");
            printf("==> %s <==\n", files[f]);
        }

        if (max_bytes >= 0) {
            long long read_b = 0;
            int ch;
            while (read_b < max_bytes && (ch = fgetc(fp)) != EOF) {
                putchar(ch);
                read_b++;
            }
        } else {
            long long cur_l = 0;
            char line[NTZSH_MAX_INPUT];
            while (cur_l < max_lines && fgets(line, sizeof(line), fp)) {
                fputs(line, stdout);
                cur_l++;
            }
        }

        if (fp != stdin) fclose(fp);
    }
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                                4. TAIL                                    */
/* ========================================================================= */

int cmd_tail(Shell *self, int argc, char **argv) {
    (void)self;
    long long max_lines = 10;
    long long max_bytes = -1;
    bool follow = false; /* -f */
    bool quiet = false;
    bool verbose = false;

    char *files[128];
    int file_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '-' && isdigit((unsigned char)arg[1])) {
            max_lines = _strtoi64(arg + 1, NULL, 10);
        } else if (arg[0] == '-' && arg[1] != '\0' && strcmp(arg, "-") != 0) {
            if (strcmp(arg, "-n") == 0 && i + 1 < argc) max_lines = _strtoi64(argv[++i], NULL, 10);
            else if (strcmp(arg, "-c") == 0 && i + 1 < argc) max_bytes = _strtoi64(argv[++i], NULL, 10);
            else if (strcmp(arg, "-f") == 0 || strcmp(arg, "-F") == 0) follow = true;
            else if (strcmp(arg, "-q") == 0) quiet = true;
            else if (strcmp(arg, "-v") == 0) verbose = true;
        } else {
            if (file_count < 128) files[file_count++] = (char *)arg;
        }
    }

    if (file_count == 0) files[file_count++] = "-";
    bool print_headers = (file_count > 1 && !quiet) || verbose;

    for (int f = 0; f < file_count; f++) {
        FILE *fp = (strcmp(files[f], "-") == 0) ? stdin : NULL;
        char win32_path[MAX_PATH];
        if (!fp) {
            path_to_win32(files[f], win32_path, sizeof(win32_path));
            fp = fopen(win32_path, (max_bytes >= 0) ? "rb" : "r");
            if (!fp) {
                fprintf(stderr, "tail: %s: No such file or directory\n", files[f]);
                continue;
            }
        }

        if (print_headers) {
            if (f > 0) printf("\n");
            printf("==> %s <==\n", files[f]);
        }

        char buf[NTZSH_MAX_INPUT];
        if (max_bytes >= 0) {
            if (fp != stdin) {
                _fseeki64(fp, 0, SEEK_END);
                long long sz = _ftelli64(fp);
                long long start_pos = sz > max_bytes ? sz - max_bytes : 0;
                _fseeki64(fp, start_pos, SEEK_SET);
                int ch;
                while ((ch = fgetc(fp)) != EOF) putchar(ch);
            } else if (max_bytes > 0) {
                size_t cap = (max_bytes > 16777216LL) ? 16777216U : (size_t)max_bytes;
                unsigned char *ring = (unsigned char *)malloc(cap);
                if (!ring) return 1;
                size_t idx = 0, count = 0;
                int ch;
                while ((ch = fgetc(fp)) != EOF) {
                    ring[idx] = (unsigned char)ch;
                    idx = (idx + 1) % cap;
                    if (count < cap) count++;
                }
                size_t start = (count < cap) ? 0 : idx;
                for (size_t i = 0; i < count; i++) {
                    putchar(ring[(start + i) % cap]);
                }
                free(ring);
            }
        } else if (max_lines == 0) {
            /* Print 0 lines */
        } else {
            /* Read lines into circular buffer */
            int cap = (max_lines > 0 && max_lines <= 1000000) ? (int)max_lines : (max_lines > 1000000 ? 1000000 : 10);
            char **ring = (char **)calloc((size_t)cap, sizeof(char *));
            if (!ring) { if (fp != stdin) fclose(fp); return 1; }
            int count = 0;
            int ring_idx = 0;

            while (fgets(buf, sizeof(buf), fp)) {
                if (ring[ring_idx]) free(ring[ring_idx]);
                ring[ring_idx] = _strdup(buf);
                ring_idx = (ring_idx + 1) % cap;
                if (count < cap) count++;
            }

            int start = (count < cap) ? 0 : ring_idx;
            for (int i = 0; i < count; i++) {
                int idx = (start + i) % cap;
                if (ring[idx]) {
                    fputs(ring[idx], stdout);
                    free(ring[idx]);
                }
            }
            free(ring);
        }
        fflush(stdout);

        /* Follow file mode (-f) */
        if (follow && fp != stdin) {
            while (self->running) {
                while (fgets(buf, sizeof(buf), fp)) {
                    fputs(buf, stdout);
                    fflush(stdout);
                }
                Sleep(200);
            }
        }

        if (fp != stdin) fclose(fp);
    }

    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                                5. TEE                                     */
/* ========================================================================= */

int cmd_tee(Shell *self, int argc, char **argv) {
    (void)self;
    bool append = false;
    FILE *out_fps[64];
    int out_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-a") == 0) append = true;
        else if (strcmp(arg, "-i") == 0) { /* Ignore SIGINT */ }
        else {
            if (out_count < 64) {
                char win32_path[MAX_PATH];
                path_to_win32(arg, win32_path, sizeof(win32_path));
                FILE *fp = fopen(win32_path, append ? "ab" : "wb");
                if (fp) out_fps[out_count++] = fp;
            }
        }
    }

    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), stdin)) > 0) {
        fwrite(buf, 1, n, stdout);
        for (int i = 0; i < out_count; i++) {
            fwrite(buf, 1, n, out_fps[i]);
        }
    }

    for (int i = 0; i < out_count; i++) fclose(out_fps[i]);
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                                6. CUT                                     */
/* ========================================================================= */

int cmd_cut(Shell *self, int argc, char **argv) {
    (void)self;
    char delim = '\t';
    int field_target = 0;
    bool char_mode = false;
    bool only_delimited = false; /* -s */

    char *files[64];
    int file_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strncmp(arg, "-d", 2) == 0) {
            if (arg[2] != '\0') delim = arg[2];
            else if (i + 1 < argc) delim = argv[++i][0];
        } else if (strncmp(arg, "-f", 2) == 0) {
            if (arg[2] != '\0') field_target = atoi(arg + 2);
            else if (i + 1 < argc) field_target = atoi(argv[++i]);
        } else if (strncmp(arg, "-c", 2) == 0 || strncmp(arg, "-b", 2) == 0) {
            char_mode = true;
            if (arg[2] != '\0') field_target = atoi(arg + 2);
            else if (i + 1 < argc) field_target = atoi(argv[++i]);
        } else if (strcmp(arg, "-s") == 0) {
            only_delimited = true;
        } else {
            if (file_count < 64) files[file_count++] = (char *)arg;
        }
    }

    if (field_target <= 0) {
        fprintf(stderr, "cut: you must specify a list of bytes, characters, or fields\n");
        return 1;
    }

    if (file_count == 0) files[file_count++] = "-";

    for (int f = 0; f < file_count; f++) {
        FILE *fp = (strcmp(files[f], "-") == 0) ? stdin : NULL;
        if (!fp) {
            char win32_path[MAX_PATH];
            path_to_win32(files[f], win32_path, sizeof(win32_path));
            fp = fopen(win32_path, "r");
            if (!fp) continue;
        }

        char line[NTZSH_MAX_INPUT];
        while (fgets(line, sizeof(line), fp)) {
            size_t len = strlen(line);
            if (len > 0 && line[len - 1] == '\n') line[--len] = '\0';
            if (len > 0 && line[len - 1] == '\r') line[--len] = '\0';

            if (char_mode) {
                if ((size_t)field_target <= len) {
                    putchar(line[field_target - 1]);
                }
                putchar('\n');
                continue;
            }

            if (delim == '\0') {
                fprintf(stderr, "cut: delimiter cannot be empty\n");
                if (fp != stdin) fclose(fp);
                return 1;
            }
            char *has_delim = strchr(line, delim);
            if (!has_delim) {
                if (!only_delimited) printf("%s\n", line);
                continue;
            }

            int cur_f = 1;
            char *start = line;
            while (*start) {
                char *sep = strchr(start, delim);
                if (cur_f == field_target) {
                    if (sep) *sep = '\0';
                    printf("%s\n", start);
                    break;
                }
                if (!sep) break;
                start = sep + 1;
                cur_f++;
            }
        }
        if (fp != stdin) fclose(fp);
    }

    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                                7. TR                                      */
/* ========================================================================= */

int cmd_tr(Shell *self, int argc, char **argv) {
    (void)self;
    bool complement = false; /* -c */
    bool delete_mode = false;/* -d */
    bool squeeze = false;    /* -s */

    const char *s1 = NULL;
    const char *s2 = NULL;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '-' && arg[1] != '\0') {
            for (const char *c = arg + 1; *c; c++) {
                if (*c == 'c' || *c == 'C') complement = true;
                else if (*c == 'd') delete_mode = true;
                else if (*c == 's') squeeze = true;
            }
        } else {
            if (!s1) s1 = arg;
            else if (!s2) s2 = arg;
        }
    }

    if (!s1) {
        fprintf(stderr, "usage: tr [-Ccdsu] string1 string2\n       tr [-Ccu] -d string1\n");
        return 1;
    }

    /* Expand character sets e.g. a-z, A-Z */
    unsigned char map[256];
    bool in_set1[256] = {0};

    for (int i = 0; i < 256; i++) map[i] = (unsigned char)i;

    const char *p = s1;
    size_t s1_idx = 0;
    unsigned char exp_s1[256];
    while (*p && s1_idx < 255) {
        if (p[1] == '-' && p[2] != '\0') {
            for (int ch = (unsigned char)p[0]; ch <= (unsigned char)p[2] && s1_idx < 255; ch++) {
                exp_s1[s1_idx++] = (unsigned char)ch;
                in_set1[ch] = true;
            }
            p += 3;
        } else {
            exp_s1[s1_idx++] = (unsigned char)*p;
            in_set1[(unsigned char)*p] = true;
            p++;
        }
    }
    exp_s1[s1_idx] = '\0';

    if (s2) {
        p = s2;
        size_t s2_idx = 0;
        unsigned char exp_s2[256];
        while (*p && s2_idx < 255) {
            if (p[1] == '-' && p[2] != '\0') {
                for (int ch = (unsigned char)p[0]; ch <= (unsigned char)p[2] && s2_idx < 255; ch++) {
                    exp_s2[s2_idx++] = (unsigned char)ch;
                }
                p += 3;
            } else {
                exp_s2[s2_idx++] = (unsigned char)*p;
                p++;
            }
        }
        exp_s2[s2_idx] = '\0';

        if (s2_idx > 0) {
            if (complement) {
                size_t k = 0;
                for (int c = 0; c < 256; c++) {
                    if (!in_set1[c]) {
                        unsigned char dst = (k < s2_idx) ? exp_s2[k] : exp_s2[s2_idx - 1];
                        map[c] = dst;
                        k++;
                    }
                }
            } else {
                for (size_t i = 0; i < s1_idx; i++) {
                    unsigned char dst = (i < s2_idx) ? exp_s2[i] : exp_s2[s2_idx - 1];
                    map[exp_s1[i]] = dst;
                }
            }
        }
    }

    int old_mode = _setmode(_fileno(stdin), _O_BINARY);
    int ch;
    int last_out = -1;
    while ((ch = fgetc(stdin)) != EOF) {
        unsigned char uc = (unsigned char)ch;
        bool match = complement ? !in_set1[uc] : in_set1[uc];

        if (delete_mode && match) continue;

        unsigned char out_c = map[uc];
        if (squeeze && out_c == last_out && match) continue;

        putchar(out_c);
        last_out = out_c;
    }
    if (old_mode != -1) _setmode(_fileno(stdin), old_mode);

    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                                8. SORT                                    */
/* ========================================================================= */

typedef struct SortOptions {
    bool reverse;
    bool numeric;
    bool ignore_case;
    bool unique;
    int key_field;
    char delim;
} SortOptions;

static const SortOptions *g_sort_opt = NULL;

static int sort_compare(const void *a, const void *b) {
    const char *sa = *(const char **)a;
    const char *sb = *(const char **)b;

    if (g_sort_opt->key_field > 1) {
        char sep = g_sort_opt->delim ? g_sort_opt->delim : ' ';
        for (int k = 1; k < g_sort_opt->key_field; k++) {
            const char *p1 = strchr(sa, sep);
            if (p1) sa = p1 + 1;
            const char *p2 = strchr(sb, sep);
            if (p2) sb = p2 + 1;
        }
    }

    int res = 0;
    if (g_sort_opt->numeric) {
        double d1 = strtod(sa, NULL);
        double d2 = strtod(sb, NULL);
        if (d1 < d2) res = -1;
        else if (d1 > d2) res = 1;
        else res = 0;
    } else if (g_sort_opt->ignore_case) {
        res = _stricmp(sa, sb);
    } else {
        res = strcoll(sa, sb);
    }

    return g_sort_opt->reverse ? -res : res;
}

int cmd_sort(Shell *self, int argc, char **argv) {
    (void)self;
    SortOptions opt;
    memset(&opt, 0, sizeof(opt));
    opt.key_field = 1;

    char *files[64];
    int file_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '-' && arg[1] != '\0') {
            for (const char *c = arg + 1; *c; c++) {
                if (*c == 'r') opt.reverse = true;
                else if (*c == 'n' || *c == 'g' || *c == 'h') opt.numeric = true;
                else if (*c == 'f') opt.ignore_case = true;
                else if (*c == 'u') opt.unique = true;
                else if (*c == 't') {
                    if (c[1] != '\0') { opt.delim = c[1]; break; }
                    else if (i + 1 < argc) { opt.delim = argv[++i][0]; break; }
                } else if (*c == 'k') {
                    if (c[1] != '\0') { opt.key_field = atoi(c + 1); break; }
                    else if (i + 1 < argc) { opt.key_field = atoi(argv[++i]); break; }
                }
            }
        } else {
            if (file_count < 64) files[file_count++] = (char *)arg;
        }
    }

    if (file_count == 0) files[file_count++] = "-";

    int capacity = 1024;
    char **lines = (char **)malloc((size_t)capacity * sizeof(char *));
    if (!lines) return 1;
    int line_count = 0;

    for (int f = 0; f < file_count; f++) {
        FILE *fp = (strcmp(files[f], "-") == 0) ? stdin : NULL;
        if (!fp) {
            char win32_path[MAX_PATH];
            path_to_win32(files[f], win32_path, sizeof(win32_path));
            fp = fopen(win32_path, "r");
            if (!fp) continue;
        }

        char buf[NTZSH_MAX_INPUT];
        while (fgets(buf, sizeof(buf), fp)) {
            size_t len = strlen(buf);
            if (len > 0 && buf[len - 1] == '\n') buf[--len] = '\0';
            if (len > 0 && buf[len - 1] == '\r') buf[--len] = '\0';

            if (line_count >= capacity) {
                if (capacity > INT_MAX / 2) break;
                int new_cap = capacity * 2;
                char **grown = (char **)realloc(lines, (size_t)new_cap * sizeof(char *));
                if (!grown) break;
                lines = grown;
                capacity = new_cap;
            }
            char *dup = _strdup(buf);
            if (!dup) break;
            lines[line_count++] = dup;
        }
        if (fp != stdin) fclose(fp);
    }

    g_sort_opt = &opt;
    qsort(lines, line_count, sizeof(char *), sort_compare);
    g_sort_opt = NULL;

    for (int i = 0; i < line_count; i++) {
        if (opt.unique && i > 0) {
            g_sort_opt = &opt;
            bool same = (sort_compare(&lines[i], &lines[i - 1]) == 0);
            g_sort_opt = NULL;
            if (same) {
                free(lines[i]);
                continue;
            }
        }
        printf("%s\n", lines[i]);
        free(lines[i]);
    }
    free(lines);
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                                9. UNIQ                                    */
/* ========================================================================= */

int cmd_uniq(Shell *self, int argc, char **argv) {
    (void)self;
    bool count_mode = false;  /* -c */
    bool dup_only = false;    /* -d */
    bool unique_only = false; /* -u */
    bool ignore_case = false; /* -i */

    const char *in_file = NULL;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '-' && arg[1] != '\0') {
            for (const char *c = arg + 1; *c; c++) {
                if (*c == 'c') count_mode = true;
                else if (*c == 'd') dup_only = true;
                else if (*c == 'u') unique_only = true;
                else if (*c == 'i') ignore_case = true;
            }
        } else if (!in_file) {
            in_file = arg;
        }
    }

    FILE *fp = (in_file && strcmp(in_file, "-") != 0) ? NULL : stdin;
    if (!fp) {
        char win32_path[MAX_PATH];
        path_to_win32(in_file, win32_path, sizeof(win32_path));
        fp = fopen(win32_path, "r");
        if (!fp) return 1;
    }

    char prev[NTZSH_MAX_INPUT] = {0};
    char cur[NTZSH_MAX_INPUT] = {0};
    int count = 0;

    while (fgets(cur, sizeof(cur), fp)) {
        size_t len = strlen(cur);
        if (len > 0 && cur[len - 1] == '\n') cur[--len] = '\0';
        if (len > 0 && cur[len - 1] == '\r') cur[--len] = '\0';

        if (count == 0) {
            strcpy(prev, cur);
            count = 1;
            continue;
        }

        bool match = ignore_case ? (_stricmp(prev, cur) == 0) : (strcmp(prev, cur) == 0);
        if (match) {
            count++;
        } else {
            bool print = true;
            if (dup_only && count < 2) print = false;
            if (unique_only && count > 1) print = false;

            if (print) {
                if (count_mode) printf("%7d %s\n", count, prev);
                else printf("%s\n", prev);
            }

            strcpy(prev, cur);
            count = 1;
        }
    }

    if (count > 0) {
        bool print = true;
        if (dup_only && count < 2) print = false;
        if (unique_only && count > 1) print = false;
        if (print) {
            if (count_mode) printf("%7d %s\n", count, prev);
            else printf("%s\n", prev);
        }
    }

    if (fp != stdin) fclose(fp);
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                          10. COMM, COLUMN, PASTE                          */
/* ========================================================================= */

int cmd_comm(Shell *self, int argc, char **argv) {
    (void)self;
    bool sup1 = false, sup2 = false, sup3 = false;
    const char *f1 = NULL;
    const char *f2 = NULL;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '-' && arg[1] != '\0' && isdigit((unsigned char)arg[1])) {
            for (const char *c = arg + 1; *c; c++) {
                if (*c == '1') sup1 = true;
                else if (*c == '2') sup2 = true;
                else if (*c == '3') sup3 = true;
            }
        } else if (!f1) f1 = arg;
        else if (!f2) f2 = arg;
    }

    if (!f1 || !f2) {
        fprintf(stderr, "usage: comm [-123] file1 file2\n");
        return 1;
    }

    FILE *fp1 = fopen(f1, "r");
    FILE *fp2 = fopen(f2, "r");
    if (!fp1 || !fp2) {
        if (fp1) fclose(fp1);
        if (fp2) fclose(fp2);
        return 1;
    }

    char l1[NTZSH_MAX_INPUT] = {0}, l2[NTZSH_MAX_INPUT] = {0};
    bool has1 = (fgets(l1, sizeof(l1), fp1) != NULL);
    bool has2 = (fgets(l2, sizeof(l2), fp2) != NULL);

    while (has1 || has2) {
        if (has1) { size_t n1 = strlen(l1); if (n1 > 0 && l1[n1 - 1] == '\n') l1[n1 - 1] = '\0'; }
        if (has2) { size_t n2 = strlen(l2); if (n2 > 0 && l2[n2 - 1] == '\n') l2[n2 - 1] = '\0'; }

        if (has1 && has2) {
            int cmp = strcmp(l1, l2);
            if (cmp < 0) {
                if (!sup1) printf("%s\n", l1);
                has1 = (fgets(l1, sizeof(l1), fp1) != NULL);
            } else if (cmp > 0) {
                if (!sup2) printf("\t%s\n", l2);
                has2 = (fgets(l2, sizeof(l2), fp2) != NULL);
            } else {
                if (!sup3) printf("\t\t%s\n", l1);
                has1 = (fgets(l1, sizeof(l1), fp1) != NULL);
                has2 = (fgets(l2, sizeof(l2), fp2) != NULL);
            }
        } else if (has1) {
            if (!sup1) printf("%s\n", l1);
            has1 = (fgets(l1, sizeof(l1), fp1) != NULL);
        } else {
            if (!sup2) printf("\t%s\n", l2);
            has2 = (fgets(l2, sizeof(l2), fp2) != NULL);
        }
    }

    fclose(fp1);
    fclose(fp2);
    fflush(stdout);
    return 0;
}

int cmd_column(Shell *self, int argc, char **argv) {
    (void)self;
    bool table_mode = false; /* -t */
    char delim = ' ';

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-t") == 0) table_mode = true;
        else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) delim = argv[++i][0];
    }

    char (*lines)[256] = malloc(1024 * sizeof(*lines));
    if (!lines) return 1;
    int line_count = 0;
    int col_widths[32] = {0};

    char buf[256];
    while (fgets(buf, sizeof(buf), stdin) && line_count < 1024) {
        size_t len = strlen(buf);
        if (len > 0 && buf[len - 1] == '\n') buf[--len] = '\0';
        if (len > 0 && buf[len - 1] == '\r') buf[--len] = '\0';
        strncpy(lines[line_count], buf, sizeof(lines[0]) - 1);
        lines[line_count][sizeof(lines[0]) - 1] = '\0';
        line_count++;

        if (table_mode) {
            char tmp[256];
            strcpy(tmp, buf);
            char sep_str[3];
            if (delim == ' ') { sep_str[0] = ' '; sep_str[1] = '\t'; sep_str[2] = '\0'; }
            else { sep_str[0] = delim; sep_str[1] = '\0'; }
            char *ctx = NULL;
            char *tok = strtok_s(tmp, sep_str, &ctx);
            int col = 0;
            while (tok && col < 32) {
                int w = (int)strlen(tok);
                if (w > col_widths[col]) col_widths[col] = w;
                col++;
                tok = strtok_s(NULL, sep_str, &ctx);
            }
        }
    }

    char sep_str[3];
    if (delim == ' ') { sep_str[0] = ' '; sep_str[1] = '\t'; sep_str[2] = '\0'; }
    else { sep_str[0] = delim; sep_str[1] = '\0'; }
    for (int i = 0; i < line_count; i++) {
        if (table_mode) {
            char *ctx = NULL;
            char *tok = strtok_s(lines[i], sep_str, &ctx);
            int col = 0;
            while (tok) {
                int w = (col < 32) ? col_widths[col] : 0;
                printf("%-*s  ", w, tok);
                col++;
                tok = strtok_s(NULL, sep_str, &ctx);
            }
            printf("\n");
        } else {
            printf("%s\n", lines[i]);
        }
    }
    free(lines);
    fflush(stdout);
    return 0;
}

int cmd_paste(Shell *self, int argc, char **argv) {
    (void)self;
    char delim = '\t';
    char *files[64];
    int file_count = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-d") == 0 && i + 1 < argc) delim = argv[++i][0];
        else if (file_count < 64) files[file_count++] = argv[i];
    }

    if (file_count < 1) return 0;
    FILE *fps[64];
    for (int i = 0; i < file_count; i++) {
        char wpath[MAX_PATH];
        path_to_win32(files[i], wpath, sizeof(wpath));
        fps[i] = (strcmp(files[i], "-") == 0) ? stdin : fopen(wpath, "r");
    }

    while (1) {
        bool active = false;
        char row[64][512];
        for (int i = 0; i < file_count; i++) {
            row[i][0] = '\0';
            if (fps[i] && fgets(row[i], sizeof(row[i]), fps[i])) {
                active = true;
                size_t len = strlen(row[i]);
                if (len > 0 && row[i][len - 1] == '\n') row[i][--len] = '\0';
                if (len > 0 && row[i][len - 1] == '\r') row[i][--len] = '\0';
            }
        }
        if (!active) break;
        for (int i = 0; i < file_count; i++) {
            printf("%s", row[i]);
            if (i < file_count - 1) putchar(delim);
            else putchar('\n');
        }
    }

    for (int i = 0; i < file_count; i++) if (fps[i] && fps[i] != stdin) fclose(fps[i]);
    fflush(stdout);
    return 0;
}

int cmd_fold(Shell *self, int argc, char **argv) {
    (void)self;
    int width = 80;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-w") == 0 && i + 1 < argc) width = atoi(argv[++i]);
    }
    if (width <= 0) {
        fprintf(stderr, "fold: invalid width\n");
        return 1;
    }

    int col = 0;
    int ch;
    while ((ch = fgetc(stdin)) != EOF) {
        if (ch == '\n') {
            putchar('\n');
            col = 0;
        } else {
            putchar(ch);
            col++;
            if (col >= width) {
                putchar('\n');
                col = 0;
            }
        }
    }
    fflush(stdout);
    return 0;
}

int cmd_expand(Shell *self, int argc, char **argv) {
    (void)self;
    (void)argc;
    (void)argv;
    int col = 0;
    int ch;
    while ((ch = fgetc(stdin)) != EOF) {
        if (ch == '\t') {
            int spaces = 8 - (col % 8);
            for (int s = 0; s < spaces; s++) putchar(' ');
            col += spaces;
        } else if (ch == '\n') {
            putchar('\n');
            col = 0;
        } else {
            putchar(ch);
            col++;
        }
    }
    fflush(stdout);
    return 0;
}

int cmd_unexpand(Shell *self, int argc, char **argv) {
    (void)self;
    bool all_blanks = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-a") == 0) all_blanks = true;
    }
    int col = 0;
    int pending_spaces = 0;
    bool leading = true;
    int ch;
    while ((ch = fgetc(stdin)) != EOF) {
        if (ch == ' ' && (leading || all_blanks)) {
            pending_spaces++;
            col++;
            if (col % 8 == 0) {
                putchar('\t');
                pending_spaces = 0;
            }
        } else {
            while (pending_spaces > 0) {
                putchar(' ');
                pending_spaces--;
            }
            if (ch == '\t') {
                putchar('\t');
                col = (col + 8) & ~7;
            } else if (ch == '\n') {
                putchar('\n');
                col = 0;
                leading = true;
            } else {
                putchar(ch);
                col++;
                leading = false;
            }
        }
    }
    while (pending_spaces > 0) {
        putchar(' ');
        pending_spaces--;
    }
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                       19. DOS2UNIX & UNIX2DOS                             */
/* ========================================================================= */

typedef struct {
    bool keep_date;   /* -k, --keepdate */
    bool quiet;       /* -q, --quiet */
    bool verbose;     /* -v, --verbose */
    bool force;       /* -f, --force */
    bool safe;        /* -s, --safe (default true) */
    bool add_bom;     /* -m, --add-bom */
    bool remove_bom;  /* -r, --remove-bom */
    bool new_file;    /* -n, --newfile */
    int mode;         /* 0: dos2unix, 1: unix2dos, 2: mac2unix, 3: unix2mac */
} D2UOptions;

static bool d2u_is_binary_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    unsigned char buf[4096];
    size_t n = fread(buf, 1, sizeof(buf), f);
    fclose(f);
    for (size_t i = 0; i < n; i++) {
        if (buf[i] == 0) return true;
    }
    return false;
}

static bool d2u_convert_stream(FILE *in, FILE *out, const D2UOptions *opts) {
    /* Check BOM */
    int b1 = fgetc(in);
    if (b1 == 0xEF) {
        int b2 = fgetc(in);
        if (b2 == 0xBB) {
            int b3 = fgetc(in);
            if (b3 == 0xBF) {
                /* Input has UTF-8 BOM */
                if (!opts->remove_bom) {
                    /* Preserve BOM */
                    fputc(0xEF, out);
                    fputc(0xBB, out);
                    fputc(0xBF, out);
                }
            } else {
                if (opts->add_bom) { fputc(0xEF, out); fputc(0xBB, out); fputc(0xBF, out); }
                fputc(b1, out); fputc(b2, out); if (b3 != EOF) fputc(b3, out);
            }
        } else {
            if (opts->add_bom) { fputc(0xEF, out); fputc(0xBB, out); fputc(0xBF, out); }
            fputc(b1, out); if (b2 != EOF) fputc(b2, out);
        }
    } else {
        if (opts->add_bom) {
            fputc(0xEF, out);
            fputc(0xBB, out);
            fputc(0xBF, out);
        }
        if (b1 != EOF) {
            ungetc(b1, in);
        }
    }

    int ch;
    if (opts->mode == 0 || opts->mode == 2) {
        /* dos2unix or mac2unix: convert CRLF and CR to LF */
        while ((ch = fgetc(in)) != EOF) {
            if (ch == '\r') {
                int next = fgetc(in);
                if (next == '\n') {
                    fputc('\n', out);
                } else {
                    fputc('\n', out);
                    if (next != EOF) ungetc(next, in);
                }
            } else {
                fputc(ch, out);
            }
        }
    } else if (opts->mode == 1) {
        /* unix2dos: convert LF and isolated CR to CRLF; keep existing CRLF intact */
        while ((ch = fgetc(in)) != EOF) {
            if (ch == '\r') {
                int next = fgetc(in);
                if (next == '\n') {
                    fputc('\r', out);
                    fputc('\n', out);
                } else {
                    fputc('\r', out);
                    fputc('\n', out);
                    if (next != EOF) ungetc(next, in);
                }
            } else if (ch == '\n') {
                fputc('\r', out);
                fputc('\n', out);
            } else {
                fputc(ch, out);
            }
        }
    } else if (opts->mode == 3) {
        /* unix2mac: convert LF and CRLF to CR */
        while ((ch = fgetc(in)) != EOF) {
            if (ch == '\r') {
                int next = fgetc(in);
                if (next == '\n') {
                    fputc('\r', out);
                } else {
                    fputc('\r', out);
                    if (next != EOF) ungetc(next, in);
                }
            } else if (ch == '\n') {
                fputc('\r', out);
            } else {
                fputc(ch, out);
            }
        }
    }
    return true;
}

static int d2u_process_file(const char *src_path, const char *dst_path, const D2UOptions *opts, const char *cmd_name) {
    char win_src[MAX_PATH];
    path_to_win32(src_path, win_src, sizeof(win_src));

    DWORD attr = GetFileAttributesA(win_src);
    if (attr == INVALID_FILE_ATTRIBUTES) {
        if (!opts->quiet) fprintf(stderr, "%s: %s: No such file or directory\n", cmd_name, src_path);
        return 1;
    }
    if (attr & FILE_ATTRIBUTE_DIRECTORY) {
        if (!opts->quiet) fprintf(stderr, "%s: %s: Is a directory\n", cmd_name, src_path);
        return 1;
    }

    if (opts->safe && !opts->force) {
        if (d2u_is_binary_file(win_src)) {
            if (!opts->quiet) fprintf(stderr, "%s: Skipping binary file %s\n", cmd_name, src_path);
            return 0;
        }
    }

    char win_dst[MAX_PATH];
    char temp_dst[MAX_PATH];
    bool in_place = (dst_path == NULL || strcmp(src_path, dst_path) == 0);

    if (in_place) {
        strncpy(win_dst, win_src, sizeof(win_dst) - 1);
        win_dst[sizeof(win_dst) - 1] = '\0';
    } else {
        path_to_win32(dst_path, win_dst, sizeof(win_dst));
    }

    FILE *fin = fopen(win_src, "rb");
    if (!fin) {
        if (!opts->quiet) fprintf(stderr, "%s: %s: Permission denied\n", cmd_name, src_path);
        return 1;
    }

    FILE *fout = path_create_temp_file(win_dst, temp_dst, sizeof(temp_dst), "wb");
    if (!fout) {
        fclose(fin);
        if (!opts->quiet) fprintf(stderr, "%s: Failed to create temporary file for %s\n", cmd_name, src_path);
        return 1;
    }

    FILETIME ftCreate, ftAccess, ftWrite;
    bool has_times = false;
    if (opts->keep_date) {
        HANDLE hSrc = (HANDLE)_get_osfhandle(_fileno(fin));
        if (hSrc != INVALID_HANDLE_VALUE) {
            has_times = GetFileTime(hSrc, &ftCreate, &ftAccess, &ftWrite);
        }
    }

    if (opts->verbose) {
        printf("%s: converting file %s to %s format...\n",
               cmd_name, src_path,
               (opts->mode == 0 || opts->mode == 2) ? "Unix" : (opts->mode == 1 ? "DOS" : "Mac"));
    }

    d2u_convert_stream(fin, fout, opts);
    bool io_err = (ferror(fin) != 0 || ferror(fout) != 0);

    if (has_times) {
        HANDLE hDst = (HANDLE)_get_osfhandle(_fileno(fout));
        if (hDst != INVALID_HANDLE_VALUE) {
            SetFileTime(hDst, &ftCreate, &ftAccess, &ftWrite);
        }
    }

    fclose(fin);
    if (fclose(fout) != 0) io_err = true;
    if (io_err) {
        DeleteFileA(temp_dst);
        return 1;
    }

    if (!MoveFileExA(temp_dst, win_dst, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        if (!opts->quiet) fprintf(stderr, "%s: Could not replace %s\n", cmd_name, win_dst);
        DeleteFileA(temp_dst);
        return 1;
    }

    if (in_place) {
        SetFileAttributesA(win_dst, attr);
    }

    return 0;
}

static int d2u_main(int argc, char **argv, int mode, const char *cmd_name) {
    D2UOptions opts;
    memset(&opts, 0, sizeof(opts));
    opts.safe = true;
    opts.mode = mode;

    char *files[256];
    int file_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-k") == 0 || strcmp(arg, "--keepdate") == 0) {
            opts.keep_date = true;
        } else if (strcmp(arg, "-q") == 0 || strcmp(arg, "--quiet") == 0) {
            opts.quiet = true;
        } else if (strcmp(arg, "-v") == 0 || strcmp(arg, "--verbose") == 0) {
            opts.verbose = true;
        } else if (strcmp(arg, "-f") == 0 || strcmp(arg, "--force") == 0) {
            opts.force = true;
            opts.safe = false;
        } else if (strcmp(arg, "-s") == 0 || strcmp(arg, "--safe") == 0) {
            opts.safe = true;
            opts.force = false;
        } else if (strcmp(arg, "-m") == 0 || strcmp(arg, "--add-bom") == 0) {
            opts.add_bom = true;
            opts.remove_bom = false;
        } else if (strcmp(arg, "-r") == 0 || strcmp(arg, "--remove-bom") == 0) {
            opts.remove_bom = true;
            opts.add_bom = false;
        } else if (strcmp(arg, "-n") == 0 || strcmp(arg, "--newfile") == 0) {
            opts.new_file = true;
        } else if (strcmp(arg, "-o") == 0 || strcmp(arg, "--oldfile") == 0) {
            opts.new_file = false;
        } else if (strcmp(arg, "--help") == 0 || strcmp(arg, "-h") == 0) {
            printf("Usage: %s [options] [-o file ...] [-n infile outfile ...]\n"
                   "  -k, --keepdate    keep output file date\n"
                   "  -q, --quiet       quiet mode, suppress all warnings\n"
                   "  -v, --verbose     verbose operation\n"
                   "  -f, --force       force conversion of binary files\n"
                   "  -s, --safe        skip binary files (default)\n"
                   "  -m, --add-bom     add UTF-8 Byte Order Mark\n"
                   "  -r, --remove-bom  remove UTF-8 Byte Order Mark\n"
                   "  -n, --newfile     write to new file (takes infile outfile)\n"
                   "  -o, --oldfile     write in place (default)\n", cmd_name);
            return 0;
        } else if (arg[0] == '-' && arg[1] != '\0' && strcmp(arg, "-") != 0) {
            for (const char *c = arg + 1; *c; c++) {
                if (*c == 'k') opts.keep_date = true;
                else if (*c == 'q') opts.quiet = true;
                else if (*c == 'v') opts.verbose = true;
                else if (*c == 'f') { opts.force = true; opts.safe = false; }
                else if (*c == 's') { opts.safe = true; opts.force = false; }
                else if (*c == 'm') { opts.add_bom = true; opts.remove_bom = false; }
                else if (*c == 'r') { opts.remove_bom = true; opts.add_bom = false; }
                else if (*c == 'n') opts.new_file = true;
                else if (*c == 'o') opts.new_file = false;
            }
        } else {
            if (file_count < 256) files[file_count++] = (char *)arg;
        }
    }

    if (file_count == 0 || (file_count == 1 && strcmp(files[0], "-") == 0)) {
        int old_in = _setmode(_fileno(stdin), _O_BINARY);
        int old_out = _setmode(_fileno(stdout), _O_BINARY);
        d2u_convert_stream(stdin, stdout, &opts);
        fflush(stdout);
        if (old_in != -1) _setmode(_fileno(stdin), old_in);
        if (old_out != -1) _setmode(_fileno(stdout), old_out);
        return 0;
    }

    int ret = 0;
    if (opts.new_file) {
        if (file_count % 2 != 0) {
            fprintf(stderr, "%s: --newfile requires pairs of infile and outfile\n", cmd_name);
            return 1;
        }
        for (int i = 0; i < file_count; i += 2) {
            int r = d2u_process_file(files[i], files[i + 1], &opts, cmd_name);
            if (r != 0) ret = r;
        }
    } else {
        for (int i = 0; i < file_count; i++) {
            int r = d2u_process_file(files[i], NULL, &opts, cmd_name);
            if (r != 0) ret = r;
        }
    }
    return ret;
}

int cmd_dos2unix(Shell *self, int argc, char **argv) {
    (void)self;
    int mode = 0;
    if (argc > 0 && argv[0] && _stricmp(argv[0], "mac2unix") == 0) mode = 2;
    return d2u_main(argc, argv, mode, (mode == 2) ? "mac2unix" : "dos2unix");
}

int cmd_unix2dos(Shell *self, int argc, char **argv) {
    (void)self;
    int mode = 1;
    if (argc > 0 && argv[0] && _stricmp(argv[0], "unix2mac") == 0) mode = 3;
    return d2u_main(argc, argv, mode, (mode == 3) ? "unix2mac" : "unix2dos");
}
