#define _CRT_SECURE_NO_WARNINGS
#include "bsd_builtins.h"
#include "core/shell.h"
#include "path/path_utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <ctype.h>
#include <windows.h>
#include <sys/stat.h>
#include <stdint.h>
#include <limits.h>
#include <errno.h>

static int diff_read_line(FILE *fp, char **line, size_t *capacity) {
    if (!*line) {
        *capacity = 256;
        *line = (char *)calloc(1, *capacity);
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

/* ========================================================================= */
/*                         DIFF IMPLEMENTATION                               */
/* ========================================================================= */

typedef struct DiffLine {
    char *text;
    int len;
} DiffLine;

typedef struct DiffFile {
    char path[MAX_PATH];
    DiffLine *lines;
    int count;
    int capacity;
    FILETIME mtime;
} DiffFile;

static void free_diff_file(DiffFile *df) {
    if (!df) return;
    for (int i = 0; i < df->count; i++) {
        free(df->lines[i].text);
    }
    free(df->lines);
    df->lines = NULL;
    df->count = 0;
    df->capacity = 0;
}

static bool load_diff_file(const char *path, DiffFile *df) {
    memset(df, 0, sizeof(*df));
    strncpy(df->path, path, sizeof(df->path) - 1);

    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        GetFileTime(h, NULL, NULL, &df->mtime);
        CloseHandle(h);
    }

    FILE *fp = fopen(path, "rb");
    if (!fp) return false;

    df->capacity = 128;
    df->lines = (DiffLine *)malloc(sizeof(DiffLine) * df->capacity);
    if (!df->lines) { fclose(fp); return false; }
    df->count = 0;

    char *line = NULL;
    size_t line_cap = 0;
    int read_status;
    while ((read_status = diff_read_line(fp, &line, &line_cap)) > 0) {
        size_t len = strlen(line);
        if (len > 0 && line[len - 1] == '\n') len--;
        if (len > 0 && line[len - 1] == '\r') len--;
        line[len] = '\0';
        if (len > INT_MAX) goto fail;

        if (df->count >= df->capacity) {
            if (df->capacity > INT_MAX / 2) goto fail;
            size_t new_cap = df->capacity * 2;
            DiffLine *new_lines = (DiffLine *)realloc(df->lines, sizeof(DiffLine) * new_cap);
            if (!new_lines) goto fail;
            df->lines = new_lines;
            df->capacity = (int)new_cap;
        }
        df->lines[df->count].text = (char *)malloc(len + 1);
        if (!df->lines[df->count].text) goto fail;
        memcpy(df->lines[df->count].text, line, len + 1);
        df->lines[df->count].len = (int)len;
        df->count++;
    }
    if (read_status < 0 || fclose(fp) != 0) {
        fp = NULL;
        goto fail;
    }
    free(line);
    return true;

fail:
    free(line);
    if (fp) fclose(fp);
    free_diff_file(df);
    return false;
}

static bool lines_equal(const char *s1, const char *s2, bool ignore_case, bool ignore_all_ws, bool ignore_space_change) {
    if (ignore_all_ws) {
        while (*s1 || *s2) {
            while (*s1 == ' ' || *s1 == '\t') s1++;
            while (*s2 == ' ' || *s2 == '\t') s2++;
            if (!*s1 && !*s2) return true;
            if (!*s1 || !*s2) return false;
            char c1 = ignore_case ? (char)tolower((unsigned char)*s1) : *s1;
            char c2 = ignore_case ? (char)tolower((unsigned char)*s2) : *s2;
            if (c1 != c2) return false;
            s1++; s2++;
        }
        return true;
    }
    if (ignore_space_change) {
        while (*s1 || *s2) {
            if ((*s1 == ' ' || *s1 == '\t') && (*s2 == ' ' || *s2 == '\t')) {
                while (*s1 == ' ' || *s1 == '\t') s1++;
                while (*s2 == ' ' || *s2 == '\t') s2++;
                continue;
            }
            if (!*s1 && !*s2) return true;
            if (!*s1 || !*s2) return false;
            char c1 = ignore_case ? (char)tolower((unsigned char)*s1) : *s1;
            char c2 = ignore_case ? (char)tolower((unsigned char)*s2) : *s2;
            if (c1 != c2) return false;
            s1++; s2++;
        }
        return true;
    }
    if (ignore_case) {
        return (_stricmp(s1, s2) == 0);
    }
    return (strcmp(s1, s2) == 0);
}

typedef enum DiffOp {
    DIFF_MATCH = 0,
    DIFF_DEL,
    DIFF_INS
} DiffOp;

typedef struct DiffEdit {
    DiffOp op;
    int line1; /* 1-based */
    int line2; /* 1-based */
} DiffEdit;

/* Compute LCS / edit script using dynamic programming */
static DiffEdit *compute_diff(DiffFile *df1, DiffFile *df2, int *edit_count, bool ignore_case, bool ignore_all_ws, bool ignore_space_change, bool ignore_blank_lines) {
    int n = df1->count;
    int m = df2->count;
    int *map1 = (int *)malloc((n ? n : 1) * sizeof(int));
    int *map2 = (int *)malloc((m ? m : 1) * sizeof(int));
    if (!map1 || !map2) {
        free(map1);
        free(map2);
        return NULL;
    }
    int mapped_n = 0;
    for (int i = 0; i < n; i++) {
        const char *s = df1->lines[i].text;
        bool blank = true;
        for (; *s; s++) {
            if (*s != ' ' && *s != '\t' && *s != '\r' && *s != '\n') {
                blank = false;
                break;
            }
        }
        if (!ignore_blank_lines || !blank) map1[mapped_n++] = i;
    }
    int mapped_m = 0;
    for (int j = 0; j < m; j++) {
        const char *s = df2->lines[j].text;
        bool blank = true;
        for (; *s; s++) {
            if (*s != ' ' && *s != '\t' && *s != '\r' && *s != '\n') {
                blank = false;
                break;
            }
        }
        if (!ignore_blank_lines || !blank) map2[mapped_m++] = j;
    }

    /* Explicitly reject inputs beyond the supported DP matrix size. */
    int max_dim = 4000;
    if (mapped_n > max_dim || mapped_m > max_dim) {
        fprintf(stderr, "diff: input exceeds the supported 4000-line comparison limit\n");
        free(map1);
        free(map2);
        return NULL;
    }
    int N = mapped_n;
    int M = mapped_m;
    if ((size_t)(N + 1) > SIZE_MAX / (size_t)(M + 1) / sizeof(int)) {
        free(map1);
        free(map2);
        return NULL;
    }

    int *dp = (int *)calloc((N + 1) * (M + 1), sizeof(int));
    if (!dp) {
        free(map1);
        free(map2);
        return NULL;
    }

    for (int i = 1; i <= N; i++) {
        for (int j = 1; j <= M; j++) {
            if (lines_equal(df1->lines[map1[i - 1]].text, df2->lines[map2[j - 1]].text,
                            ignore_case, ignore_all_ws, ignore_space_change)) {
                dp[i * (M + 1) + j] = dp[(i - 1) * (M + 1) + (j - 1)] + 1;
            } else {
                int left = dp[i * (M + 1) + (j - 1)];
                int up = dp[(i - 1) * (M + 1) + j];
                dp[i * (M + 1) + j] = (left > up) ? left : up;
            }
        }
    }

    /* Backtrack to construct edits */
    DiffEdit *rev_edits = (DiffEdit *)malloc(sizeof(DiffEdit) * (N + M + 2));
    if (!rev_edits) { free(dp); free(map1); free(map2); return NULL; }
    int e_count = 0;

    int i = N, j = M;
    while (i > 0 || j > 0) {
        if (i > 0 && j > 0 && lines_equal(df1->lines[map1[i - 1]].text,
                                         df2->lines[map2[j - 1]].text,
                                         ignore_case, ignore_all_ws, ignore_space_change)) {
            rev_edits[e_count].op = DIFF_MATCH;
            rev_edits[e_count].line1 = map1[i - 1] + 1;
            rev_edits[e_count].line2 = map2[j - 1] + 1;
            e_count++;
            i--; j--;
        } else if (j > 0 && (i == 0 || dp[i * (M + 1) + (j - 1)] >= dp[(i - 1) * (M + 1) + j])) {
            rev_edits[e_count].op = DIFF_INS;
            rev_edits[e_count].line1 = (i > 0) ? map1[i - 1] + 1 : 0;
            rev_edits[e_count].line2 = map2[j - 1] + 1;
            e_count++;
            j--;
        } else if (i > 0) {
            rev_edits[e_count].op = DIFF_DEL;
            rev_edits[e_count].line1 = map1[i - 1] + 1;
            rev_edits[e_count].line2 = (j > 0) ? map2[j - 1] + 1 : 0;
            e_count++;
            i--;
        }
    }
    free(dp);
    free(map1);
    free(map2);

    /* Reverse to forward order */
    DiffEdit *edits = (DiffEdit *)malloc(sizeof(DiffEdit) * (e_count ? e_count : 1));
    if (!edits) { free(rev_edits); *edit_count = 0; return NULL; }
    for (int k = 0; k < e_count; k++) {
        edits[k] = rev_edits[e_count - 1 - k];
    }
    free(rev_edits);
    *edit_count = e_count;
    return edits;
}

static void format_time_str(FILETIME ft, char *out, size_t out_sz) {
    SYSTEMTIME st;
    FileTimeToSystemTime(&ft, &st);
    snprintf(out, out_sz, "%04d-%02d-%02d %02d:%02d:%02d.000000000 +0000",
             st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
}

static int diff_two_files(const char *path1, const char *path2,
                          bool unified, int context_lines, bool is_context_diff,
                          bool ignore_case, bool ignore_all_ws, bool ignore_space_change,
                          bool ignore_blank_lines, bool brief, bool report_identical) {
    DiffFile df1, df2;
    if (!load_diff_file(path1, &df1)) {
        fprintf(stderr, "diff: %s: No such file or directory\n", path1);
        return 2;
    }
    if (!load_diff_file(path2, &df2)) {
        free_diff_file(&df1);
        fprintf(stderr, "diff: %s: No such file or directory\n", path2);
        return 2;
    }

    int edit_count = 0;
    DiffEdit *edits = compute_diff(&df1, &df2, &edit_count, ignore_case, ignore_all_ws, ignore_space_change, ignore_blank_lines);
    if (!edits) {
        free_diff_file(&df1);
        free_diff_file(&df2);
        return 2;
    }

    bool has_diff = false;
    for (int k = 0; k < edit_count; k++) {
        if (edits[k].op != DIFF_MATCH) {
            has_diff = true;
            break;
        }
    }

    if (!has_diff) {
        if (report_identical) {
            printf("Files %s and %s are identical\n", path1, path2);
        }
        free(edits);
        free_diff_file(&df1);
        free_diff_file(&df2);
        return 0;
    }

    if (brief) {
        printf("Files %s and %s differ\n", path1, path2);
        free(edits);
        free_diff_file(&df1);
        free_diff_file(&df2);
        return 1;
    }

    if (unified) {
        char t1[64], t2[64];
        format_time_str(df1.mtime, t1, sizeof(t1));
        format_time_str(df2.mtime, t2, sizeof(t2));

        char p1[MAX_PATH], p2[MAX_PATH];
        path_to_unix(path1, p1, sizeof(p1));
        path_to_unix(path2, p2, sizeof(p2));

        printf("--- %s\t%s\n", p1, t1);
        printf("+++ %s\t%s\n", p2, t2);

        /* Group changes into hunks */
        int idx = 0;
        while (idx < edit_count) {
            while (idx < edit_count && edits[idx].op == DIFF_MATCH) idx++;
            if (idx >= edit_count) break;

            int hunk_start = (idx - context_lines > 0) ? (idx - context_lines) : 0;
            int hunk_end = idx;
            while (hunk_end < edit_count) {
                if (edits[hunk_end].op != DIFF_MATCH) {
                    idx = hunk_end;
                } else if (hunk_end - idx > context_lines * 2) {
                    break;
                }
                hunk_end++;
            }
            int hunk_term = (idx + context_lines < edit_count) ? (idx + context_lines + 1) : edit_count;
            hunk_end = hunk_term;

            /* Calculate line ranges */
            int l1_start = 0, l1_count = 0;
            int l2_start = 0, l2_count = 0;
            for (int k = hunk_start; k < hunk_end; k++) {
                if (edits[k].op == DIFF_MATCH) {
                    if (l1_start == 0) l1_start = edits[k].line1;
                    if (l2_start == 0) l2_start = edits[k].line2;
                    l1_count++; l2_count++;
                } else if (edits[k].op == DIFF_DEL) {
                    if (l1_start == 0) l1_start = edits[k].line1;
                    l1_count++;
                } else if (edits[k].op == DIFF_INS) {
                    if (l2_start == 0) l2_start = edits[k].line2;
                    l2_count++;
                }
            }
            if (l1_start == 0) l1_start = 1;
            if (l2_start == 0) l2_start = 1;

            printf("@@ -%d,%d +%d,%d @@\n", l1_start, l1_count, l2_start, l2_count);
            for (int k = hunk_start; k < hunk_end; k++) {
                if (edits[k].op == DIFF_MATCH) {
                    printf(" %s\n", df1.lines[edits[k].line1 - 1].text);
                } else if (edits[k].op == DIFF_DEL) {
                    printf("-%s\n", df1.lines[edits[k].line1 - 1].text);
                } else if (edits[k].op == DIFF_INS) {
                    printf("+%s\n", df2.lines[edits[k].line2 - 1].text);
                }
            }
            idx = hunk_end;
        }
    } else if (is_context_diff) {
        char t1[64], t2[64];
        format_time_str(df1.mtime, t1, sizeof(t1));
        format_time_str(df2.mtime, t2, sizeof(t2));

        char p1[MAX_PATH], p2[MAX_PATH];
        path_to_unix(path1, p1, sizeof(p1));
        path_to_unix(path2, p2, sizeof(p2));

        printf("*** %s\t%s\n", p1, t1);
        printf("--- %s\t%s\n", p2, t2);

        int idx = 0;
        while (idx < edit_count) {
            while (idx < edit_count && edits[idx].op == DIFF_MATCH) idx++;
            if (idx >= edit_count) break;

            int hunk_start = (idx - context_lines > 0) ? (idx - context_lines) : 0;
            int hunk_end = idx;
            while (hunk_end < edit_count) {
                if (edits[hunk_end].op != DIFF_MATCH) {
                    idx = hunk_end;
                } else if (hunk_end - idx > context_lines * 2) {
                    break;
                }
                hunk_end++;
            }
            int hunk_term = (idx + context_lines < edit_count) ? (idx + context_lines + 1) : edit_count;
            hunk_end = hunk_term;

            int l1_start = 0, l1_end = 0, l1_has_chg = 0;
            int l2_start = 0, l2_end = 0, l2_has_chg = 0;
            for (int k = hunk_start; k < hunk_end; k++) {
                if (edits[k].op == DIFF_MATCH || edits[k].op == DIFF_DEL) {
                    if (l1_start == 0) l1_start = edits[k].line1;
                    l1_end = edits[k].line1;
                    if (edits[k].op == DIFF_DEL) l1_has_chg = 1;
                }
                if (edits[k].op == DIFF_MATCH || edits[k].op == DIFF_INS) {
                    if (l2_start == 0) l2_start = edits[k].line2;
                    l2_end = edits[k].line2;
                    if (edits[k].op == DIFF_INS) l2_has_chg = 1;
                }
            }
            if (l1_start == 0) l1_start = 1;
            if (l2_start == 0) l2_start = 1;

            printf("***************\n");
            printf("*** %d,%d ****\n", l1_start, l1_end);
            if (l1_has_chg) {
                for (int k = hunk_start; k < hunk_end; k++) {
                    if (edits[k].op == DIFF_MATCH) {
                        printf("  %s\n", df1.lines[edits[k].line1 - 1].text);
                    } else if (edits[k].op == DIFF_DEL) {
                        bool is_change = (k + 1 < hunk_end && edits[k + 1].op == DIFF_INS) ||
                                         (k > hunk_start && edits[k - 1].op == DIFF_INS);
                        printf("%c %s\n", is_change ? '!' : '-', df1.lines[edits[k].line1 - 1].text);
                    }
                }
            }
            printf("--- %d,%d ----\n", l2_start, l2_end);
            if (l2_has_chg) {
                for (int k = hunk_start; k < hunk_end; k++) {
                    if (edits[k].op == DIFF_MATCH) {
                        printf("  %s\n", df2.lines[edits[k].line2 - 1].text);
                    } else if (edits[k].op == DIFF_INS) {
                        bool is_change = (k + 1 < hunk_end && edits[k + 1].op == DIFF_DEL) ||
                                         (k > hunk_start && edits[k - 1].op == DIFF_DEL);
                        printf("%c %s\n", is_change ? '!' : '+', df2.lines[edits[k].line2 - 1].text);
                    }
                }
            }
            idx = hunk_end;
        }
    } else {
        /* Standard normal diff output */
        int idx = 0;
        while (idx < edit_count) {
            while (idx < edit_count && edits[idx].op == DIFF_MATCH) idx++;
            if (idx >= edit_count) break;

            int d_start1 = 0, d_end1 = 0;
            int i_start2 = 0, i_end2 = 0;
            int h_start = idx;
            while (idx < edit_count && edits[idx].op != DIFF_MATCH) {
                if (edits[idx].op == DIFF_DEL) {
                    if (d_start1 == 0) d_start1 = edits[idx].line1;
                    d_end1 = edits[idx].line1;
                } else if (edits[idx].op == DIFF_INS) {
                    if (i_start2 == 0) i_start2 = edits[idx].line2;
                    i_end2 = edits[idx].line2;
                }
                idx++;
            }
            if (d_start1 > 0 && i_start2 > 0) {
                printf("%d,%dc%d,%d\n", d_start1, d_end1, i_start2, i_end2);
                for (int k = h_start; k < idx; k++) {
                    if (edits[k].op == DIFF_DEL) printf("< %s\n", df1.lines[edits[k].line1 - 1].text);
                }
                printf("---\n");
                for (int k = h_start; k < idx; k++) {
                    if (edits[k].op == DIFF_INS) printf("> %s\n", df2.lines[edits[k].line2 - 1].text);
                }
            } else if (d_start1 > 0) {
                int ref2 = (h_start > 0) ? edits[h_start - 1].line2 : 0;
                printf("%d,%dd%d\n", d_start1, d_end1, ref2);
                for (int k = h_start; k < idx; k++) {
                    if (edits[k].op == DIFF_DEL) printf("< %s\n", df1.lines[edits[k].line1 - 1].text);
                }
            } else if (i_start2 > 0) {
                int ref1 = (h_start > 0) ? edits[h_start - 1].line1 : 0;
                printf("%da%d,%d\n", ref1, i_start2, i_end2);
                for (int k = h_start; k < idx; k++) {
                    if (edits[k].op == DIFF_INS) printf("> %s\n", df2.lines[edits[k].line2 - 1].text);
                }
            }
        }
    }

    free(edits);
    free_diff_file(&df1);
    free_diff_file(&df2);
    return 1;
}

static int diff_recursive_depth(const char *dir1, const char *dir2,
                          bool unified, int context_lines, bool is_context_diff,
                          bool ignore_case, bool ignore_all_ws, bool ignore_space_change,
                          bool ignore_blank_lines, bool brief, bool report_identical, bool treat_absent_empty, int depth) {
    if (depth > 64) return 0;
    char search1[MAX_PATH];
    snprintf(search1, sizeof(search1), "%s\\*", dir1);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(search1, &fd);
    int overall_ret = 0;

    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
            char sub1[MAX_PATH], sub2[MAX_PATH];
            snprintf(sub1, sizeof(sub1), "%s\\%s", dir1, fd.cFileName);
            snprintf(sub2, sizeof(sub2), "%s\\%s", dir2, fd.cFileName);

            DWORD attr2 = GetFileAttributesA(sub2);
            if (attr2 == INVALID_FILE_ATTRIBUTES) {
                if (treat_absent_empty && !(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                    /* Create temporary empty file for diff */
                    char temp_dir[MAX_PATH] = {0};
                    char empty_tmp[MAX_PATH] = {0};
                    DWORD td = GetTempPathA(sizeof(temp_dir), temp_dir);
                    if (td > 0 && td < sizeof(temp_dir) && GetTempFileNameA(temp_dir, "nzd", 0, empty_tmp) != 0) {
                        int r = diff_two_files(sub1, empty_tmp, unified, context_lines, is_context_diff,
                                              ignore_case, ignore_all_ws, ignore_space_change, ignore_blank_lines, brief, report_identical);
                        DeleteFileA(empty_tmp);
                        if (r > overall_ret) overall_ret = r;
                    }
                } else {
                    printf("Only in %s: %s\n", dir1, fd.cFileName);
                    if (overall_ret == 0) overall_ret = 1;
                }
            } else if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && (attr2 & FILE_ATTRIBUTE_DIRECTORY)) {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && !(attr2 & FILE_ATTRIBUTE_REPARSE_POINT)) {
                    int r = diff_recursive_depth(sub1, sub2, unified, context_lines, is_context_diff,
                                           ignore_case, ignore_all_ws, ignore_space_change, ignore_blank_lines, brief, report_identical, treat_absent_empty, depth + 1);
                    if (r > overall_ret) overall_ret = r;
                }
            } else if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(attr2 & FILE_ATTRIBUTE_DIRECTORY)) {
                int r = diff_two_files(sub1, sub2, unified, context_lines, is_context_diff,
                                       ignore_case, ignore_all_ws, ignore_space_change, ignore_blank_lines, brief, report_identical);
                if (r > overall_ret) overall_ret = r;
            }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }

    /* Check files only in dir2 */
    char search2[MAX_PATH];
    snprintf(search2, sizeof(search2), "%s\\*", dir2);
    h = FindFirstFileA(search2, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
            char sub1[MAX_PATH];
            snprintf(sub1, sizeof(sub1), "%s\\%s", dir1, fd.cFileName);
            char sub2[MAX_PATH];
            snprintf(sub2, sizeof(sub2), "%s\\%s", dir2, fd.cFileName);
            DWORD attr1 = GetFileAttributesA(sub1);
            if (attr1 == INVALID_FILE_ATTRIBUTES) {
                if (treat_absent_empty && !(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                    char temp_dir[MAX_PATH] = {0};
                    char empty_tmp[MAX_PATH] = {0};
                    DWORD td = GetTempPathA(sizeof(temp_dir), temp_dir);
                    if (td > 0 && td < sizeof(temp_dir) && GetTempFileNameA(temp_dir, "nzd", 0, empty_tmp) != 0) {
                        int r = diff_two_files(empty_tmp, sub2, unified, context_lines, is_context_diff,
                                              ignore_case, ignore_all_ws, ignore_space_change, ignore_blank_lines, brief, report_identical);
                        DeleteFileA(empty_tmp);
                        if (r > overall_ret) overall_ret = r;
                    }
                } else {
                    printf("Only in %s: %s\n", dir2, fd.cFileName);
                    if (overall_ret == 0) overall_ret = 1;
                }
            }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    return overall_ret;
}

int cmd_diff(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 3) {
        fprintf(stderr, "usage: diff [-u|-U num] [-c] [-i] [-w] [-b] [-B] [-q] [-r] [-N] [-s] file1 file2\n");
        return 2;
    }

    bool unified = false;
    int context_lines = 3;
    bool is_context_diff = false;
    bool ignore_case = false;
    bool ignore_all_ws = false;
    bool ignore_space_change = false;
    bool ignore_blank_lines = false;
    bool brief = false;
    bool recursive = false;
    bool treat_absent_empty = false;
    bool report_identical = false;

    const char *path1 = NULL;
    const char *path2 = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-u") == 0) {
            unified = true;
        } else if (strncmp(argv[i], "-U", 2) == 0) {
            unified = true;
            if (argv[i][2] != '\0') context_lines = atoi(argv[i] + 2);
            else if (i + 1 < argc) context_lines = atoi(argv[++i]);
        } else if (strcmp(argv[i], "-c") == 0) {
            is_context_diff = true;
        } else if (strcmp(argv[i], "-i") == 0) {
            ignore_case = true;
        } else if (strcmp(argv[i], "-w") == 0) {
            ignore_all_ws = true;
        } else if (strcmp(argv[i], "-b") == 0) {
            ignore_space_change = true;
        } else if (strcmp(argv[i], "-B") == 0) {
            ignore_blank_lines = true;
        } else if (strcmp(argv[i], "-q") == 0) {
            brief = true;
        } else if (strcmp(argv[i], "-r") == 0) {
            recursive = true;
        } else if (strcmp(argv[i], "-N") == 0) {
            treat_absent_empty = true;
        } else if (strcmp(argv[i], "-s") == 0) {
            report_identical = true;
        } else if (argv[i][0] != '-') {
            if (!path1) path1 = argv[i];
            else if (!path2) path2 = argv[i];
        }
    }

    if (!path1 || !path2) {
        fprintf(stderr, "diff: missing operand\n");
        return 2;
    }

    if (context_lines < 0) context_lines = 0;

    char win1[MAX_PATH], win2[MAX_PATH];
    path_to_win32(path1, win1, sizeof(win1));
    path_to_win32(path2, win2, sizeof(win2));
    path1 = win1;
    path2 = win2;

    DWORD attr1 = GetFileAttributesA(path1);
    DWORD attr2 = GetFileAttributesA(path2);

    if (attr1 == INVALID_FILE_ATTRIBUTES) {
        fprintf(stderr, "diff: %s: No such file or directory\n", path1);
        return 2;
    }
    if (attr2 == INVALID_FILE_ATTRIBUTES) {
        fprintf(stderr, "diff: %s: No such file or directory\n", path2);
        return 2;
    }

    if ((attr1 & FILE_ATTRIBUTE_DIRECTORY) && (attr2 & FILE_ATTRIBUTE_DIRECTORY)) {
        if (!recursive) {
            fprintf(stderr, "diff: %s: Is a directory (try -r)\n", path1);
            return 2;
        }
        return diff_recursive_depth(path1, path2, unified, context_lines, is_context_diff,
                              ignore_case, ignore_all_ws, ignore_space_change, ignore_blank_lines, brief, report_identical, treat_absent_empty, 0);
    }

    if ((attr1 & FILE_ATTRIBUTE_DIRECTORY) && !(attr2 & FILE_ATTRIBUTE_DIRECTORY)) {
        const char *base = strrchr(path2, '\\');
        base = base ? base + 1 : path2;
        char joined[MAX_PATH];
        snprintf(joined, sizeof(joined), "%s\\%s", path1, base);
        return diff_two_files(joined, path2, unified, context_lines, is_context_diff,
                              ignore_case, ignore_all_ws, ignore_space_change, ignore_blank_lines, brief, report_identical);
    }
    if (!(attr1 & FILE_ATTRIBUTE_DIRECTORY) && (attr2 & FILE_ATTRIBUTE_DIRECTORY)) {
        const char *base = strrchr(path1, '\\');
        base = base ? base + 1 : path1;
        char joined[MAX_PATH];
        snprintf(joined, sizeof(joined), "%s\\%s", path2, base);
        return diff_two_files(path1, joined, unified, context_lines, is_context_diff,
                              ignore_case, ignore_all_ws, ignore_space_change, ignore_blank_lines, brief, report_identical);
    }

    return diff_two_files(path1, path2, unified, context_lines, is_context_diff,
                          ignore_case, ignore_all_ws, ignore_space_change, ignore_blank_lines, brief, report_identical);
}

/* ========================================================================= */
/*                         PATCH IMPLEMENTATION                              */
/* ========================================================================= */

static const char *strip_path_prefix(const char *path, int pnum) {
    if (pnum <= 0) return path;
    const char *p = path;
    int stripped = 0;
    while (*p && stripped < pnum) {
        if (*p == '/' || *p == '\\') {
            stripped++;
            p++;
        } else {
            p++;
        }
    }
    return p;
}

static bool append_patch_line(char ***lines, int *count, int *capacity, const char *text) {
    if (*count >= *capacity) {
        if (*capacity > INT_MAX / 2) return false;
        int next_capacity = *capacity * 2;
        char **next = (char **)realloc(*lines, sizeof(char *) * (size_t)next_capacity);
        if (!next) return false;
        *lines = next;
        *capacity = next_capacity;
    }
    char *copy = _strdup(text);
    if (!copy) return false;
    (*lines)[(*count)++] = copy;
    return true;
}

static bool parse_patch_range(char **cursor, long *start, long *count) {
    char *p = *cursor;
    char *end = NULL;
    *start = strtol(p, &end, 10);
    if (end == p || *start < 0 || errno == ERANGE) return false;
    p = end;
    if (*p == ',') {
        *count = strtol(p + 1, &end, 10);
        if (end == p + 1 || *count < 0 || errno == ERANGE) return false;
        p = end;
    } else {
        *count = 1;
    }
    if (*start > INT_MAX || *count > INT_MAX) return false;
    *cursor = p;
    return true;
}

int cmd_patch(Shell *self, int argc, char **argv) {
    (void)self;
    int pnum = 0;
    bool reverse = false;
    bool silent = false;
    bool backup = false;
    bool remove_empty = false;
    const char *patch_file = NULL;
    const char *target_arg = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-R") == 0) {
            reverse = true;
        } else if (strncmp(argv[i], "-p", 2) == 0) {
            if (argv[i][2] != '\0') pnum = atoi(argv[i] + 2);
            else if (i + 1 < argc) pnum = atoi(argv[++i]);
        } else if (strcmp(argv[i], "-s") == 0) {
            silent = true;
        } else if (strcmp(argv[i], "-b") == 0) {
            backup = true;
        } else if (strcmp(argv[i], "-E") == 0) {
            remove_empty = true;
        } else if (strcmp(argv[i], "-i") == 0 && i + 1 < argc) {
            patch_file = argv[++i];
        } else if (argv[i][0] != '-') {
            target_arg = argv[i];
        }
    }

    FILE *pfp = stdin;
    if (patch_file) {
        char win_patch[MAX_PATH];
        path_to_win32(patch_file, win_patch, sizeof(win_patch));
        pfp = fopen(win_patch, "r");
    }
    if (!pfp) {
        fprintf(stderr, "patch: cannot open %s\n", patch_file);
        return 2;
    }

    char *line = NULL;
    size_t line_cap = 0;
    char target_file[MAX_PATH] = {0};
    if (target_arg) {
        strncpy(target_file, target_arg, sizeof(target_file) - 1);
    }

    DiffFile orig;
    memset(&orig, 0, sizeof(orig));
    bool file_loaded = false;

    /* Temporary buffer for output lines */
    int out_cap = 512;
    int out_cnt = 0;
    char **out_lines = (char **)malloc(sizeof(char *) * out_cap);
    if (!out_lines) {
        if (pfp != stdin) fclose(pfp);
        return 2;
    }

    int orig_idx = 0;
    bool patch_ok = true;
    bool hunk_active = false;
    long expected_old = 0, expected_new = 0;
    long seen_old = 0, seen_new = 0;

    int read_status;
    while (patch_ok && (read_status = diff_read_line(pfp, &line, &line_cap)) > 0) {
        size_t l = strlen(line);
        while (l > 0 && (line[l - 1] == '\r' || line[l - 1] == '\n')) line[--l] = '\0';

        if (strncmp(line, "--- ", 4) == 0) {
            if (hunk_active && (seen_old != expected_old || seen_new != expected_new)) patch_ok = false;
            hunk_active = false;
            if (reverse && !target_arg) {
                char *fn = line + 4;
                char *tab = strchr(fn, '\t');
                if (tab) *tab = '\0';
                const char *sfn = strip_path_prefix(fn, pnum);
                if (sfn[0] == '/' || sfn[0] == '\\' || (isalpha((unsigned char)sfn[0]) && sfn[1] == ':') || strstr(sfn, "..") != NULL) {
                    fprintf(stderr, "patch: rejecting unsafe path '%s'\n", sfn);
                    patch_ok = false;
                    continue;
                }
                strncpy(target_file, sfn, sizeof(target_file) - 1);
                target_file[sizeof(target_file) - 1] = '\0';
            }
            continue;
        }
        if (strncmp(line, "+++ ", 4) == 0) {
            if (!reverse && !target_arg) {
                char *fn = line + 4;
                char *tab = strchr(fn, '\t');
                if (tab) *tab = '\0';
                const char *sfn = strip_path_prefix(fn, pnum);
                if (sfn[0] == '/' || sfn[0] == '\\' || (isalpha((unsigned char)sfn[0]) && sfn[1] == ':') || strstr(sfn, "..") != NULL) {
                    fprintf(stderr, "patch: rejecting unsafe path '%s'\n", sfn);
                    patch_ok = false;
                    continue;
                }
                strncpy(target_file, sfn, sizeof(target_file) - 1);
                target_file[sizeof(target_file) - 1] = '\0';
            }
            if (!file_loaded && target_file[0]) {
                char win_target[MAX_PATH];
                path_to_win32(target_file, win_target, sizeof(win_target));
                strncpy(target_file, win_target, sizeof(target_file) - 1);
                target_file[sizeof(target_file) - 1] = '\0';
                if (!silent) printf("patching file %s\n", target_file);
                if (!load_diff_file(target_file, &orig)) {
                    if (!silent) fprintf(stderr, "patch: cannot read %s\n", target_file);
                    patch_ok = false;
                    continue;
                }
                file_loaded = true;
                orig_idx = 0;
            }
            continue;
        }

        if (strncmp(line, "@@ ", 3) == 0) {
            if (hunk_active && (seen_old != expected_old || seen_new != expected_new)) {
                patch_ok = false;
                continue;
            }
            if (!file_loaded || line[3] != '-') {
                patch_ok = false;
                continue;
            }
            char *cursor = line + 4;
            long old_start, old_count, new_start, new_count;
            errno = 0;
            if (!parse_patch_range(&cursor, &old_start, &old_count) ||
                *cursor++ != ' ' || *cursor++ != '+' ||
                !parse_patch_range(&cursor, &new_start, &new_count) ||
                strncmp(cursor, " @@", 3) != 0) {
                patch_ok = false;
                continue;
            }
            expected_old = reverse ? new_count : old_count;
            expected_new = reverse ? old_count : new_count;
            seen_old = seen_new = 0;
            hunk_active = true;

            long target_start = reverse ? new_start : old_start;
            int target_idx = (target_start > 0) ? (int)target_start - 1 : 0;
            if (target_idx < orig_idx || target_idx > orig.count) {
                patch_ok = false;
                continue;
            }
            while (orig_idx < target_idx) {
                if (!append_patch_line(&out_lines, &out_cnt, &out_cap,
                                       orig.lines[orig_idx].text)) {
                    patch_ok = false;
                    break;
                }
                orig_idx++;
            }
            continue;
        }

        if (file_loaded && hunk_active) {
            char op = line[0];
            const char *content = line + 1;
            bool consumes_old = (op == ' ' || (op == '-' && !reverse) ||
                                 (op == '+' && reverse));
            bool produces_new = (op == ' ' || (op == '-' && reverse) ||
                                 (op == '+' && !reverse));
            if (op != ' ' && op != '-' && op != '+') {
                patch_ok = false;
                continue;
            }
            if (consumes_old) {
                if (orig_idx >= orig.count ||
                    strcmp(orig.lines[orig_idx].text, content) != 0) {
                    patch_ok = false;
                    continue;
                }
                orig_idx++;
                seen_old++;
            }
            if (produces_new) {
                if (!append_patch_line(&out_lines, &out_cnt, &out_cap, content)) {
                    patch_ok = false;
                    continue;
                }
                seen_new++;
            }
        }
    }

    if (read_status < 0) patch_ok = false;
    if (hunk_active && (seen_old != expected_old || seen_new != expected_new)) patch_ok = false;
    if (pfp != stdin && fclose(pfp) != 0) patch_ok = false;
    free(line);

    if (!patch_ok || !file_loaded || !target_file[0]) {
        if (!silent) fprintf(stderr, "patch: malformed patch or hunk did not match\n");
        goto fail;
    }

    while (orig_idx < orig.count) {
        if (!append_patch_line(&out_lines, &out_cnt, &out_cap,
                               orig.lines[orig_idx].text)) {
            goto fail;
        }
        orig_idx++;
    }

    {
        char temp_path[MAX_PATH];
        if (remove_empty && out_cnt == 0) {
            if (!DeleteFileA(target_file)) goto fail;
        } else {
            FILE *wfp = path_create_temp_file(target_file, temp_path,
                                              sizeof(temp_path), "wb");
            if (!wfp) goto fail;
            bool write_ok = true;
            for (int k = 0; k < out_cnt && write_ok; k++) {
                if (fputs(out_lines[k], wfp) == EOF || fputc('\n', wfp) == EOF)
                    write_ok = false;
            }
            if (fclose(wfp) != 0) write_ok = false;
            if (!write_ok) {
                DeleteFileA(temp_path);
                goto fail;
            }
            if (backup) {
                char backup_path[MAX_PATH];
                snprintf(backup_path, sizeof(backup_path), "%s.orig", target_file);
                if (!CopyFileA(target_file, backup_path, FALSE)) {
                    DeleteFileA(temp_path);
                    goto fail;
                }
            }
            if (!MoveFileExA(temp_path, target_file, MOVEFILE_REPLACE_EXISTING)) {
                DeleteFileA(temp_path);
                goto fail;
            }
        }
    }

    for (int k = 0; k < out_cnt; k++) free(out_lines[k]);
    free(out_lines);
    free_diff_file(&orig);

    return 0;

fail:
    for (int k = 0; k < out_cnt; k++) free(out_lines[k]);
    free(out_lines);
    free_diff_file(&orig);
    if (!silent) fprintf(stderr, "patch: failed\n");
    return 2;
}
