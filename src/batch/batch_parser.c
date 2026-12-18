/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "batch_parser.h"
#include "../core/shell.h"
#include "../math/math_eval.h"
#include "../path/path_utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <io.h>

int batch_builtin_set(Shell *self, int argc, char **argv) {
    if (argc == 1) {
        /* Print all environment variables */
        char *env_block = GetEnvironmentStringsA();
        if (env_block) {
            char *p = env_block;
            while (*p) {
                if (*p != '=') {
                    printf("%s\n", p);
                }
                p += strlen(p) + 1;
            }
            FreeEnvironmentStringsA(env_block);
        }
        fflush(stdout);
        return 0;
    }

    /* Check set /a (arithmetic) */
    if (_stricmp(argv[1], "/a") == 0) {
        if (argc < 3) {
            printf("The syntax of the command is incorrect.\n");
            return 1;
        }
        /* Combine remaining args */
        char expr[NTZSH_MAX_INPUT] = {0};
        for (int i = 2; i < argc; i++) {
            strncat(expr, argv[i], sizeof(expr) - strlen(expr) - 1);
            if (i < argc - 1) strncat(expr, " ", sizeof(expr) - strlen(expr) - 1);
        }

        /* Strip surrounding quotes if present */
        char *start = expr;
        while (*start == ' ' || *start == '\t') start++;
        size_t elen = strlen(start);
        if (elen >= 2 && start[0] == '"' && start[elen - 1] == '"') {
            start[elen - 1] = '\0';
            start++;
        }

        /* Handle comma-separated expressions e.g. "x=1, y=2, z=x+y" */
        long long last_result = 0;
        char *p = start;
        while (*p) {
            char piece[NTZSH_MAX_INPUT];
            size_t pi = 0;
            while (*p && *p != ',' && pi < sizeof(piece) - 1) {
                piece[pi++] = *p++;
            }
            piece[pi] = '\0';
            if (*p == ',') p++;

            char *sub = piece;
            while (*sub == ' ' || *sub == '\t') sub++;
            if (*sub == '\0') continue;

            bool err = false;
            NumberValue nv = math_eval(sub, shell_var_lookup, shell_var_set, self, &err);
            if (err) {
                fprintf(stderr, "Missing operand or invalid expression.\n");
                return 1;
            }
            last_result = (long long)math_to_double(nv);
        }

        if (_isatty(_fileno(stdin)) && !self->script_argc && !self->call_stack) {
            printf("%lld\n", last_result);
            fflush(stdout);
        }
        return 0;
    }

    /* Check set /p (prompt user) */
    if (_stricmp(argv[1], "/p") == 0) {
        if (argc < 3) return 1;
        char prompt_expr[NTZSH_MAX_INPUT] = {0};
        for (int i = 2; i < argc; i++) {
            strncat(prompt_expr, argv[i], sizeof(prompt_expr) - strlen(prompt_expr) - 1);
            if (i < argc - 1) strncat(prompt_expr, " ", sizeof(prompt_expr) - strlen(prompt_expr) - 1);
        }
        char *eq = strchr(prompt_expr, '=');
        if (eq) {
            *eq = '\0';
            char *v = prompt_expr;
            while (*v == ' ' || *v == '\t') v++;
            size_t vlen = strlen(v);
            if (vlen > 0) {
                char *vend = v + vlen - 1;
                while (vend > v && (*vend == ' ' || *vend == '\t')) *vend-- = '\0';
            }
            printf("%s", eq + 1);
            fflush(stdout);

            char input_val[NTZSH_MAX_INPUT] = {0};
            if (fgets(input_val, sizeof(input_val), stdin)) {
                char *nl = strchr(input_val, '\n');
                if (nl) *nl = '\0';
                char *cr = strchr(input_val, '\r');
                if (cr) *cr = '\0';
                SetEnvironmentVariableA(v, input_val);
                if (self->call_stack) local_var_set(self, v, input_val);
            }
        }
        return 0;
    }

    /* Normal set VAR=VALUE or set VAR prefix */
    for (int i = 1; i < argc; i++) {
        char *eq = strchr(argv[i], '=');
        if (eq) {
            *eq = '\0';
            SetEnvironmentVariableA(argv[i], eq + 1);
            if (self->call_stack) local_var_set(self, argv[i], eq + 1);
            *eq = '=';
        } else {
            char *env_block = GetEnvironmentStringsA();
            int matched = 0;
            if (env_block) {
                char *p = env_block;
                size_t prefix_len = strlen(argv[i]);
                while (*p) {
                    if (*p != '=' && _strnicmp(p, argv[i], prefix_len) == 0) {
                        printf("%s\n", p);
                        matched++;
                    }
                    p += strlen(p) + 1;
                }
                FreeEnvironmentStringsA(env_block);
            }
            if (matched == 0) {
                printf("Environment variable %s not defined\n", argv[i]);
                fflush(stdout);
                return 1;
            }
            fflush(stdout);
        }
    }
    return 0;
}

bool batch_eval_if_condition(Shell *self, const char *line, const char **then_branch, const char **else_branch) {
    if (!line) return false;
    if (then_branch) *then_branch = NULL;
    if (else_branch) *else_branch = NULL;

    const char *p = line;
    while (*p == ' ' || *p == '\t') p++;
    if (_strnicmp(p, "if ", 3) == 0) p += 3;
    while (*p == ' ' || *p == '\t') p++;

    bool case_insensitive = false;
    if (_strnicmp(p, "/i ", 3) == 0) {
        case_insensitive = true;
        p += 3;
        while (*p == ' ' || *p == '\t') p++;
    }

    bool is_not = false;
    if (_strnicmp(p, "not ", 4) == 0) {
        is_not = true;
        p += 4;
        while (*p == ' ' || *p == '\t') p++;
    }

    bool cond_result = false;

    if (_strnicmp(p, "defined ", 8) == 0) {
        p += 8;
        while (*p == ' ' || *p == '\t') p++;
        char var_name[128] = {0};
        size_t vi = 0;
        while (*p && *p != ' ' && *p != '\t' && *p != '(' && vi < sizeof(var_name) - 1) {
            var_name[vi++] = *p++;
        }
        var_name[vi] = '\0';
        char env_buf[4];
        bool is_def = (GetEnvironmentVariableA(var_name, env_buf, sizeof(env_buf)) > 0 ||
                       (self && local_var_get(self, var_name) != NULL));
        cond_result = is_def;
    } else if (_strnicmp(p, "exist ", 6) == 0) {
        p += 6;
        while (*p == ' ' || *p == '\t') p++;
        char file_path[MAX_PATH] = {0};
        size_t fi = 0;
        if (*p == '"') {
            p++;
            while (*p && *p != '"' && fi < sizeof(file_path) - 1) {
                file_path[fi++] = *p++;
            }
            if (*p == '"') p++;
        } else {
            while (*p && *p != ' ' && *p != '\t' && *p != '(' && fi < sizeof(file_path) - 1) {
                file_path[fi++] = *p++;
            }
        }
        file_path[fi] = '\0';
        char win32_path[MAX_PATH];
        path_to_win32(file_path, win32_path, sizeof(win32_path));
        DWORD attr = GetFileAttributesA(win32_path);
        cond_result = (attr != INVALID_FILE_ATTRIBUTES);
    } else if (_strnicmp(p, "errorlevel ", 11) == 0) {
        p += 11;
        while (*p == ' ' || *p == '\t') p++;
        int req_level = atoi(p);
        while (isdigit((unsigned char)*p)) p++;
        int cur_exit = self ? self->last_exit_code : 0;
        cond_result = (cur_exit >= req_level);
    } else {
        /* String or numeric comparison */
        char left[NTZSH_MAX_INPUT] = {0};
        size_t li = 0;
        if (*p == '"') {
            p++;
            while (*p && *p != '"' && li < sizeof(left) - 1) left[li++] = *p++;
            if (*p == '"') p++;
        } else {
            while (*p && *p != ' ' && *p != '\t' && *p != '=' && li < sizeof(left) - 1) {
                left[li++] = *p++;
            }
        }
        left[li] = '\0';
        while (*p == ' ' || *p == '\t') p++;

        char op[16] = {0};
        if (*p == '=' && *(p + 1) == '=') {
            strcpy(op, "==");
            p += 2;
        } else {
            size_t oi = 0;
            while (*p && *p != ' ' && *p != '\t' && *p != '"' && oi < sizeof(op) - 1) {
                op[oi++] = *p++;
            }
            op[oi] = '\0';
        }
        while (*p == ' ' || *p == '\t') p++;

        char right[NTZSH_MAX_INPUT] = {0};
        size_t ri = 0;
        if (*p == '"') {
            p++;
            while (*p && *p != '"' && ri < sizeof(right) - 1) right[ri++] = *p++;
            if (*p == '"') p++;
        } else {
            while (*p && *p != ' ' && *p != '\t' && *p != '(' && ri < sizeof(right) - 1) {
                right[ri++] = *p++;
            }
        }
        right[ri] = '\0';

        bool both_numbers = true;
        for (size_t a = 0; a < li; a++) { if (!isdigit((unsigned char)left[a]) && left[a] != '-') both_numbers = false; }
        for (size_t b = 0; b < ri; b++) { if (!isdigit((unsigned char)right[b]) && right[b] != '-') both_numbers = false; }
        if (li == 0 || ri == 0) both_numbers = false;

        int cmp = 0;
        if (both_numbers) {
            long long lnum = _atoi64(left);
            long long rnum = _atoi64(right);
            if (lnum < rnum) cmp = -1;
            else if (lnum > rnum) cmp = 1;
            else cmp = 0;
        } else {
            cmp = case_insensitive ? _stricmp(left, right) : strcmp(left, right);
        }

        if (strcmp(op, "==") == 0 || _stricmp(op, "EQU") == 0) cond_result = (cmp == 0);
        else if (_stricmp(op, "NEQ") == 0) cond_result = (cmp != 0);
        else if (_stricmp(op, "LSS") == 0) cond_result = (cmp < 0);
        else if (_stricmp(op, "LEQ") == 0) cond_result = (cmp <= 0);
        else if (_stricmp(op, "GTR") == 0) cond_result = (cmp > 0);
        else if (_stricmp(op, "GEQ") == 0) cond_result = (cmp >= 0);
    }

    if (is_not) cond_result = !cond_result;

    while (*p == ' ' || *p == '\t') p++;

    /* Find optional else */
    if (then_branch) *then_branch = p;

    /* Look for " else " outside quotes */
    const char *scan = p;
    bool in_q = false;
    while (*scan) {
        if (*scan == '"') in_q = !in_q;
        else if (!in_q && _strnicmp(scan, " else ", 6) == 0) {
            if (else_branch) *else_branch = scan + 6;
            break;
        }
        scan++;
    }

    return cond_result;
}
