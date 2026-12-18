/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "bsd_builtins.h"
#include "../core/shell.h"
#include "../path/path_utils.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>

/* ========================================================================= */
/*                          1. HEXDUMP / HD                                  */
/* ========================================================================= */

int cmd_hexdump(Shell *self, int argc, char **argv) {
    (void)self;
    bool canonical = false; /* -C */
    bool two_byte_dec = false; /* -d */
    bool two_byte_oct = false; /* -o */
    bool two_byte_hex = false; /* -x */
    long long length_limit = -1; /* -n */
    long long skip_bytes = 0;   /* -s */

    if (argc > 0 && _stricmp(argv[0], "hd") == 0) {
        canonical = true;
    }

    char *files[64];
    int file_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '-' && arg[1] != '\0') {
            if (strcmp(arg, "-C") == 0) canonical = true;
            else if (strcmp(arg, "-d") == 0) two_byte_dec = true;
            else if (strcmp(arg, "-o") == 0) two_byte_oct = true;
            else if (strcmp(arg, "-x") == 0) two_byte_hex = true;
            else if (strcmp(arg, "-n") == 0 && i + 1 < argc) {
                length_limit = _strtoi64(argv[++i], NULL, 10);
                if (length_limit < 0) length_limit = 0;
            }
            else if (strcmp(arg, "-s") == 0 && i + 1 < argc) {
                skip_bytes = _strtoi64(argv[++i], NULL, 10);
                if (skip_bytes < 0) skip_bytes = 0;
            }
        } else {
            if (file_count < 64) files[file_count++] = (char *)arg;
        }
    }

    if (!canonical && !two_byte_dec && !two_byte_oct && !two_byte_hex) {
        canonical = true; /* Default to canonical hex+ASCII like BSD hd/hexdump -C */
    }

    if (file_count == 0) files[file_count++] = "-";

    for (int f = 0; f < file_count; f++) {
        FILE *fp = (strcmp(files[f], "-") == 0) ? stdin : NULL;
        if (!fp) {
            char win32_path[MAX_PATH];
            path_to_win32(files[f], win32_path, sizeof(win32_path));
            fp = fopen(win32_path, "rb");
            if (!fp) {
                fprintf(stderr, "hexdump: %s: No such file or directory\n", files[f]);
                continue;
            }
        }

        if (skip_bytes > 0 && fp != stdin) {
            _fseeki64(fp, skip_bytes, SEEK_SET);
        } else if (skip_bytes > 0) {
            for (long long s = 0; s < skip_bytes && fgetc(fp) != EOF; s++);
        }

        unsigned char buf[16];
        long long offset = skip_bytes;
        long long total_read = 0;

        while (true) {
            int to_read = 16;
            if (length_limit >= 0 && (total_read + to_read > length_limit)) {
                to_read = (int)(length_limit - total_read);
            }
            if (to_read <= 0) break;

            size_t n = fread(buf, 1, to_read, fp);
            if (n == 0) break;

            total_read += n;

            if (canonical) {
                /* Format: 00000000  00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f  |................| */
                printf("%08llx  ", offset);
                for (size_t i = 0; i < 16; i++) {
                    if (i == 8) printf(" ");
                    if (i < n) printf("%02x ", buf[i]);
                    else printf("   ");
                }
                printf(" |");
                for (size_t i = 0; i < n; i++) {
                    putchar((buf[i] >= 32 && buf[i] <= 126) ? buf[i] : '.');
                }
                printf("|\n");
            } else if (two_byte_hex) {
                printf("%07llx", offset);
                for (size_t i = 0; i < n; i += 2) {
                    uint16_t val = buf[i];
                    if (i + 1 < n) val |= (uint16_t)buf[i + 1] << 8;
                    printf("    %04x", val);
                }
                printf("\n");
            } else if (two_byte_dec) {
                printf("%07llx", offset);
                for (size_t i = 0; i < n; i += 2) {
                    uint16_t val = buf[i];
                    if (i + 1 < n) val |= (uint16_t)buf[i + 1] << 8;
                    printf("  %05u", val);
                }
                printf("\n");
            } else if (two_byte_oct) {
                printf("%07llx", offset);
                for (size_t i = 0; i < n; i += 2) {
                    uint16_t val = buf[i];
                    if (i + 1 < n) val |= (uint16_t)buf[i + 1] << 8;
                    printf(" %06o", val);
                }
                printf("\n");
            }

            offset += n;
            if (n < 16) break;
        }

        if (total_read > 0) {
            printf("%08llx\n", offset);
        }

        if (fp != stdin) fclose(fp);
    }

    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                          2. STRINGS                                       */
/* ========================================================================= */

int cmd_strings(Shell *self, int argc, char **argv) {
    (void)self;
    int min_len = 4;
    char radix_format = '\0'; /* 'd', 'o', 'x' */

    char *files[64];
    int file_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '-' && isdigit((unsigned char)arg[1])) {
            min_len = atoi(arg + 1);
        } else if (arg[0] == '-' && arg[1] != '\0') {
            if (strcmp(arg, "-n") == 0 && i + 1 < argc) min_len = atoi(argv[++i]);
            else if (strcmp(arg, "-a") == 0) { /* Entire file (default) */ }
            else if (strcmp(arg, "-o") == 0) radix_format = 'o';
            else if (strcmp(arg, "-t") == 0 && i + 1 < argc) {
                radix_format = argv[++i][0];
            }
        } else {
            if (file_count < 64) files[file_count++] = (char *)arg;
        }
    }

    if (min_len <= 0) min_len = 4;
    if (file_count == 0) files[file_count++] = "-";

    for (int f = 0; f < file_count; f++) {
        FILE *fp = (strcmp(files[f], "-") == 0) ? stdin : NULL;
        if (!fp) {
            char win32_path[MAX_PATH];
            path_to_win32(files[f], win32_path, sizeof(win32_path));
            fp = fopen(win32_path, "rb");
            if (!fp) {
                fprintf(stderr, "strings: %s: No such file or directory\n", files[f]);
                continue;
            }
        }

        char cur_str[4096];
        int cur_len = 0;
        long long str_start = 0;
        long long cur_pos = 0;

        unsigned char in_buf[8192];
        size_t nread;
        while ((nread = fread(in_buf, 1, sizeof(in_buf), fp)) > 0) {
            for (size_t b = 0; b < nread; b++) {
                unsigned char ch = in_buf[b];
                if ((ch >= 32 && ch <= 126) || ch == '\t') {
                    if (cur_len == 0) str_start = cur_pos;
                    if (cur_len < (int)sizeof(cur_str) - 1) {
                        cur_str[cur_len++] = (char)ch;
                    }
                } else {
                    if (cur_len >= min_len) {
                        cur_str[cur_len] = '\0';
                        if (radix_format == 'o') printf("%7llo %s\n", str_start, cur_str);
                        else if (radix_format == 'd') printf("%7lld %s\n", str_start, cur_str);
                        else if (radix_format == 'x') printf("%7llx %s\n", str_start, cur_str);
                        else printf("%s\n", cur_str);
                    }
                    cur_len = 0;
                }
                cur_pos++;
            }
        }

        if (cur_len >= min_len) {
            cur_str[cur_len] = '\0';
            if (radix_format == 'o') printf("%7llo %s\n", str_start, cur_str);
            else if (radix_format == 'd') printf("%7lld %s\n", str_start, cur_str);
            else if (radix_format == 'x') printf("%7llx %s\n", str_start, cur_str);
            else printf("%s\n", cur_str);
        }

        if (fp != stdin) fclose(fp);
    }

    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                          3. BASE64                                        */
/* ========================================================================= */

static const char b64_table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static int b64_val(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

int cmd_base64(Shell *self, int argc, char **argv) {
    (void)self;
    bool decode = false;
    int wrap_cols = 76;
    const char *in_file = NULL;
    const char *out_file = NULL;

    if (argc > 0 && (_stricmp(argv[0], "b64decode") == 0)) {
        decode = true;
    }

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-d") == 0 || strcmp(arg, "-D") == 0 || strcmp(arg, "--decode") == 0) decode = true;
        else if (strcmp(arg, "-e") == 0 || strcmp(arg, "--encode") == 0) decode = false;
        else if (strcmp(arg, "-b") == 0 && i + 1 < argc) wrap_cols = atoi(argv[++i]);
        else if (strcmp(arg, "-i") == 0 && i + 1 < argc) in_file = argv[++i];
        else if (strcmp(arg, "-o") == 0 && i + 1 < argc) out_file = argv[++i];
        else if (arg[0] != '-' && !in_file) in_file = arg;
    }

    FILE *in = stdin;
    if (in_file && strcmp(in_file, "-") != 0) {
        char win32_path[MAX_PATH];
        path_to_win32(in_file, win32_path, sizeof(win32_path));
        in = fopen(win32_path, decode ? "r" : "rb");
        if (!in) {
            fprintf(stderr, "base64: %s: No such file or directory\n", in_file);
            return 1;
        }
    }

    FILE *out = stdout;
    if (out_file) {
        char win32_path[MAX_PATH];
        path_to_win32(out_file, win32_path, sizeof(win32_path));
        out = fopen(win32_path, decode ? "wb" : "w");
        if (!out) {
            fprintf(stderr, "base64: %s: cannot open for writing\n", out_file);
            if (in != stdin) fclose(in);
            return 1;
        }
    }

    if (decode) {
        int quad[4];
        int count = 0;
        int ch;
        while ((ch = fgetc(in)) != EOF) {
            if (isspace((unsigned char)ch) || ch == '\r' || ch == '\n') continue;
            int v = b64_val((char)ch);
            if (ch == '=') v = 0;
            if (v < 0) continue;
            quad[count++] = (ch == '=') ? -2 : v;
            if (count == 4) {
                if (quad[0] < 0 || quad[1] < 0 || (quad[2] == -2 && quad[3] != -2)) {
                    count = 0;
                    continue;
                }
                unsigned char b0 = (unsigned char)((quad[0] << 2) | ((quad[1] & 0x30) >> 4));
                fputc(b0, out);
                if (quad[2] != -2) {
                    unsigned char b1 = (unsigned char)(((quad[1] & 0x0f) << 4) | ((quad[2] & 0x3c) >> 2));
                    fputc(b1, out);
                }
                if (quad[2] != -2 && quad[3] != -2) {
                    unsigned char b2 = (unsigned char)(((quad[2] & 0x03) << 6) | quad[3]);
                    fputc(b2, out);
                }
                count = 0;
            }
        }
    } else {
        unsigned char in_buf[3];
        int col = 0;
        size_t n;
        while ((n = fread(in_buf, 1, 3, in)) > 0) {
            char out_chars[4];
            out_chars[0] = b64_table[(in_buf[0] >> 2) & 0x3F];
            if (n == 1) {
                out_chars[1] = b64_table[(in_buf[0] & 0x03) << 4];
                out_chars[2] = '=';
                out_chars[3] = '=';
            } else if (n == 2) {
                out_chars[1] = b64_table[((in_buf[0] & 0x03) << 4) | ((in_buf[1] >> 4) & 0x0F)];
                out_chars[2] = b64_table[(in_buf[1] & 0x0F) << 2];
                out_chars[3] = '=';
            } else {
                out_chars[1] = b64_table[((in_buf[0] & 0x03) << 4) | ((in_buf[1] >> 4) & 0x0F)];
                out_chars[2] = b64_table[((in_buf[1] & 0x0F) << 2) | ((in_buf[2] >> 6) & 0x03)];
                out_chars[3] = b64_table[in_buf[2] & 0x3F];
            }

            for (int k = 0; k < 4; k++) {
                fputc(out_chars[k], out);
                col++;
                if (wrap_cols > 0 && col >= wrap_cols) {
                    fputc('\n', out);
                    col = 0;
                }
            }
        }
        if (wrap_cols > 0 && col > 0) fputc('\n', out);
    }

    if (in != stdin) fclose(in);
    if (out != stdout) fclose(out);
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                          4. SPLIT                                         */
/* ========================================================================= */

int cmd_split(Shell *self, int argc, char **argv) {
    (void)self;
    long long line_limit = -1;
    long long byte_limit = -1;
    int suffix_len = 2;
    bool numeric_suffix = false;
    const char *in_file = NULL;
    const char *prefix = "x";

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-l") == 0 && i + 1 < argc) {
            line_limit = _strtoi64(argv[++i], NULL, 10);
        } else if (strcmp(arg, "-b") == 0 && i + 1 < argc) {
            const char *sz = argv[++i];
            byte_limit = _strtoi64(sz, NULL, 10);
            size_t slen = strlen(sz);
            if (slen > 0) {
                char u = (char)tolower((unsigned char)sz[slen - 1]);
                if (u == 'k') byte_limit *= 1024ULL;
                else if (u == 'm') byte_limit *= 1024ULL * 1024ULL;
                else if (u == 'g') byte_limit *= 1024ULL * 1024ULL * 1024ULL;
            }
        } else if (strcmp(arg, "-a") == 0 && i + 1 < argc) {
            suffix_len = atoi(argv[++i]);
            if (suffix_len < 1) suffix_len = 2;
            if (suffix_len > 14) suffix_len = 14;
        } else if (strcmp(arg, "-d") == 0) {
            numeric_suffix = true;
        } else if (arg[0] != '-') {
            if (!in_file) in_file = arg;
            else prefix = arg;
        }
    }

    if (line_limit <= 0 && byte_limit <= 0) line_limit = 1000; /* Default 1000 lines */

    FILE *in = stdin;
    if (in_file && strcmp(in_file, "-") != 0) {
        char win32_path[MAX_PATH];
        path_to_win32(in_file, win32_path, sizeof(win32_path));
        in = fopen(win32_path, (byte_limit > 0) ? "rb" : "r");
        if (!in) {
            fprintf(stderr, "split: %s: No such file or directory\n", in_file);
            return 1;
        }
    }

    int part_num = 0;
    FILE *out = NULL;
    char out_name[MAX_PATH];

    if (byte_limit > 0) {
        long long bytes_in_cur = 0;
        char buf[8192];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
            size_t written = 0;
            while (written < n) {
                if (!out || bytes_in_cur >= byte_limit) {
                    if (out) fclose(out);
                    if (numeric_suffix) {
                        long long max_parts = 1;
                        for (int k = 0; k < suffix_len && max_parts < 100000000LL; k++) max_parts *= 10;
                        if (part_num >= max_parts) {
                            fprintf(stderr, "split: output file suffixes exhausted\n");
                            if (in != stdin) fclose(in);
                            return 1;
                        }
                        snprintf(out_name, sizeof(out_name), "%s%0*d", prefix, suffix_len, part_num++);
                    } else {
                        int tmp = part_num++;
                        long long max_parts = 1;
                        for (int k = 0; k < suffix_len && max_parts < 100000000LL; k++) max_parts *= 26;
                        if (tmp >= max_parts) {
                            fprintf(stderr, "split: output file suffixes exhausted\n");
                            if (in != stdin) fclose(in);
                            return 1;
                        }
                        char sfx[16] = {0};
                        for (int k = suffix_len - 1; k >= 0; k--) {
                            sfx[k] = 'a' + (tmp % 26);
                            tmp /= 26;
                        }
                        snprintf(out_name, sizeof(out_name), "%s%s", prefix, sfx);
                    }
                    char wpath[MAX_PATH];
                    path_to_win32(out_name, wpath, sizeof(wpath));
                    out = fopen(wpath, "wb");
                    bytes_in_cur = 0;
                    if (!out) {
                        fprintf(stderr, "split: cannot open %s\n", out_name);
                        if (in != stdin) fclose(in);
                        return 1;
                    }
                }

                size_t chunk = n - written;
                if ((long long)chunk > (byte_limit - bytes_in_cur)) {
                    chunk = (size_t)(byte_limit - bytes_in_cur);
                }
                fwrite(buf + written, 1, chunk, out);
                written += chunk;
                bytes_in_cur += chunk;
            }
            if (!out) break;
        }
    } else {
        long long lines_in_cur = 0;
        char line[NTZSH_MAX_INPUT];
        while (fgets(line, sizeof(line), in)) {
            if (!out || lines_in_cur >= line_limit) {
                if (out) fclose(out);
                if (numeric_suffix) {
                    long long max_parts = 1;
                    for (int k = 0; k < suffix_len && max_parts < 100000000LL; k++) max_parts *= 10;
                    if (part_num >= max_parts) {
                        fprintf(stderr, "split: output file suffixes exhausted\n");
                        if (in != stdin) fclose(in);
                        return 1;
                    }
                    snprintf(out_name, sizeof(out_name), "%s%0*d", prefix, suffix_len, part_num++);
                } else {
                    int tmp = part_num++;
                    long long max_parts = 1;
                    for (int k = 0; k < suffix_len && max_parts < 100000000LL; k++) max_parts *= 26;
                    if (tmp >= max_parts) {
                        fprintf(stderr, "split: output file suffixes exhausted\n");
                        if (in != stdin) fclose(in);
                        return 1;
                    }
                    char sfx[16] = {0};
                    for (int k = suffix_len - 1; k >= 0; k--) {
                        sfx[k] = 'a' + (tmp % 26);
                        tmp /= 26;
                    }
                    snprintf(out_name, sizeof(out_name), "%s%s", prefix, sfx);
                }
                char wpath[MAX_PATH];
                path_to_win32(out_name, wpath, sizeof(wpath));
                out = fopen(wpath, "w");
                lines_in_cur = 0;
                if (!out) {
                    fprintf(stderr, "split: cannot open %s\n", out_name);
                    if (in != stdin) fclose(in);
                    return 1;
                }
            }
            fputs(line, out);
            size_t llen = strlen(line);
            if (llen > 0 && line[llen - 1] == '\n') {
                lines_in_cur++;
            }
        }
    }

    if (out) fclose(out);
    if (in != stdin) fclose(in);
    return 0;
}

/* ========================================================================= */
/*                          5. CMP                                           */
/* ========================================================================= */

int cmd_cmp(Shell *self, int argc, char **argv) {
    (void)self;
    bool silent = false;
    bool list_all = false;
    const char *f1 = NULL;
    const char *f2 = NULL;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-s") == 0) silent = true;
        else if (strcmp(arg, "-l") == 0) list_all = true;
        else if (!f1) f1 = arg;
        else if (!f2) f2 = arg;
    }

    if (!f1 || !f2) {
        fprintf(stderr, "usage: cmp [-l | -s] file1 file2\n");
        return 2;
    }

    char wpath1[MAX_PATH], wpath2[MAX_PATH];
    path_to_win32(f1, wpath1, sizeof(wpath1));
    path_to_win32(f2, wpath2, sizeof(wpath2));

    FILE *fp1 = (strcmp(f1, "-") == 0) ? stdin : fopen(wpath1, "rb");
    FILE *fp2 = (strcmp(f2, "-") == 0) ? stdin : fopen(wpath2, "rb");

    if (!fp1 || !fp2) {
        if (!silent) fprintf(stderr, "cmp: cannot open files\n");
        if (fp1 && fp1 != stdin) fclose(fp1);
        if (fp2 && fp2 != stdin) fclose(fp2);
        return 2;
    }

    unsigned long long byte_pos = 1;
    unsigned long long line_pos = 1;
    int diff_count = 0;

    int c1, c2;
    while (true) {
        c1 = fgetc(fp1);
        c2 = fgetc(fp2);

        if (c1 == EOF || c2 == EOF) break;

        if (c1 != c2) {
            diff_count++;
            if (!silent) {
                if (list_all) {
                    printf("%8llu %3o %3o\n", byte_pos, c1, c2);
                } else {
                    printf("%s %s differ: char %llu, line %llu\n", f1, f2, byte_pos, line_pos);
                    break;
                }
            } else {
                break;
            }
        }

        if (c1 == '\n') line_pos++;
        byte_pos++;
    }

    if (diff_count == 0 && c1 != c2) {
        /* One file reached EOF earlier */
        diff_count++;
        if (!silent) {
            fprintf(stderr, "cmp: EOF on %s\n", (c1 == EOF) ? f1 : f2);
        }
    }

    if (fp1 != stdin) fclose(fp1);
    if (fp2 != stdin) fclose(fp2);
    fflush(stdout);

    return (diff_count > 0) ? 1 : 0;
}
