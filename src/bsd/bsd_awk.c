/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "bsd_builtins.h"
#include "bsd_regex.h"
#include "../core/shell.h"
#include "../path/path_utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <stdbool.h>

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
#define trim_whitespace bsd_trim_ws

#define MAX_FIELDS 256
#define MAX_VARS 512
#define MAX_ARRAY_ENTRIES 1024

typedef struct AwkVar {
    char name[64];
    char sval[512];
    double num;
    bool is_num;
} AwkVar;

typedef struct AwkArrayEntry {
    char arr_name[64];
    char key[128];
    char sval[512];
    double num;
    bool is_num;
} AwkArrayEntry;

typedef struct AwkRuntime {
    AwkVar vars[MAX_VARS];
    int var_count;

    AwkArrayEntry arr[MAX_ARRAY_ENTRIES];
    int arr_count;

    char fs[32];
    char ofs[32];
    char rs[32];
    char ors[32];

    int nr;
    int fnr;
    int nf;
    char filename[MAX_PATH];

    char record[NTZSH_MAX_INPUT];
    char fields[MAX_FIELDS][512];

    bool exit_requested;
    int exit_code;
} AwkRuntime;

static AwkVar *awk_get_var(AwkRuntime *rt, const char *name) {
    for (int i = 0; i < rt->var_count; i++) {
        if (strcmp(rt->vars[i].name, name) == 0) return &rt->vars[i];
    }
    if (rt->var_count < MAX_VARS) {
        AwkVar *v = &rt->vars[rt->var_count++];
        memset(v, 0, sizeof(*v));
        strncpy(v->name, name, sizeof(v->name) - 1);
        return v;
    }
    return NULL;
}

static void awk_set_var_str(AwkRuntime *rt, const char *name, const char *str) {
    if (strcmp(name, "FS") == 0) { strncpy(rt->fs, str, sizeof(rt->fs) - 1); return; }
    if (strcmp(name, "OFS") == 0) { strncpy(rt->ofs, str, sizeof(rt->ofs) - 1); return; }
    if (strcmp(name, "RS") == 0) { strncpy(rt->rs, str, sizeof(rt->rs) - 1); return; }
    if (strcmp(name, "ORS") == 0) { strncpy(rt->ors, str, sizeof(rt->ors) - 1); return; }

    AwkVar *v = awk_get_var(rt, name);
    if (!v) return;
    strncpy(v->sval, str ? str : "", sizeof(v->sval) - 1);
    char *endptr;
    v->num = strtod(v->sval, &endptr);
    v->is_num = (endptr > v->sval && *endptr == '\0');
}

static void awk_set_var_num(AwkRuntime *rt, const char *name, double val) {
    AwkVar *v = awk_get_var(rt, name);
    if (!v) return;
    v->num = val;
    v->is_num = true;
    if (floor(val) == val) snprintf(v->sval, sizeof(v->sval), "%.0f", val);
    else snprintf(v->sval, sizeof(v->sval), "%g", val);
}

static AwkArrayEntry *awk_get_array(AwkRuntime *rt, const char *arr_name, const char *key) {
    for (int i = 0; i < rt->arr_count; i++) {
        if (strcmp(rt->arr[i].arr_name, arr_name) == 0 && strcmp(rt->arr[i].key, key) == 0) {
            return &rt->arr[i];
        }
    }
    if (rt->arr_count < MAX_ARRAY_ENTRIES) {
        AwkArrayEntry *e = &rt->arr[rt->arr_count++];
        memset(e, 0, sizeof(*e));
        strncpy(e->arr_name, arr_name, sizeof(e->arr_name) - 1);
        strncpy(e->key, key, sizeof(e->key) - 1);
        return e;
    }
    return NULL;
}

static void awk_split_record(AwkRuntime *rt) {
    rt->nf = 0;
    const char *p = rt->record;
    if (strcmp(rt->fs, " ") == 0 || rt->fs[0] == '\0') {
        /* Default whitespace separation */
        while (*p) {
            while (*p == ' ' || *p == '\t') p++;
            if (!*p) break;
            const char *start = p;
            while (*p && *p != ' ' && *p != '\t') p++;
            if (rt->nf < MAX_FIELDS) {
                size_t flen = p - start;
                if (flen >= sizeof(rt->fields[0])) flen = sizeof(rt->fields[0]) - 1;
                strncpy(rt->fields[rt->nf], start, flen);
                rt->fields[rt->nf][flen] = '\0';
                rt->nf++;
            }
        }
    } else {
        /* Single char or custom delimiter */
        char sep = rt->fs[0];
        while (*p) {
            const char *start = p;
            while (*p && *p != sep) p++;
            if (rt->nf < MAX_FIELDS) {
                size_t flen = p - start;
                if (flen >= sizeof(rt->fields[0])) flen = sizeof(rt->fields[0]) - 1;
                strncpy(rt->fields[rt->nf], start, flen);
                rt->fields[rt->nf][flen] = '\0';
                rt->nf++;
            }
            if (*p == sep) p++;
        }
    }
}

static void awk_eval_expr_str(AwkRuntime *rt, const char *expr, char *out, size_t max_len);

static double awk_eval_expr_num(AwkRuntime *rt, const char *expr) {
    char buf[512] = {0};
    awk_eval_expr_str(rt, expr, buf, sizeof(buf));
    return strtod(buf, NULL);
}

static void awk_eval_expr_str(AwkRuntime *rt, const char *expr, char *out, size_t max_len) {
    if (!expr || !out || max_len == 0) return;
    char ebuf[512];
    strncpy(ebuf, expr, sizeof(ebuf) - 1);
    ebuf[sizeof(ebuf) - 1] = '\0';
    bsd_trim_ws(ebuf);

    /* Check string literal "..." (only if no unescaped closing quote inside) */
    size_t elen = strlen(ebuf);
    if (elen >= 2 && ebuf[0] == '"' && ebuf[elen - 1] == '"') {
        bool single_str = true;
        for (size_t qi = 1; qi + 1 < elen; qi++) {
            if (ebuf[qi] == '\\' && qi + 2 < elen) { qi++; continue; }
            if (ebuf[qi] == '"') { single_str = false; break; }
        }
        if (single_str) {
            size_t len = elen - 2;
            if (len >= max_len) len = max_len - 1;
            strncpy(out, ebuf + 1, len);
            out[len] = '\0';
            return;
        }
    }

    /* Check field variable $0, $1..$NF */
    if (ebuf[0] == '$') {
        int f_idx = (int)awk_eval_expr_num(rt, ebuf + 1);
        if (f_idx == 0) {
            strncpy(out, rt->record, max_len - 1);
            out[max_len - 1] = '\0';
        } else if (f_idx > 0 && f_idx <= rt->nf && f_idx <= MAX_FIELDS) {
            strncpy(out, rt->fields[f_idx - 1], max_len - 1);
            out[max_len - 1] = '\0';
        } else {
            out[0] = '\0';
        }
        return;
    }

    /* Check array access arr[key] */
    char *lbr = strchr(ebuf, '[');
    char *rbr = strchr(ebuf, ']');
    if (lbr && rbr && rbr > lbr) {
        *lbr = '\0';
        *rbr = '\0';
        char key_resolved[128];
        awk_eval_expr_str(rt, lbr + 1, key_resolved, sizeof(key_resolved));
        AwkArrayEntry *entry = awk_get_array(rt, ebuf, key_resolved);
        if (entry) {
            strncpy(out, entry->sval, max_len - 1);
            out[max_len - 1] = '\0';
        } else {
            out[0] = '\0';
        }
        return;
    }

    /* Check arithmetic operator + - * / % (left-associative, + - lower prec than * / %) */
    char *op = NULL;
    char op_char = '\0';
    bool in_q = false;
    for (char *c = ebuf; *c; c++) {
        if (*c == '"') { in_q = !in_q; continue; }
        if (!in_q && c > ebuf && (*c == '+' || *c == '-')) {
            op = c;
            op_char = *c;
        }
    }
    if (!op) {
        in_q = false;
        for (char *c = ebuf; *c; c++) {
            if (*c == '"') { in_q = !in_q; continue; }
            if (!in_q && c > ebuf && (*c == '*' || *c == '/' || *c == '%')) {
                op = c;
                op_char = *c;
            }
        }
    }
    if (op) {
        *op = '\0';
        double n1 = awk_eval_expr_num(rt, ebuf);
        double n2 = awk_eval_expr_num(rt, op + 1);
        double res = 0.0;
        if (op_char == '+') res = n1 + n2;
        else if (op_char == '-') res = n1 - n2;
        else if (op_char == '*') res = n1 * n2;
        else if (op_char == '/') res = (n2 != 0.0) ? (n1 / n2) : 0.0;
        else if (op_char == '%') res = (n2 != 0.0) ? fmod(n1, n2) : 0.0;
        if (floor(res) == res) snprintf(out, max_len, "%.0f", res);
        else snprintf(out, max_len, "%g", res);
        return;
    }

    /* Check built-in constants / variables */
    if (strcmp(ebuf, "NF") == 0) { snprintf(out, max_len, "%d", rt->nf); return; }
    if (strcmp(ebuf, "NR") == 0) { snprintf(out, max_len, "%d", rt->nr); return; }
    if (strcmp(ebuf, "FNR") == 0) { snprintf(out, max_len, "%d", rt->fnr); return; }
    if (strcmp(ebuf, "FS") == 0) { strncpy(out, rt->fs, max_len - 1); out[max_len - 1] = '\0'; return; }
    if (strcmp(ebuf, "OFS") == 0) { strncpy(out, rt->ofs, max_len - 1); out[max_len - 1] = '\0'; return; }
    if (strcmp(ebuf, "RS") == 0) { strncpy(out, rt->rs, max_len - 1); out[max_len - 1] = '\0'; return; }
    if (strcmp(ebuf, "ORS") == 0) { strncpy(out, rt->ors, max_len - 1); out[max_len - 1] = '\0'; return; }
    if (strcmp(ebuf, "FILENAME") == 0) { strncpy(out, rt->filename, max_len - 1); out[max_len - 1] = '\0'; return; }

    /* Lookup user variables */
    AwkVar *v = awk_get_var(rt, ebuf);
    if (v && v->sval[0] != '\0') {
        strncpy(out, v->sval, max_len - 1);
        out[max_len - 1] = '\0';
        return;
    }

    /* Bare literal value */
    strncpy(out, ebuf, max_len - 1);
    out[max_len - 1] = '\0';
}

static void awk_exec_statement(AwkRuntime *rt, const char *stmt) {
    if (!stmt || !*stmt) return;
    char s[512];
    strncpy(s, stmt, sizeof(s) - 1);
    s[sizeof(s) - 1] = '\0';
    bsd_trim_ws(s);

    /* print statement */
    if (strncmp(s, "print", 5) == 0 && (s[5] == ' ' || s[5] == '\0' || s[5] == '(')) {
        char *args = s + 5;
        trim_whitespace(args);
        if (*args == '(' && args[strlen(args) - 1] == ')') {
            args[strlen(args) - 1] = '\0';
            args++;
            trim_whitespace(args);
        }

        if (*args == '\0') {
            printf("%s%s", rt->record, rt->ors);
            return;
        }

        /* Print comma-separated expressions */
        char *sp = NULL;
        char *token = strtok_s(args, ",", &sp);
        bool first = true;
        while (token) {
            char val[512] = {0};
            awk_eval_expr_str(rt, token, val, sizeof(val));
            if (!first) printf("%s", rt->ofs);
            printf("%s", val);
            first = false;
            token = strtok_s(NULL, ",", &sp);
        }
        printf("%s", rt->ors);
        return;
    }

    /* printf statement */
    if (strncmp(s, "printf", 6) == 0 && (s[6] == ' ' || s[6] == '(')) {
        char *args = s + 6;
        trim_whitespace(args);
        if (*args == '(' && args[strlen(args) - 1] == ')') {
            args[strlen(args) - 1] = '\0';
            args++;
            trim_whitespace(args);
        }

        char *fmt_end = NULL;
        bool in_fq = false;
        for (char *fc = args; *fc; fc++) {
            if (*fc == '\\' && fc[1]) { fc++; continue; }
            if (*fc == '"') in_fq = !in_fq;
            else if (!in_fq && *fc == ',') { fmt_end = fc; break; }
        }
        char fmt[256] = {0};
        char *rest = NULL;
        if (fmt_end) {
            *fmt_end = '\0';
            awk_eval_expr_str(rt, args, fmt, sizeof(fmt));
            rest = fmt_end + 1;
        } else {
            awk_eval_expr_str(rt, args, fmt, sizeof(fmt));
        }

        char *arg_tokens[16];
        int atok_count = 0;
        if (rest) {
            char *sp = NULL;
            char *tk = strtok_s(rest, ",", &sp);
            while (tk && atok_count < 16) {
                arg_tokens[atok_count++] = tk;
                tk = strtok_s(NULL, ",", &sp);
            }
        }

        /* Basic printf format evaluation */
        const char *fp = fmt;
        int t_idx = 0;
        while (*fp) {
            if (*fp == '\\' && *(fp + 1)) {
                fp++;
                if (*fp == 'n') putchar('\n');
                else if (*fp == 't') putchar('\t');
                else if (*fp == 'r') putchar('\r');
                else putchar(*fp);
                fp++;
                continue;
            }
            if (*fp == '%' && fp[1] == '%') {
                putchar('%');
                fp += 2;
                continue;
            }
            if (*fp == '%' && *(fp + 1)) {
                char spec[32];
                int sp_idx = 0;
                bool bad_spec = false;
                spec[sp_idx++] = *fp++;
                while (*fp && !isalpha((unsigned char)*fp) && sp_idx < 26) {
                    if (*fp == '*' || *fp == '$') bad_spec = true;
                    spec[sp_idx++] = *fp++;
                }
                while (*fp == 'l' || *fp == 'h' || *fp == 'z') {
                    fp++;
                }
                if (!*fp || !isalpha((unsigned char)*fp)) break;
                char conv = *fp++;
                spec[sp_idx++] = conv;
                spec[sp_idx] = '\0';

                if (t_idx < atok_count) {
                    char val[256];
                    awk_eval_expr_str(rt, arg_tokens[t_idx++], val, sizeof(val));
                    if (!bad_spec && conv == 's') {
                        printf(spec, val);
                    } else if (!bad_spec && (conv == 'd' || conv == 'i')) {
                        long long num = _strtoi64(val, NULL, 10);
                        char lspec[34];
                        snprintf(lspec, sizeof(lspec), "%.*sll%c", sp_idx - 1, spec, conv);
                        printf(lspec, num);
                    } else if (!bad_spec && (conv == 'u' || conv == 'x' || conv == 'X' || conv == 'o')) {
                        unsigned long long num = _strtoui64(val, NULL, 10);
                        char lspec[34];
                        snprintf(lspec, sizeof(lspec), "%.*sll%c", sp_idx - 1, spec, conv);
                        printf(lspec, num);
                    } else if (!bad_spec && (conv == 'f' || conv == 'g' || conv == 'e')) {
                        double fnum = strtod(val, NULL);
                        printf(spec, fnum);
                    }
                }
                continue;
            }
            putchar(*fp++);
        }
        return;
    }

    /* for (k in arr) loop */
    if (strncmp(s, "for", 3) == 0 && strstr(s, " in ") != NULL) {
        char *in_pos = strstr(s, " in ");
        char *lpar = strchr(s, '(');
        char *rpar = strchr(s, ')');
        if (lpar && rpar && in_pos > lpar && in_pos < rpar) {
            char var_k[64] = {0};
            char arr_target[64] = {0};
            size_t vk_len = (size_t)(in_pos - (lpar + 1));
            if (vk_len >= sizeof(var_k)) vk_len = sizeof(var_k) - 1;
            memcpy(var_k, lpar + 1, vk_len);
            var_k[vk_len] = '\0';
            size_t at_len = (size_t)(rpar - (in_pos + 4));
            if (at_len >= sizeof(arr_target)) at_len = sizeof(arr_target) - 1;
            memcpy(arr_target, in_pos + 4, at_len);
            arr_target[at_len] = '\0';
            trim_whitespace(var_k);
            trim_whitespace(arr_target);

            const char *body = rpar + 1;
            while (*body == ' ' || *body == '\t' || *body == '{') body++;
            char loop_body[256];
            strncpy(loop_body, body, sizeof(loop_body) - 1);
            loop_body[sizeof(loop_body) - 1] = '\0';
            char *rbr = strrchr(loop_body, '}');
            if (rbr) *rbr = '\0';
            trim_whitespace(loop_body);

            for (int a = 0; a < rt->arr_count; a++) {
                if (strcmp(rt->arr[a].arr_name, arr_target) == 0) {
                    awk_set_var_str(rt, var_k, rt->arr[a].key);
                    awk_exec_statement(rt, loop_body);
                }
            }
        }
        return;
    }

    /* Variable or Array Assignment +=, -=, = */
    char *eq = strstr(s, "+=");
    int assign_type = 0; /* 1: =, 2: +=, 3: -= */
    if (eq) { assign_type = 2; }
    else if ((eq = strstr(s, "-=")) != NULL) { assign_type = 3; }
    else if ((eq = strchr(s, '=')) != NULL) { assign_type = 1; }

    if (eq) {
        char lhs[128] = {0};
        size_t lhs_len = (size_t)(eq - s);
        if (lhs_len >= sizeof(lhs)) lhs_len = sizeof(lhs) - 1;
        memcpy(lhs, s, lhs_len);
        lhs[lhs_len] = '\0';
        trim_whitespace(lhs);
        char *rhs = (assign_type == 1) ? (eq + 1) : (eq + 2);
        trim_whitespace(rhs);

        char val[512] = {0};
        awk_eval_expr_str(rt, rhs, val, sizeof(val));

        /* Check array element arr[key] */
        char *lbr = strchr(lhs, '[');
        char *rbr = strchr(lhs, ']');
        if (lbr && rbr && rbr > lbr) {
            *lbr = '\0';
            *rbr = '\0';
            char key_res[128];
            awk_eval_expr_str(rt, lbr + 1, key_res, sizeof(key_res));
            AwkArrayEntry *entry = awk_get_array(rt, lhs, key_res);
            if (entry) {
                if (assign_type == 2) {
                    double n = entry->num + strtod(val, NULL);
                    entry->num = n;
                    snprintf(entry->sval, sizeof(entry->sval), "%.0f", n);
                } else if (assign_type == 3) {
                    double n = entry->num - strtod(val, NULL);
                    entry->num = n;
                    snprintf(entry->sval, sizeof(entry->sval), "%.0f", n);
                } else {
                    strncpy(entry->sval, val, sizeof(entry->sval) - 1);
                    entry->num = strtod(val, NULL);
                }
            }
            return;
        }

        if (assign_type == 2) {
            AwkVar *v = awk_get_var(rt, lhs);
            double cur = v ? v->num : 0.0;
            awk_set_var_num(rt, lhs, cur + strtod(val, NULL));
        } else if (assign_type == 3) {
            AwkVar *v = awk_get_var(rt, lhs);
            double cur = v ? v->num : 0.0;
            awk_set_var_num(rt, lhs, cur - strtod(val, NULL));
        } else {
            awk_set_var_str(rt, lhs, val);
        }
        return;
    }
}

static void awk_exec_block(AwkRuntime *rt, const char *block) {
    if (!block || !*block) return;
    char b[1024];
    strncpy(b, block, sizeof(b) - 1);
    b[sizeof(b) - 1] = '\0';

    char *sp = NULL;
    char *stmt = strtok_s(b, ";\n", &sp);
    while (stmt) {
        trim_whitespace(stmt);
        if (*stmt) awk_exec_statement(rt, stmt);
        stmt = strtok_s(NULL, ";\n", &sp);
    }
}

int cmd_awk(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) {
        fprintf(stderr, "usage: awk [-F fs] [-v var=value] [-f progfile] [prog] [file ...]\n");
        return 1;
    }

    AwkRuntime *rt_ptr = (AwkRuntime *)calloc(1, sizeof(AwkRuntime));
    if (!rt_ptr) return 1;
    #define rt (*rt_ptr)
    strcpy(rt.fs, " ");
    strcpy(rt.ofs, " ");
    strcpy(rt.rs, "\n");
    strcpy(rt.ors, "\n");

    const char *program = NULL;
    char *owned_program = NULL;
    char *files[128];
    int file_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strncmp(arg, "-F", 2) == 0) {
            if (arg[2] != '\0') strncpy(rt.fs, arg + 2, sizeof(rt.fs) - 1);
            else if (i + 1 < argc) strncpy(rt.fs, argv[++i], sizeof(rt.fs) - 1);
        } else if (strcmp(arg, "-v") == 0 && i + 1 < argc) {
            char var_arg[256];
            strncpy(var_arg, argv[++i], sizeof(var_arg) - 1);
            var_arg[sizeof(var_arg) - 1] = '\0';
            char *eq = strchr(var_arg, '=');
            if (eq) {
                *eq = '\0';
                awk_set_var_str(&rt, var_arg, eq + 1);
            }
        } else if (strcmp(arg, "-f") == 0 && i + 1 < argc) {
            char win_prog[MAX_PATH];
            path_to_win32(argv[++i], win_prog, sizeof(win_prog));
            FILE *fp = fopen(win_prog, "r");
            if (fp) {
                if (fseek(fp, 0, SEEK_END) == 0) {
                    long sz = ftell(fp);
                    if (sz >= 0 && fseek(fp, 0, SEEK_SET) == 0) {
                        char *pbuf = (char *)malloc((size_t)sz + 1);
                        if (pbuf) {
                            size_t n = fread(pbuf, 1, (size_t)sz, fp);
                            pbuf[n] = '\0';
                            free(owned_program);
                            owned_program = pbuf;
                            program = pbuf;
                        }
                    }
                }
                fclose(fp);
            }
        } else if (!program) {
            program = arg;
        } else if (file_count < 128) {
            files[file_count++] = (char *)arg;
        }
    }

    if (!program) {
        fprintf(stderr, "awk: no program specified\n");
        free(owned_program);
        free(rt_ptr);
        return 1;
    }

    if (program[0] == '\'' || program[0] == '"') {
        size_t plen = strlen(program);
        if (plen >= 2 && program[plen - 1] == program[0]) {
            char *clean_p = _strdup(program + 1);
            if (!clean_p) {
                free(owned_program);
                free(rt_ptr);
                return 1;
            }
            clean_p[plen - 2] = '\0';
            free(owned_program);
            owned_program = clean_p;
            program = clean_p;
        }
    }

    /* Extract BEGIN, END, and Main Pattern blocks */
    char begin_block[1024] = {0};
    char end_block[1024] = {0};
    char main_block[1024] = {0};

    const char *p = program;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\n') p++;
        if (!*p) break;

        if (strncmp(p, "BEGIN", 5) == 0) {
            p += 5;
            while (*p && *p != '{') p++;
            if (*p == '{') {
                p++;
                const char *end_b = strchr(p, '}');
                if (end_b) {
                    size_t blen = (size_t)(end_b - p);
                    if (blen >= sizeof(begin_block)) blen = sizeof(begin_block) - 1;
                    strncpy(begin_block, p, blen);
                    begin_block[blen] = '\0';
                    p = end_b + 1;
                } else {
                    fprintf(stderr, "awk: unterminated BEGIN block\n");
                    free(owned_program);
                    free(rt_ptr);
                    return 1;
                }
            }
        } else if (strncmp(p, "END", 3) == 0) {
            p += 3;
            while (*p && *p != '{') p++;
            if (*p == '{') {
                p++;
                const char *end_b = strchr(p, '}');
                if (end_b) {
                    size_t blen = (size_t)(end_b - p);
                    if (blen >= sizeof(end_block)) blen = sizeof(end_block) - 1;
                    strncpy(end_block, p, blen);
                    end_block[blen] = '\0';
                    p = end_b + 1;
                } else {
                    fprintf(stderr, "awk: unterminated END block\n");
                    free(owned_program);
                    free(rt_ptr);
                    return 1;
                }
            }
        } else {
            /* Main block */
            while (*p && *p != '{') p++;
            if (*p == '{') {
                p++;
                const char *end_b = strchr(p, '}');
                if (end_b) {
                    size_t blen = (size_t)(end_b - p);
                    if (blen >= sizeof(main_block)) blen = sizeof(main_block) - 1;
                    strncpy(main_block, p, blen);
                    main_block[blen] = '\0';
                    p = end_b + 1;
                } else {
                    fprintf(stderr, "awk: unterminated block\n");
                    free(owned_program);
                    free(rt_ptr);
                    return 1;
                }
            } else {
                break;
            }
        }
    }

    /* Execute BEGIN block */
    if (begin_block[0] != '\0') {
        awk_exec_block(&rt, begin_block);
    }

    /* Main Record processing */
    if (file_count == 0) {
        strcpy(rt.filename, "-");
        char line[NTZSH_MAX_INPUT];
        while (fgets(line, sizeof(line), stdin)) {
            rt.nr++;
            rt.fnr++;
            size_t len = strlen(line);
            if (len > 0 && line[len - 1] == '\n') {
                line[--len] = '\0';
                if (len > 0 && line[len - 1] == '\r') line[--len] = '\0';
            }
            strncpy(rt.record, line, sizeof(rt.record) - 1);
            awk_split_record(&rt);
            if (main_block[0] != '\0') awk_exec_block(&rt, main_block);
            else printf("%s\n", rt.record);
        }
    } else {
        for (int f = 0; f < file_count; f++) {
            char win32_path[MAX_PATH];
            path_to_win32(files[f], win32_path, sizeof(win32_path));
            strncpy(rt.filename, files[f], sizeof(rt.filename) - 1);
            rt.fnr = 0;

            FILE *fp = (strcmp(files[f], "-") == 0) ? stdin : fopen(win32_path, "r");
            if (!fp) {
                fprintf(stderr, "awk: %s: No such file or directory\n", files[f]);
                continue;
            }

            char line[NTZSH_MAX_INPUT];
            while (fgets(line, sizeof(line), fp)) {
                rt.nr++;
                rt.fnr++;
                size_t len = strlen(line);
                if (len > 0 && line[len - 1] == '\n') {
                    line[--len] = '\0';
                    if (len > 0 && line[len - 1] == '\r') line[--len] = '\0';
                }
                strncpy(rt.record, line, sizeof(rt.record) - 1);
                awk_split_record(&rt);
                if (main_block[0] != '\0') awk_exec_block(&rt, main_block);
                else printf("%s\n", rt.record);
            }
            if (fp != stdin) fclose(fp);
        }
    }

    /* Execute END block */
    if (end_block[0] != '\0') {
        awk_exec_block(&rt, end_block);
    }

    int ec = rt.exit_code;
    fflush(stdout);
    free(owned_program);
    #undef rt
    free(rt_ptr);
    return ec;
}
