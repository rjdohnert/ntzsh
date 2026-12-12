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

static int grep_read_line(FILE *fp, char **line, size_t *capacity) {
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

typedef struct GrepOptions {
    bool extended;      /* -E */
    bool fixed;         /* -F */
    bool basic;         /* -G */
    bool ignore_case;   /* -i */
    bool invert;        /* -v */
    bool count_only;    /* -c */
    bool files_with;    /* -l */
    bool files_without; /* -L */
    bool line_numbers;  /* -n */
    bool only_matching; /* -o */
    bool quiet;         /* -q */
    bool suppress_err;  /* -s */
    bool no_filename;   /* -h */
    bool with_filename; /* -H */
    bool recursive;     /* -r / -R */
    bool word_match;    /* -w */
    bool line_match;    /* -x */
    int after_context;  /* -A */
    int before_context; /* -B */
    bool color;         /* --color */

    char patterns[64][1024];
    int pattern_count;
} GrepOptions;

static bool grep_line_matches(const GrepOptions *opt, regex_t *regs, int reg_count,
                              const char *line, regmatch_t *match_out) {
    if (opt->fixed) {
        for (int p = 0; p < opt->pattern_count; p++) {
            const char *needle = opt->patterns[p];
            const char *found = NULL;
            if (opt->ignore_case) {
                /* Case-insensitive substring search */
                size_t nlen = strlen(needle);
                size_t llen = strlen(line);
                if (nlen <= llen) {
                    for (size_t i = 0; i <= llen - nlen; i++) {
                        if (_strnicmp(line + i, needle, nlen) == 0) {
                            found = line + i;
                            break;
                        }
                    }
                }
            } else {
                found = strstr(line, needle);
            }

            if (found) {
                if (opt->line_match) {
                    if (strlen(line) != strlen(needle)) continue;
                }
                if (opt->word_match) {
                    bool l_ok = (found == line || (!isalnum((unsigned char)*(found - 1)) && *(found - 1) != '_'));
                    bool r_ok = (!isalnum((unsigned char)*(found + strlen(needle))) && *(found + strlen(needle)) != '_');
                    if (!l_ok || !r_ok) continue;
                }
                if (match_out) {
                    match_out->rm_so = (int)(found - line);
                    match_out->rm_eo = match_out->rm_so + (int)strlen(needle);
                }
                return !opt->invert;
            }
        }
        return opt->invert;
    }

    for (int r = 0; r < reg_count; r++) {
        regmatch_t pm;
        int res = bsd_regexec(&regs[r], line, 1, &pm, 0);
        if (res == 0) {
            if (opt->line_match && (pm.rm_so != 0 || pm.rm_eo != (int)strlen(line))) {
                continue;
            }
            if (opt->word_match) {
                const char *s = line + pm.rm_so;
                const char *e = line + pm.rm_eo;
                bool l_ok = (s == line || (!isalnum((unsigned char)*(s - 1)) && *(s - 1) != '_'));
                bool r_ok = (*e == '\0' || (!isalnum((unsigned char)*e) && *e != '_'));
                if (!l_ok || !r_ok) continue;
            }
            if (match_out) *match_out = pm;
            return !opt->invert;
        }
    }
    return opt->invert;
}

static int grep_stream(FILE *fp, const char *filename, const GrepOptions *opt,
                       regex_t *regs, int reg_count, bool multi_files) {
    char *line = NULL;
    size_t line_cap = 0;
    int line_num = 0;
    int match_count = 0;

    bool print_fname = (opt->with_filename || (multi_files && !opt->no_filename)) && filename;

    int read_status;
    while ((read_status = grep_read_line(fp, &line, &line_cap)) > 0) {
        line_num++;
        size_t len = strlen(line);
        if (len > 0 && line[len - 1] == '\n') {
            line[--len] = '\0';
            if (len > 0 && line[len - 1] == '\r') line[--len] = '\0';
        }

        regmatch_t match;
        match.rm_so = -1; match.rm_eo = -1;
        bool matched = grep_line_matches(opt, regs, reg_count, line, &match);

        if (matched) {
            match_count++;
            if (opt->quiet) { free(line); return 1; }
            if (opt->files_with) {
                printf("%s\n", filename ? filename : "(standard input)");
                free(line);
                return 1;
            }
            if (opt->files_without) { free(line); return 0; }
            if (opt->count_only) continue;

            if (print_fname) {
                if (opt->color) printf("\x1b[35m%s\x1b[0m:", filename);
                else printf("%s:", filename);
            }
            if (opt->line_numbers) {
                if (opt->color) printf("\x1b[32m%d\x1b[0m:", line_num);
                else printf("%d:", line_num);
            }

            if (opt->only_matching && match.rm_so >= 0 && match.rm_eo > match.rm_so) {
                if (opt->color) {
                    if (printf("\x1b[1;31m%.*s\x1b[0m\n",
                               match.rm_eo - match.rm_so, line + match.rm_so) < 0) {
                        free(line); return -1;
                    }
                } else if (printf("%.*s\n", match.rm_eo - match.rm_so,
                                  line + match.rm_so) < 0) {
                    free(line); return -1;
                }
            } else {
                if (opt->color && match.rm_so >= 0 && match.rm_eo > match.rm_so && !opt->invert) {
                    printf("%.*s\x1b[1;31m%.*s\x1b[0m%s\n",
                           (int)match.rm_so, line,
                           (int)(match.rm_eo - match.rm_so), line + match.rm_so,
                           line + match.rm_eo);
                } else {
                    printf("%s\n", line);
                }
            }
        }
    }

    if (read_status < 0) { free(line); return -1; }
    free(line);

    if (opt->count_only) {
        if (print_fname) printf("%s:", filename);
        printf("%d\n", match_count);
    }

    if (opt->files_without && match_count == 0) {
        printf("%s\n", filename ? filename : "(standard input)");
        return 1;
    }

    return (match_count > 0) ? 1 : 0;
}

static int grep_dir_recursive(const char *dir_path, const GrepOptions *opt, regex_t *regs, int reg_count, int depth) {
    if (depth > 64) return 0;
    char search[MAX_PATH];
    snprintf(search, sizeof(search), "%s\\*.*", dir_path);

    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(search, &fd);
    if (hFind == INVALID_HANDLE_VALUE) return 0;

    int total_matched = 0;
    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
        char sub[MAX_PATH];
        snprintf(sub, sizeof(sub), "%s\\%s", dir_path, fd.cFileName);

        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                total_matched += grep_dir_recursive(sub, opt, regs, reg_count, depth + 1);
            }
        } else {
            FILE *fp = fopen(sub, "r");
            if (fp) {
                int result = grep_stream(fp, sub, opt, regs, reg_count, true);
                if (result < 0 || fclose(fp) != 0) return -1;
                total_matched += result;
            }
        }
    } while (FindNextFileA(hFind, &fd));
    FindClose(hFind);
    return total_matched;
}

int cmd_grep(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) {
        fprintf(stderr, "usage: grep [-abcdDEFGHhIiJLlMnoOqRrSVvwXxZz] [-A num] [-B num] [-C[num]]\n"
                        "            [-e pattern] [-f file] [--color[=when]] [pattern] [file ...]\n");
        return 2;
    }

    GrepOptions opt;
    memset(&opt, 0, sizeof(opt));
    opt.basic = true;

    char *files[256];
    int file_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '-' && arg[1] != '\0') {
            if (strcmp(arg, "--") == 0) {
                /* Rest are files or pattern */
                for (int j = i + 1; j < argc; j++) {
                    if (opt.pattern_count == 0) {
                        strncpy(opt.patterns[opt.pattern_count++], argv[j], 1023);
                    } else if (file_count < 256) {
                        files[file_count++] = argv[j];
                    }
                }
                break;
            }
            if (_stricmp(arg, "--color") == 0 || _stricmp(arg, "--color=always") == 0 || _stricmp(arg, "--color=auto") == 0) {
                opt.color = true;
                continue;
            }
            if (_stricmp(arg, "--color=never") == 0) {
                opt.color = false;
                continue;
            }

            for (const char *c = arg + 1; *c; c++) {
                switch (*c) {
                    case 'E': opt.extended = true; opt.basic = false; break;
                    case 'F': opt.fixed = true; break;
                    case 'G': opt.basic = true; opt.extended = false; break;
                    case 'i': case 'y': opt.ignore_case = true; break;
                    case 'v': opt.invert = true; break;
                    case 'c': opt.count_only = true; break;
                    case 'l': opt.files_with = true; break;
                    case 'L': opt.files_without = true; break;
                    case 'n': opt.line_numbers = true; break;
                    case 'o': opt.only_matching = true; break;
                    case 'q': opt.quiet = true; break;
                    case 's': opt.suppress_err = true; break;
                    case 'h': opt.no_filename = true; break;
                    case 'H': opt.with_filename = true; break;
                    case 'r': case 'R': opt.recursive = true; break;
                    case 'w': opt.word_match = true; break;
                    case 'x': opt.line_match = true; break;
                    case 'A':
                        if (*(c + 1) != '\0') { opt.after_context = atoi(c + 1); c += strlen(c) - 1; }
                        else if (i + 1 < argc) { opt.after_context = atoi(argv[++i]); }
                        break;
                    case 'B':
                        if (*(c + 1) != '\0') { opt.before_context = atoi(c + 1); c += strlen(c) - 1; }
                        else if (i + 1 < argc) { opt.before_context = atoi(argv[++i]); }
                        break;
                    case 'C':
                        if (*(c + 1) != '\0') { opt.after_context = opt.before_context = atoi(c + 1); c += strlen(c) - 1; }
                        else if (i + 1 < argc && isdigit((unsigned char)argv[i + 1][0])) {
                            opt.after_context = opt.before_context = atoi(argv[++i]);
                        } else {
                            opt.after_context = opt.before_context = 2;
                        }
                        break;
                    case 'e':
                        if (*(c + 1) != '\0') {
                            if (opt.pattern_count < 64) strncpy(opt.patterns[opt.pattern_count++], c + 1, 1023);
                            c += strlen(c) - 1;
                        } else if (i + 1 < argc) {
                            if (opt.pattern_count < 64) strncpy(opt.patterns[opt.pattern_count++], argv[++i], 1023);
                        }
                        break;
                    case 'f': {
                        const char *pat_file = (*(c + 1) != '\0') ? (c + 1) : ((i + 1 < argc) ? argv[++i] : NULL);
                        if (pat_file) {
                            FILE *pf = fopen(pat_file, "r");
                            if (pf) {
                                char *pline = NULL;
                                size_t pline_cap = 0;
                                while (grep_read_line(pf, &pline, &pline_cap) > 0 &&
                                       opt.pattern_count < 64) {
                                    bsd_trim_ws(pline);
                                    if (*pline) strncpy(opt.patterns[opt.pattern_count++], pline, 1023);
                                }
                                free(pline);
                                fclose(pf);
                            }
                        }
                        if (*(c + 1) != '\0') c += strlen(c) - 1;
                        break;
                    }
                }
            }
        } else {
            if (opt.pattern_count == 0) {
                strncpy(opt.patterns[opt.pattern_count++], arg, 1023);
            } else if (file_count < 256) {
                files[file_count++] = (char *)arg;
            }
        }
    }

    if (opt.pattern_count == 0) {
        return 2;
    }

    /* Compile regexes if not fixed */
    regex_t regs[64];
    int reg_count = 0;
    if (!opt.fixed) {
        int cflags = 0;
        if (opt.extended) cflags |= REG_EXTENDED;
        if (opt.ignore_case) cflags |= REG_ICASE;

        for (int p = 0; p < opt.pattern_count; p++) {
            if (bsd_regcomp(&regs[reg_count], opt.patterns[p], cflags) == 0) {
                reg_count++;
            } else if (!opt.suppress_err) {
                fprintf(stderr, "grep: invalid regular expression: %s\n", opt.patterns[p]);
            }
        }
        if (reg_count == 0) return 2;
    }

    int any_matched = 0;
    bool io_error = false;

    if (file_count == 0) {
        if (opt.recursive) {
            any_matched = grep_dir_recursive(".", &opt, regs, reg_count, 0);
            if (any_matched < 0) io_error = true;
        } else {
            any_matched = grep_stream(stdin, NULL, &opt, regs, reg_count, false);
            if (any_matched < 0) io_error = true;
        }
    } else {
        bool multi = (file_count > 1 || opt.recursive);
        for (int f = 0; f < file_count; f++) {
            char win32_path[MAX_PATH];
            path_to_win32(files[f], win32_path, sizeof(win32_path));

            DWORD attr = GetFileAttributesA(win32_path);
            if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
                if (opt.recursive) {
                    any_matched += grep_dir_recursive(win32_path, &opt, regs, reg_count, 0);
                    if (any_matched < 0) io_error = true;
                } else if (!opt.suppress_err) {
                    fprintf(stderr, "grep: %s: Is a directory\n", files[f]);
                }
                continue;
            }

            FILE *fp = (strcmp(files[f], "-") == 0) ? stdin : fopen(win32_path, "r");
            if (!fp) {
                if (!opt.suppress_err) fprintf(stderr, "grep: %s: No such file or directory\n", files[f]);
                continue;
            }

            int m = grep_stream(fp, files[f], &opt, regs, reg_count, multi);
            if (m > 0) any_matched = 1;
            if (m < 0) io_error = true;
            if (fp != stdin && fclose(fp) != 0) io_error = true;
        }
    }

    if (!opt.fixed) {
        for (int r = 0; r < reg_count; r++) bsd_regfree(&regs[r]);
    }

    if (fflush(stdout) != 0) io_error = true;
    return io_error ? 2 : ((any_matched > 0) ? 0 : 1);
}
