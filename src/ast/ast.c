/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "ast.h"
#include "../core/shell.h"
#include "../core/zsh_omz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* ========================================================================= */
/*                          1. AST CONSTRUCTORS                              */
/* ========================================================================= */

ASTNode *ast_create_cmd(char **argv, int argc) {
    ASTNode *n = (ASTNode *)calloc(1, sizeof(ASTNode));
    if (!n) return NULL;
    n->type = AST_COMMAND;
    n->cmd.argc = argc;
    n->cmd.argv = (char **)malloc((size_t)(argc + 1) * sizeof(char *));
    if (!n->cmd.argv) { free(n); return NULL; }
    for (int i = 0; i < argc; i++) {
        n->cmd.argv[i] = _strdup(argv[i]);
        if (!n->cmd.argv[i]) {
            for (int j = 0; j < i; j++) free(n->cmd.argv[j]);
            free(n->cmd.argv);
            free(n);
            return NULL;
        }
    }
    n->cmd.argv[argc] = NULL;
    return n;
}

ASTNode *ast_create_if(ASTNode *cond, ASTNode *then_branch, ASTNode *else_branch) {
    ASTNode *n = (ASTNode *)calloc(1, sizeof(ASTNode));
    if (!n) {
        ast_destroy(cond);
        ast_destroy(then_branch);
        ast_destroy(else_branch);
        return NULL;
    }
    n->type = AST_IF;
    n->if_stmt.cond = cond;
    n->if_stmt.then_branch = then_branch;
    n->if_stmt.else_branch = else_branch;
    return n;
}

ASTNode *ast_create_for(const char *var, char **items, int item_count, ASTNode *body) {
    ASTNode *n = (ASTNode *)calloc(1, sizeof(ASTNode));
    if (!n) {
        ast_destroy(body);
        return NULL;
    }
    n->type = AST_FOR;
    n->for_loop.var_name = _strdup(var);
    n->for_loop.item_count = item_count;
    n->for_loop.items = (char **)malloc((size_t)(item_count + 1) * sizeof(char *));
    if (!n->for_loop.var_name || !n->for_loop.items) {
        free(n->for_loop.var_name);
        free(n->for_loop.items);
        free(n);
        ast_destroy(body);
        return NULL;
    }
    for (int i = 0; i < item_count; i++) {
        n->for_loop.items[i] = _strdup(items[i]);
        if (!n->for_loop.items[i]) {
            for (int j = 0; j < i; j++) free(n->for_loop.items[j]);
            free(n->for_loop.items);
            free(n->for_loop.var_name);
            free(n);
            ast_destroy(body);
            return NULL;
        }
    }
    n->for_loop.items[item_count] = NULL;
    n->for_loop.body = body;
    return n;
}

ASTNode *ast_create_while(ASTNode *cond, ASTNode *body, bool is_until) {
    ASTNode *n = (ASTNode *)calloc(1, sizeof(ASTNode));
    if (!n) {
        ast_destroy(cond);
        ast_destroy(body);
        return NULL;
    }
    n->type = is_until ? AST_UNTIL : AST_WHILE;
    n->while_loop.cond = cond;
    n->while_loop.body = body;
    return n;
}

ASTNode *ast_create_func(const char *name, ASTNode *body) {
    ASTNode *n = (ASTNode *)calloc(1, sizeof(ASTNode));
    if (!n) {
        ast_destroy(body);
        return NULL;
    }
    n->type = AST_FUNC_DEF;
    n->func_def.name = _strdup(name);
    if (!n->func_def.name) {
        free(n);
        ast_destroy(body);
        return NULL;
    }
    n->func_def.body = body;
    return n;
}

ASTNode *ast_create_seq(ASTNode *left, ASTNode *right, int op) {
    ASTNode *n = (ASTNode *)calloc(1, sizeof(ASTNode));
    if (!n) {
        ast_destroy(left);
        ast_destroy(right);
        return NULL;
    }
    n->type = AST_SEQUENCE;
    n->seq.left = left;
    n->seq.right = right;
    n->seq.op = op;
    return n;
}

ASTNode *ast_create_arith(const char *expr) {
    ASTNode *n = (ASTNode *)calloc(1, sizeof(ASTNode));
    if (!n) return NULL;
    n->type = AST_ARITH;
    n->arith.expr = _strdup(expr ? expr : "");
    return n;
}

static ASTNode *ast_create_raw_line(const char *line) {
    ASTNode *n = (ASTNode *)calloc(1, sizeof(ASTNode));
    if (!n) return NULL;
    n->type = AST_RAW_LINE;
    n->raw_line.line = _strdup(line ? line : "");
    return n;
}

void ast_destroy(ASTNode *node) {
    while (node) {
        ASTNode *next = node->next;
        switch (node->type) {
            case AST_COMMAND:
                for (int i = 0; i < node->cmd.argc; i++) free(node->cmd.argv[i]);
                free(node->cmd.argv);
                break;
            case AST_IF:
                ast_destroy(node->if_stmt.cond);
                ast_destroy(node->if_stmt.then_branch);
                ast_destroy(node->if_stmt.else_branch);
                break;
            case AST_FOR:
            case AST_SELECT:
                free(node->for_loop.var_name);
                for (int i = 0; i < node->for_loop.item_count; i++) free(node->for_loop.items[i]);
                free(node->for_loop.items);
                ast_destroy(node->for_loop.body);
                break;
            case AST_WHILE:
            case AST_UNTIL:
                ast_destroy(node->while_loop.cond);
                ast_destroy(node->while_loop.body);
                break;
            case AST_FUNC_DEF:
                free(node->func_def.name);
                ast_destroy(node->func_def.body);
                break;
            case AST_BLOCK:
                ast_destroy(node->block.first);
                break;
            case AST_ARITH:
                free(node->arith.expr);
                break;
            case AST_SEQUENCE:
                ast_destroy(node->seq.left);
                ast_destroy(node->seq.right);
                break;
            case AST_CASE:
                free(node->case_stmt.word);
                for (int i = 0; i < node->case_stmt.arm_count; i++) {
                    free(node->case_stmt.arms[i].pattern);
                    ast_destroy(node->case_stmt.arms[i].body);
                }
                free(node->case_stmt.arms);
                break;
            case AST_ALWAYS:
                ast_destroy(node->always_stmt.try_body);
                ast_destroy(node->always_stmt.always_body);
                break;
            case AST_RAW_LINE:
                free(node->raw_line.line);
                free(node->raw_line.heredoc_body);
                break;
            case AST_FOR_ARITH:
                free(node->for_arith.init_expr);
                free(node->for_arith.cond_expr);
                free(node->for_arith.step_expr);
                ast_destroy(node->for_arith.body);
                break;
            case AST_ANON_FUNC:
                ast_destroy(node->anon_func.body);
                for (int i = 0; i < node->anon_func.argc; i++) free(node->anon_func.argv[i]);
                free(node->anon_func.argv);
                break;
            case AST_REDIR:
                ast_destroy(node->redir.inner);
                free(node->redir.redir_str);
                break;
            case AST_PIPELINE:
                ast_destroy(node->pipeline.left);
                ast_destroy(node->pipeline.right);
                break;
            case AST_NOT:
                ast_destroy(node->not_stmt.child);
                break;
        }
        free(node);
        node = next;
    }
}

/* ========================================================================= */
/*                          2. GLOB PATTERN HELPERS                          */
/* ========================================================================= */

static bool glob_match(const char *pat, const char *str) {
    const char *star_pat = NULL;
    const char *star_str = NULL;

    while (*str) {
        if (*pat == '*') {
            while (*pat == '*') pat++;
            if (*pat == '\0') return true;
            star_pat = pat;
            star_str = str;
        } else if (*pat == '?') {
            pat++;
            str++;
        } else if (*pat == '[') {
            const char *p = pat + 1;
            bool negate = false;
            if (*p == '!' || *p == '^') { negate = true; p++; }
            bool match = false;
            while (*p && *p != ']') {
                if (*(p + 1) == '-' && *(p + 2) && *(p + 2) != ']') {
                    unsigned char start_c = (unsigned char)*p;
                    unsigned char end_c = (unsigned char)*(p + 2);
                    unsigned char sc = (unsigned char)*str;
                    if (sc >= start_c && sc <= end_c) match = true;
                    p += 3;
                } else {
                    if (*p == *str) match = true;
                    p++;
                }
            }
            if (*p != ']') {
                if (*pat == *str) {
                    pat++;
                    str++;
                } else if (star_pat) {
                    pat = star_pat;
                    str = ++star_str;
                } else {
                    return false;
                }
            } else {
                p++;
                if (negate ? match : !match) {
                    if (star_pat) {
                        pat = star_pat;
                        str = ++star_str;
                    } else {
                        return false;
                    }
                } else {
                    pat = p;
                    str++;
                }
            }
        } else if (*pat == *str) {
            pat++;
            str++;
        } else if (star_pat) {
            pat = star_pat;
            str = ++star_str;
        } else {
            return false;
        }
    }
    while (*pat == '*') pat++;
    return *pat == '\0';
}

static bool case_pattern_match(const char *patterns, const char *str) {
    char pat_buf[NTZSH_MAX_INPUT];
    const char *p = patterns;
    while (*p) {
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '(') p++;
        const char *end = p;
        while (*end && *end != '|' && *end != ')') end++;
        size_t len = (size_t)(end - p);
        if (len >= sizeof(pat_buf)) len = sizeof(pat_buf) - 1;
        memcpy(pat_buf, p, len);
        pat_buf[len] = '\0';
        while (len > 0 && (pat_buf[len - 1] == ' ' || pat_buf[len - 1] == '\t')) {
            pat_buf[--len] = '\0';
        }
        if (pat_buf[0] != '\0' && glob_match(pat_buf, str)) return true;
        p = end;
        if (*p == '|') p++;
        else if (*p == ')') { p++; break; }
    }
    return false;
}

/* ========================================================================= */
/*                          3. AST EXECUTION ENGINE                          */
/* ========================================================================= */

static int ast_eval_cond(Shell *self, ASTNode *cond) {
    bool prev_err = self->opt_errexit;
    self->opt_errexit = false;
    int rc = ast_execute(self, cond);
    self->opt_errexit = prev_err;
    return rc;
}

int ast_execute(Shell *self, ASTNode *node) {
    if (!self || !node || !self->running) return 0;
    int ret = 0;

    while (node && self->running && !self->is_returning && !self->is_breaking && !self->is_continuing) {
        switch (node->type) {
        case AST_RAW_LINE: {
            if (!node->raw_line.line || !node->raw_line.line[0]) { ret = 0; break; }
            if (node->raw_line.heredoc_body) {
                redir_set_pending_heredoc(node->raw_line.heredoc_body);
                redir_set_pending_heredoc_quoted(node->raw_line.heredoc_quoted);
            }
            ret = self->vptr->execute_line(self, node->raw_line.line);
            if (self->opt_errexit && !self->suppress_errexit && ret != 0) return ret;
            break;
        }

        case AST_COMMAND: {
            if (node->cmd.argc == 0) { ret = 0; break; }
            const char *cmd_name = node->cmd.argv[0];

            if (strcmp(cmd_name, "local") == 0 || strcmp(cmd_name, "typeset") == 0) {
                if (!self->call_stack) {
                    fprintf(stderr, "ntzsh: %s: can only be used in a function\n", cmd_name);
                    return 1;
                }
                for (int i = 1; i < node->cmd.argc; i++) {
                    char *eq = strchr(node->cmd.argv[i], '=');
                    if (eq) {
                        *eq = '\0';
                        local_var_set(self, node->cmd.argv[i], eq + 1);
                        SetEnvironmentVariableA(node->cmd.argv[i], eq + 1);
                        *eq = '=';
                    } else {
                        local_var_set(self, node->cmd.argv[i], "");
                    }
                }
                return 0;
            }

            if (strcmp(cmd_name, "return") == 0) {
                self->is_returning = true;
                self->return_code = (node->cmd.argc > 1) ? atoi(node->cmd.argv[1]) : self->last_exit_code;
                self->last_exit_code = self->return_code;
                return self->return_code;
            }

            if (strcmp(cmd_name, "break") == 0) {
                self->is_breaking = true;
                return 0;
            }
            if (strcmp(cmd_name, "continue") == 0) {
                self->is_continuing = true;
                return 0;
            }

            UserFunc *uf = func_table_get(self, cmd_name);
            if (uf) {
                if (!call_frame_push(self, node->cmd.argc - 1, node->cmd.argv + 1)) {
                    self->last_exit_code = 1;
                    return 1;
                }
                if (!uf->body) {
                    ret = 0;
                } else if (uf->body->type == AST_COMMAND && uf->body->cmd.argc == 1) {
                    ret = ast_execute_script(self, uf->body->cmd.argv[0]);
                } else {
                    ret = ast_execute(self, uf->body);
                }
                call_frame_pop(self);
                self->is_returning = false;
                self->last_exit_code = ret;
                return ret;
            }

            char *line_rebuilt = (char *)calloc(1, NTZSH_MAX_INPUT);
            if (!line_rebuilt) {
                self->last_exit_code = 1;
                return 1;
            }
            char *dst = line_rebuilt;
            for (int i = 0; i < node->cmd.argc; i++) {
                if (i > 0) {
                    if ((size_t)(dst - line_rebuilt) + 1 >= NTZSH_MAX_INPUT) break;
                    *dst++ = ' ';
                }
                if ((size_t)(dst - line_rebuilt) + 1 >= NTZSH_MAX_INPUT) break;
                *dst++ = '\'';
                for (const char *src = node->cmd.argv[i]; src && *src; src++) {
                    if (*src == '\'') {
                        const char escaped_quote[] = "'\\''";
                        size_t needed = strlen(escaped_quote);
                        if ((size_t)(dst - line_rebuilt) + needed + 1 >= NTZSH_MAX_INPUT) {
                            free(line_rebuilt);
                            self->last_exit_code = 1;
                            return 1;
                        }
                        memcpy(dst, escaped_quote, needed);
                        dst += needed;
                    } else {
                        if ((size_t)(dst - line_rebuilt) + 2 >= NTZSH_MAX_INPUT) {
                            free(line_rebuilt);
                            self->last_exit_code = 1;
                            return 1;
                        }
                        *dst++ = *src;
                    }
                }
                if ((size_t)(dst - line_rebuilt) + 1 < NTZSH_MAX_INPUT) *dst++ = '\'';
            }
            *dst = '\0';
            if (dst == line_rebuilt + NTZSH_MAX_INPUT - 1) {
                free(line_rebuilt);
                self->last_exit_code = 1;
                return 1;
            }
            ret = shell_execute_pipeline(self, line_rebuilt);
            free(line_rebuilt);
            break;
        }

        case AST_IF: {
            int cond_res = ast_eval_cond(self, node->if_stmt.cond);
            if (cond_res == 0) {
                ret = ast_execute(self, node->if_stmt.then_branch);
            } else if (node->if_stmt.else_branch) {
                ret = ast_execute(self, node->if_stmt.else_branch);
            }
            break;
        }

        case AST_WHILE: {
            while (self->running && !self->is_returning) {
                int cond_res = ast_eval_cond(self, node->while_loop.cond);
                if (cond_res != 0) break;
                ret = ast_execute(self, node->while_loop.body);
                if (self->is_breaking) { self->is_breaking = false; break; }
                if (self->is_continuing) { self->is_continuing = false; }
            }
            break;
        }

        case AST_UNTIL: {
            while (self->running && !self->is_returning) {
                int cond_res = ast_eval_cond(self, node->while_loop.cond);
                if (cond_res == 0) break;
                ret = ast_execute(self, node->while_loop.body);
                if (self->is_breaking) { self->is_breaking = false; break; }
                if (self->is_continuing) { self->is_continuing = false; }
            }
            break;
        }

        case AST_FOR: {
            char *exp_argv[NTZSH_MAX_ARGS];
            int exp_argc = 1;
            exp_argv[0] = "for";
            char *exp_bufs[NTZSH_MAX_ARGS] = {0};
            for (int i = 0; i < node->for_loop.item_count && exp_argc < NTZSH_MAX_ARGS - 1; i++) {
                const char *raw_item = node->for_loop.items[i];
                const char *arr_name = NULL;
                char name_buf[128] = {0};
                if (raw_item && raw_item[0] == '$') {
                    const char *p = raw_item + 1;
                    if (*p == '{') {
                        p++;
                        size_t nl = 0;
                        while (*p && *p != '}' && *p != '[' && nl < sizeof(name_buf) - 1) name_buf[nl++] = *p++;
                        name_buf[nl] = '\0';
                        if (strcmp(p, "}") == 0 || strcmp(p, "[@]}") == 0 || strcmp(p, "[*]}") == 0) {
                            arr_name = name_buf;
                        }
                    } else if (isalpha((unsigned char)*p) || *p == '_') {
                        size_t nl = 0;
                        while (*p && (isalnum((unsigned char)*p) || *p == '_') && nl < sizeof(name_buf) - 1) name_buf[nl++] = *p++;
                        name_buf[nl] = '\0';
                        if (*p == '\0') arr_name = name_buf;
                    }
                }
                if (raw_item && (strcmp(raw_item, "$@") == 0 || strcmp(raw_item, "${@}") == 0 ||
                                 strcmp(raw_item, "\"$@\"") == 0 || strcmp(raw_item, "\"${@}\"") == 0)) {
                    int pcnt = self->call_stack ? self->call_stack->argc : self->script_argc;
                    char **pv = self->call_stack ? self->call_stack->argv : self->script_argv;
                    for (int pi = 0; pv && pi < pcnt && exp_argc < NTZSH_MAX_ARGS - 1; pi++) {
                        char *dup_elem = _strdup(pv[pi] ? pv[pi] : "");
                        if (dup_elem) exp_argv[exp_argc++] = dup_elem;
                    }
                    continue;
                }
                if (arr_name && zsh_array_exists(self, arr_name)) {
                    int alen = zsh_array_len(self, arr_name);
                    for (int ai = 1; ai <= alen && exp_argc < NTZSH_MAX_ARGS - 1; ai++) {
                        const char *elem = zsh_array_get_elem(self, arr_name, ai);
                        if (elem) {
                            char *dup_elem = _strdup(elem);
                            if (dup_elem) {
                                exp_argv[exp_argc++] = dup_elem;
                            }
                        }
                    }
                    continue;
                }
                char *expanded = (char *)malloc(NTZSH_MAX_INPUT);
                if (!expanded) {
                    exp_argv[exp_argc++] = node->for_loop.items[i];
                } else {
                    shell_expand_variables(self, raw_item, expanded, NTZSH_MAX_INPUT);
                    bool was_quoted = (raw_item && (raw_item[0] == '"' || raw_item[0] == '\''));
                    if (!was_quoted && (self->opt_posix || self->opt_sh_word_split) && strchr(expanded, ' ') != NULL) {
                        char *sp = expanded;
                        while (*sp && exp_argc < NTZSH_MAX_ARGS - 1) {
                            while (*sp == ' ' || *sp == '\t') sp++;
                            if (!*sp) break;
                            char tok_buf[NTZSH_MAX_INPUT];
                            size_t ti = 0;
                            bool sq = false, dq = false;
                            while (*sp && ti < sizeof(tok_buf) - 1) {
                                if (!sq && !dq && (*sp == ' ' || *sp == '\t')) break;
                                if (*sp == '\'' && !dq) { sq = !sq; sp++; continue; }
                                if (*sp == '"' && !sq) { dq = !dq; sp++; continue; }
                                if (*sp == '\\' && !sq && sp[1]) sp++;
                                tok_buf[ti++] = *sp++;
                            }
                            tok_buf[ti] = '\0';
                            char *dup_tok = _strdup(tok_buf);
                            if (dup_tok) exp_argv[exp_argc++] = dup_tok;
                        }
                        free(expanded);
                    } else {
                        exp_bufs[i] = expanded;
                        exp_argv[exp_argc++] = expanded;
                    }
                }
            }
            exp_argv[exp_argc] = NULL;
            /* Track array duplicates so they are freed after the loop */
            char *arr_dups[NTZSH_MAX_ARGS] = {0};
            int arr_dup_cnt = 0;
            for (int k = 1; k < exp_argc; k++) {
                bool is_buf_or_raw = false;
                for (int i = 0; i < node->for_loop.item_count; i++) {
                    if (exp_argv[k] == exp_bufs[i] || exp_argv[k] == node->for_loop.items[i]) {
                        is_buf_or_raw = true;
                        break;
                    }
                }
                if (!is_buf_or_raw && arr_dup_cnt < NTZSH_MAX_ARGS) {
                    arr_dups[arr_dup_cnt++] = exp_argv[k];
                }
            }
            char *glob_pool = NULL;
            zsh_expand_globs_argv(self, &exp_argc, exp_argv, &glob_pool);
            for (int i = 1; i < exp_argc && self->running && !self->is_returning; i++) {
                SetEnvironmentVariableA(node->for_loop.var_name, exp_argv[i]);
                if (self->call_stack) local_var_set(self, node->for_loop.var_name, exp_argv[i]);
                ret = ast_execute(self, node->for_loop.body);
                if (self->is_breaking) { self->is_breaking = false; break; }
                if (self->is_continuing) { self->is_continuing = false; }
            }
            free(glob_pool);
            for (int i = 0; i < arr_dup_cnt; i++) free(arr_dups[i]);
            for (int i = 0; i < node->for_loop.item_count; i++) free(exp_bufs[i]);
            break;
        }

        case AST_FOR_ARITH: {
            char *scratch = (char *)malloc(NTZSH_MAX_INPUT);
            if (!scratch) { ret = 1; break; }
            if (node->for_arith.init_expr && node->for_arith.init_expr[0]) {
                bool err = false;
                shell_expand_variables(self, node->for_arith.init_expr, scratch, NTZSH_MAX_INPUT);
                math_eval(scratch, shell_var_lookup, shell_var_set, self, &err);
            }
            while (self->running && !self->is_returning) {
                if (node->for_arith.cond_expr && node->for_arith.cond_expr[0]) {
                    bool err = false;
                    shell_expand_variables(self, node->for_arith.cond_expr, scratch, NTZSH_MAX_INPUT);
                    NumberValue nv = math_eval(scratch, shell_var_lookup, shell_var_set, self, &err);
                    bool truth = (nv.type == NUM_FLOAT) ? (nv.fval != 0.0) : (nv.ival != 0);
                    if (!truth || err) break;
                }
                ret = ast_execute(self, node->for_arith.body);
                if (self->is_breaking) { self->is_breaking = false; break; }
                if (self->is_continuing) { self->is_continuing = false; }
                if (node->for_arith.step_expr && node->for_arith.step_expr[0]) {
                    bool err = false;
                    shell_expand_variables(self, node->for_arith.step_expr, scratch, NTZSH_MAX_INPUT);
                    math_eval(scratch, shell_var_lookup, shell_var_set, self, &err);
                }
            }
            free(scratch);
            break;
        }

        case AST_SELECT: {
            while (self->running && !self->is_returning) {
                for (int i = 0; i < node->for_loop.item_count; i++) {
                    printf("%d) %s\n", i + 1, node->for_loop.items[i]);
                }
                char ps3[64] = "?# ";
                GetEnvironmentVariableA("PS3", ps3, sizeof(ps3));
                fputs(ps3, stdout);
                fflush(stdout);
                char input_line[256];
                if (!fgets(input_line, sizeof(input_line), stdin)) break;
                int choice = atoi(input_line);
                if (choice >= 1 && choice <= node->for_loop.item_count) {
                    const char *sel = node->for_loop.items[choice - 1];
                    SetEnvironmentVariableA(node->for_loop.var_name, sel);
                    if (self->call_stack) local_var_set(self, node->for_loop.var_name, sel);
                    SetEnvironmentVariableA("REPLY", input_line);
                } else {
                    SetEnvironmentVariableA(node->for_loop.var_name, "");
                    if (self->call_stack) local_var_set(self, node->for_loop.var_name, "");
                    SetEnvironmentVariableA("REPLY", input_line);
                }
                ret = ast_execute(self, node->for_loop.body);
                if (self->is_breaking) { self->is_breaking = false; break; }
                if (self->is_continuing) { self->is_continuing = false; }
            }
            break;
        }

        case AST_CASE: {
            char *expanded_word = (char *)calloc(1, NTZSH_MAX_INPUT);
            if (!expanded_word) { ret = 1; break; }
            if (node->case_stmt.word) {
                shell_expand_variables(self, node->case_stmt.word, expanded_word, NTZSH_MAX_INPUT);
            }
            bool matched = false;
            bool fallthrough = false;
            for (int i = 0; i < node->case_stmt.arm_count && self->running && !self->is_returning; i++) {
                CaseArm *arm = &node->case_stmt.arms[i];
                if (fallthrough || (!matched && case_pattern_match(arm->pattern, expanded_word))) {
                    matched = true;
                    ret = ast_execute(self, arm->body);
                    fallthrough = arm->fallthrough;
                    if (!fallthrough) break;
                } else {
                    fallthrough = false;
                }
            }
            free(expanded_word);
            break;
        }

        case AST_ALWAYS: {
            ret = ast_execute(self, node->always_stmt.try_body);
            if (node->always_stmt.always_body) {
                bool prev_ret = self->is_returning;
                self->is_returning = false;
                ast_execute(self, node->always_stmt.always_body);
                self->is_returning = prev_ret;
            }
            break;
        }

        case AST_ANON_FUNC: {
            if (call_frame_push(self, node->anon_func.argc, node->anon_func.argv)) {
                ret = ast_execute(self, node->anon_func.body);
                self->is_returning = false;
                call_frame_pop(self);
            } else {
                ret = 1;
            }
            break;
        }

        case AST_FUNC_DEF: {
            func_table_set(self, node->func_def.name, node->func_def.body);
            node->func_def.body = NULL;
            ret = 0;
            break;
        }

        case AST_BLOCK: {
            ret = ast_execute(self, node->block.first);
            break;
        }

        case AST_ARITH: {
            bool err = false;
            char *expanded_expr = (char *)malloc(NTZSH_MAX_INPUT);
            if (!expanded_expr) { ret = 1; break; }
            shell_expand_variables(self, node->arith.expr, expanded_expr, NTZSH_MAX_INPUT);
            NumberValue nv = math_eval(expanded_expr, shell_var_lookup, shell_var_set, self, &err);
            free(expanded_expr);
            bool truth = (nv.type == NUM_FLOAT) ? (nv.fval != 0.0) : (nv.ival != 0);
            ret = (truth && !err) ? 0 : 1;
            self->last_exit_code = ret;
            break;
        }

        case AST_SEQUENCE: {
            ret = ast_execute(self, node->seq.left);
            if (self->is_returning || self->is_breaking || self->is_continuing) return ret;

            if (node->seq.op == 0) {
                ret = ast_execute(self, node->seq.right);
            } else if (node->seq.op == 1) {
                if (ret == 0) ret = ast_execute(self, node->seq.right);
            } else if (node->seq.op == 2) {
                if (ret != 0) ret = ast_execute(self, node->seq.right);
            }
            break;
        }

        case AST_REDIR: {
            char *expanded = (char *)malloc(NTZSH_MAX_INPUT);
            char *preproc = (char *)malloc(NTZSH_MAX_INPUT);
            if (!expanded || !preproc) {
                free(expanded);
                free(preproc);
                ret = 1;
                break;
            }
            shell_expand_variables(self, node->redir.redir_str ? node->redir.redir_str : "", expanded, NTZSH_MAX_INPUT);
            redir_preprocess(expanded, preproc, NTZSH_MAX_INPUT);

            char *rargv[65];
            int rargc = 0;
            rargv[rargc++] = _strdup("compound");
            const char *rp = preproc;
            while (*rp && rargc < 64) {
                while (*rp == ' ' || *rp == '\t') rp++;
                if (!*rp) break;
                char tok[NTZSH_MAX_PATH];
                int ti = 0;
                while (*rp && *rp != ' ' && *rp != '\t' && ti < (int)sizeof(tok) - 1) {
                    if (*rp == '"' || *rp == '\'') {
                        char q = *rp++;
                        while (*rp && *rp != q && ti < (int)sizeof(tok) - 1) tok[ti++] = *rp++;
                        if (*rp == q) rp++;
                    } else {
                        tok[ti++] = *rp++;
                    }
                }
                tok[ti] = '\0';
                rargv[rargc++] = _strdup(tok);
            }
            rargv[rargc] = NULL;

            char *orig_ptrs[65];
            int orig_rargc = rargc;
            for (int i = 0; i < orig_rargc; i++) orig_ptrs[i] = rargv[i];

            RedirInfo rinfo;
            RedirContext rctx;
            if (!redir_extract(&rargc, rargv, &rinfo) || !redir_apply_crt(&rinfo, &rctx)) {
                redir_info_free(&rinfo);
                for (int i = 0; i < orig_rargc; i++) free(orig_ptrs[i]);
                free(expanded);
                free(preproc);
                ret = 1;
                break;
            }
            redir_info_free(&rinfo);
            for (int i = 0; i < orig_rargc; i++) free(orig_ptrs[i]);
            free(expanded);
            free(preproc);
            ret = ast_execute(self, node->redir.inner);
            redir_restore_crt(&rctx);
            break;
        }

        case AST_PIPELINE: {
            char tdir[MAX_PATH], tfile[MAX_PATH];
            if (!GetTempPathA(sizeof(tdir), tdir) || !GetTempFileNameA(tdir, "nzp", 0, tfile)) {
                ret = 1;
                break;
            }
            int lret = 0, rret = 1;
            RedirInfo linfo;
            RedirContext lctx;
            memset(&linfo, 0, sizeof(linfo));
            linfo.has_stdout = true;
            strncpy(linfo.stdout_file, tfile, sizeof(linfo.stdout_file) - 1);
            if (redir_apply_crt(&linfo, &lctx)) {
                lret = ast_execute(self, node->pipeline.left);
                fflush(stdout);
                redir_restore_crt(&lctx);
            } else {
                DeleteFileA(tfile);
                ret = 1;
                break;
            }

            RedirInfo rinfo;
            RedirContext rctx;
            memset(&rinfo, 0, sizeof(rinfo));
            rinfo.has_stdin = true;
            strncpy(rinfo.stdin_file, tfile, sizeof(rinfo.stdin_file) - 1);
            if (redir_apply_crt(&rinfo, &rctx)) {
                rret = ast_execute(self, node->pipeline.right);
                redir_restore_crt(&rctx);
            } else {
                rret = 1;
            }
            self->pipestatus[0] = lret;
            self->pipestatus[1] = rret;
            self->pipestatus_count = 2;
            ret = self->opt_pipefail ? ((rret != 0) ? rret : lret) : rret;
            DeleteFileA(tfile);
            break;
        }

        case AST_NOT: {
            bool prev_sup = self->suppress_errexit;
            self->suppress_errexit = true;
            int inner_ret = ast_execute(self, node->not_stmt.child);
            self->suppress_errexit = prev_sup;
            ret = (inner_ret == 0) ? 1 : 0;
            break;
        }
    }
        self->last_exit_code = ret;
        shell_check_pending_traps(self);
        if (ret != 0) shell_fire_err_trap(self, ret);
        if (self->is_returning || self->is_breaking || self->is_continuing) break;
        node = node->next;
    }

    self->last_exit_code = ret;
    return ret;
}

/* ========================================================================= */
/*                   4. STRUCTURED LEXER (TOKEN + QUOTED FLAG)               */
/* ========================================================================= */

typedef enum {
    ATOK_EOF = 0,
    ATOK_NEWLINE,
    ATOK_SEMI,       /* ; */
    ATOK_DSEMI,      /* ;; */
    ATOK_SEMI_AND,   /* ;& */
    ATOK_SEMI_PIPE,  /* ;| */
    ATOK_AND_IF,     /* && */
    ATOK_OR_IF,      /* || */
    ATOK_PIPE,       /* | */
    ATOK_LBRACE,     /* { */
    ATOK_RBRACE,     /* } */
    ATOK_DPAREN_L,   /* (( */
    ATOK_DPAREN_R,   /* )) */
    ATOK_HEREDOC,    /* heredoc body */
    ATOK_WORD
} AstTokenKind;

typedef struct AstToken {
    AstTokenKind kind;
    char *text;
    bool quoted;
} AstToken;

typedef struct AstTokenList {
    AstToken *items;
    int count;
    int cap;
} AstTokenList;

static void tok_push(AstTokenList *list, AstTokenKind kind, const char *text, bool quoted) {
    if (list->count == list->cap) {
        int new_cap = list->cap ? list->cap * 2 : 64;
        AstToken *grown = (AstToken *)realloc(list->items, (size_t)new_cap * sizeof(AstToken));
        if (!grown) return;
        list->items = grown;
        list->cap = new_cap;
    }
    list->items[list->count].kind = kind;
    list->items[list->count].text = text ? _strdup(text) : NULL;
    list->items[list->count].quoted = quoted;
    list->count++;
}

static void tok_list_free(AstTokenList *list) {
    for (int i = 0; i < list->count; i++) free(list->items[i].text);
    free(list->items);
    list->items = NULL;
    list->count = 0;
    list->cap = 0;
}

static void ast_tokenize(const char *src, AstTokenList *out) {
    memset(out, 0, sizeof(*out));
    const char *p = src ? src : "";
    char pending_delim[128] = {0};
    bool pending_strip_tabs = false;
    bool pending_quoted = false;
    bool expecting_delim = false;

    while (*p) {
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '\0') break;

        if (*p == '\r' || *p == '\n') {
            if (*p == '\r' && *(p + 1) == '\n') p += 2;
            else p++;
            if (pending_delim[0] != '\0') {
                char hbody[NTZSH_MAX_INPUT] = {0};
                while (*p) {
                    char hline[NTZSH_MAX_INPUT];
                    size_t hi = 0;
                    while (*p && *p != '\n' && *p != '\r' && hi < sizeof(hline) - 1) {
                        hline[hi++] = *p++;
                    }
                    hline[hi] = '\0';
                    if (*p == '\r' && *(p + 1) == '\n') p += 2;
                    else if (*p == '\n' || *p == '\r') p++;

                    const char *ptest = hline;
                    if (pending_strip_tabs) while (*ptest == '\t') ptest++;
                    if (strcmp(ptest, pending_delim) == 0) break;
                    const char *ptake = hline;
                    if (pending_strip_tabs) while (*ptake == '\t') ptake++;
                    if (strlen(hbody) + strlen(ptake) + 2 < sizeof(hbody)) {
                        strcat(hbody, ptake);
                        strcat(hbody, "\n");
                    }
                }
                tok_push(out, ATOK_HEREDOC, hbody, pending_quoted);
                pending_delim[0] = '\0';
                pending_strip_tabs = false;
                pending_quoted = false;
                expecting_delim = false;
            }
            tok_push(out, ATOK_NEWLINE, "\n", false);
            continue;
        }
        if (*p == '#') {
            while (*p && *p != '\n' && *p != '\r') p++;
            continue;
        }
        if (p[0] == '\\' && (p[1] == '\n' || (p[1] == '\r' && p[2] == '\n'))) {
            p += (p[1] == '\r') ? 3 : 2;
            continue;
        }

        if (p[0] == '&' && p[1] == '&') { tok_push(out, ATOK_AND_IF, "&&", false); p += 2; continue; }
        if (p[0] == '|' && p[1] == '|') { tok_push(out, ATOK_OR_IF, "||", false); p += 2; continue; }
        if (*p == '|') { tok_push(out, ATOK_PIPE, "|", false); p++; continue; }
        if (p[0] == '(' && p[1] == '(') { tok_push(out, ATOK_DPAREN_L, "((", false); p += 2; continue; }
        if (p[0] == ')' && p[1] == ')') { tok_push(out, ATOK_DPAREN_R, "))", false); p += 2; continue; }
        if (p[0] == ';' && p[1] == ';') { tok_push(out, ATOK_DSEMI, ";;", false); p += 2; continue; }
        if (p[0] == ';' && p[1] == '&') { tok_push(out, ATOK_SEMI_AND, ";&", false); p += 2; continue; }
        if (p[0] == ';' && p[1] == '|') { tok_push(out, ATOK_SEMI_PIPE, ";|", false); p += 2; continue; }
        if (*p == ';') { tok_push(out, ATOK_SEMI, ";", false); p++; continue; }
        if (*p == '{') { tok_push(out, ATOK_LBRACE, "{", false); p++; continue; }
        if (*p == '}') { tok_push(out, ATOK_RBRACE, "}", false); p++; continue; }

        char word[NTZSH_MAX_INPUT];
        char *w = word;
        char *wend = word + sizeof(word) - 1;
        bool was_quoted = false;

        while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n' && *p != ';' && w < wend) {
            if ((p[0] == '&' && p[1] == '&') || (p[0] == '|' && p[1] == '|') ||
                (*p == '|' && !(w > word && *(w - 1) == '>')) ||
                (p[0] == ')' && p[1] == ')') || (*p == '{' && w == word) || (*p == '}' && w == word)) {
                break;
            }
            if (*p == '$' && *(p + 1) == '\'') {
                was_quoted = true;
                if (w + 2 < wend) { *w++ = *p++; *w++ = *p++; }
                while (*p && *p != '\'' && w < wend) {
                    if (*p == '\\' && *(p + 1) && w + 2 < wend) { *w++ = *p++; *w++ = *p++; }
                    else *w++ = *p++;
                }
                if (*p == '\'' && w < wend) *w++ = *p++;
            } else if (*p == '"' || *p == '\'') {
                char q = *p++;
                was_quoted = true;
                *w++ = q;
                while (*p && *p != q && w < wend) {
                    if (q == '"' && *p == '\\' && *(p + 1) && w + 2 < wend) { *w++ = *p++; }
                    *w++ = *p++;
                }
                if (*p == q && w < wend) *w++ = *p++;
            } else if (*p == '$' && *(p + 1) == '(') {
                if (w + 2 < wend) { *w++ = *p++; *w++ = *p++; }
                int pdepth = 1;
                while (*p && pdepth > 0 && w < wend) {
                    if (*p == '(') pdepth++;
                    else if (*p == ')') pdepth--;
                    *w++ = *p++;
                }
            } else if (*p == '\\' && *(p + 1)) {
                was_quoted = true;
                if (w + 2 < wend) { *w++ = *p++; *w++ = *p++; }
                else break;
            } else {
                *w++ = *p++;
            }
        }
        *w = '\0';
        if (w > word) {
            if (expecting_delim && pending_delim[0] == '\0') {
                size_t wl = strlen(word);
                if ((word[0] == '\'' || word[0] == '"') && wl >= 2 && word[wl - 1] == word[0]) {
                    pending_quoted = true;
                    size_t dl = wl - 2;
                    if (dl >= sizeof(pending_delim)) dl = sizeof(pending_delim) - 1;
                    memcpy(pending_delim, word + 1, dl);
                    pending_delim[dl] = '\0';
                } else {
                    pending_quoted = false;
                    strncpy(pending_delim, word, sizeof(pending_delim) - 1);
                    pending_delim[sizeof(pending_delim) - 1] = '\0';
                }
                expecting_delim = false;
            } else if (!was_quoted && (w - word) >= 2 && word[0] == '<' && word[1] == '<' && word[2] != '<') {
                const char *dp = word + 2;
                pending_strip_tabs = (*dp == '-');
                if (pending_strip_tabs) dp++;
                if (*dp) {
                    size_t dl = strlen(dp);
                    if ((dp[0] == '\'' || dp[0] == '"') && dl >= 2 && dp[dl - 1] == dp[0]) {
                        size_t cl = dl - 2;
                        if (cl >= sizeof(pending_delim)) cl = sizeof(pending_delim) - 1;
                        memcpy(pending_delim, dp + 1, cl);
                        pending_delim[cl] = '\0';
                    } else {
                        strncpy(pending_delim, dp, sizeof(pending_delim) - 1);
                        pending_delim[sizeof(pending_delim) - 1] = '\0';
                    }
                    expecting_delim = false;
                } else {
                    expecting_delim = true;
                }
            }
            tok_push(out, ATOK_WORD, word, was_quoted);
        }
    }
    tok_push(out, ATOK_EOF, "", false);
}

/* ========================================================================= */
/*                   5. RECURSIVE-DESCENT ZSH/POSIX PARSER                   */
/* ========================================================================= */

typedef struct AstParser {
    AstToken *toks;
    int count;
    int pos;
    int depth;
} AstParser;

static AstToken *p_peek(AstParser *P) {
    static AstToken eof_tok = { .kind = ATOK_EOF, .text = "" };
    if (!P || !P->toks || P->count <= 0) return &eof_tok;
    return (P->pos < P->count) ? &P->toks[P->pos] : &P->toks[P->count - 1];
}

static AstToken *p_next(AstParser *P) {
    AstToken *t = p_peek(P);
    if (P->pos < P->count - 1) P->pos++;
    return t;
}

static bool p_is_kw(AstParser *P, const char *kw) {
    AstToken *t = p_peek(P);
    return t->kind == ATOK_WORD && !t->quoted && strcmp(t->text, kw) == 0;
}

static bool p_at_stop(AstParser *P, const char **stops, int stop_cnt) {
    AstToken *t = p_peek(P);
    if (t->kind == ATOK_EOF || t->kind == ATOK_RBRACE ||
        t->kind == ATOK_DSEMI || t->kind == ATOK_SEMI_AND || t->kind == ATOK_SEMI_PIPE) {
        return true;
    }
    if (t->kind == ATOK_WORD && !t->quoted) {
        for (int i = 0; i < stop_cnt; i++) {
            if (strcmp(t->text, stops[i]) == 0) return true;
        }
    }
    return false;
}

static void p_skip_sep(AstParser *P) {
    while (p_peek(P)->kind == ATOK_NEWLINE || p_peek(P)->kind == ATOK_SEMI) {
        p_next(P);
    }
}

static ASTNode *parse_list(AstParser *P, const char **stops, int stop_cnt);

static ASTNode *parse_if(AstParser *P) {
    if (P->depth >= 128) return NULL;
    P->depth++;
    p_next(P); /* consume 'if' */
    const char *then_stop[] = { "then" };
    ASTNode *cond = parse_list(P, then_stop, 1);
    if (p_is_kw(P, "then")) p_next(P);

    const char *branch_stops[] = { "elif", "else", "fi" };
    ASTNode *then_br = parse_list(P, branch_stops, 3);
    ASTNode *else_br = NULL;

    if (p_is_kw(P, "elif")) {
        else_br = parse_if(P); /* elif recursively becomes nested AST_IF */
    } else if (p_is_kw(P, "else")) {
        p_next(P);
        const char *fi_stop[] = { "fi" };
        else_br = parse_list(P, fi_stop, 1);
        if (p_is_kw(P, "fi")) p_next(P);
    } else if (p_is_kw(P, "fi")) {
        p_next(P);
    }
    P->depth--;
    return ast_create_if(cond, then_br, else_br);
}

static ASTNode *parse_while(AstParser *P, bool is_until) {
    p_next(P); /* consume 'while' / 'until' */
    const char *do_stop[] = { "do" };
    ASTNode *cond = parse_list(P, do_stop, 1);
    if (p_is_kw(P, "do")) p_next(P);
    const char *done_stop[] = { "done" };
    ASTNode *body = parse_list(P, done_stop, 1);
    if (p_is_kw(P, "done")) p_next(P);
    return ast_create_while(cond, body, is_until);
}

static ASTNode *parse_for(AstParser *P, bool is_select) {
    p_next(P); /* consume 'for' / 'select' */
    if (!is_select && p_peek(P)->kind == ATOK_DPAREN_L) {
        p_next(P);
        char init_expr[NTZSH_MAX_INPUT] = {0};
        char cond_expr[NTZSH_MAX_INPUT] = {0};
        char step_expr[NTZSH_MAX_INPUT] = {0};
        while (p_peek(P)->kind != ATOK_EOF && p_peek(P)->kind != ATOK_SEMI) {
            AstToken *t = p_next(P);
            strncat(init_expr, t->text, sizeof(init_expr) - strlen(init_expr) - 1);
            strncat(init_expr, " ", sizeof(init_expr) - strlen(init_expr) - 1);
        }
        if (p_peek(P)->kind == ATOK_SEMI) p_next(P);
        while (p_peek(P)->kind != ATOK_EOF && p_peek(P)->kind != ATOK_SEMI) {
            AstToken *t = p_next(P);
            strncat(cond_expr, t->text, sizeof(cond_expr) - strlen(cond_expr) - 1);
            strncat(cond_expr, " ", sizeof(cond_expr) - strlen(cond_expr) - 1);
        }
        if (p_peek(P)->kind == ATOK_SEMI) p_next(P);
        while (p_peek(P)->kind != ATOK_EOF && p_peek(P)->kind != ATOK_DPAREN_R) {
            AstToken *t = p_next(P);
            strncat(step_expr, t->text, sizeof(step_expr) - strlen(step_expr) - 1);
            strncat(step_expr, " ", sizeof(step_expr) - strlen(step_expr) - 1);
        }
        if (p_peek(P)->kind == ATOK_DPAREN_R) p_next(P);
        p_skip_sep(P);
        if (p_is_kw(P, "do")) p_next(P);
        const char *done_stop[] = { "done" };
        ASTNode *body = parse_list(P, done_stop, 1);
        if (p_is_kw(P, "done")) p_next(P);
        ASTNode *n = (ASTNode *)calloc(1, sizeof(ASTNode));
        if (!n) { ast_destroy(body); return NULL; }
        n->type = AST_FOR_ARITH;
        n->for_arith.init_expr = _strdup(init_expr);
        n->for_arith.cond_expr = _strdup(cond_expr);
        n->for_arith.step_expr = _strdup(step_expr);
        n->for_arith.body = body;
        return n;
    }

    char *var_name = (p_peek(P)->kind == ATOK_WORD) ? _strdup(p_next(P)->text) : _strdup("i");
    char *items[NTZSH_MAX_ARGS];
    int item_count = 0;

    if (!is_select && p_peek(P)->kind == ATOK_WORD && p_peek(P)->text[0] == '(') {
        /* Zsh short form: for var (items...); do ... done */
        char short_buf[NTZSH_MAX_INPUT] = {0};
        AstToken *first_p = p_next(P);
        strncat(short_buf, first_p->text + 1, sizeof(short_buf) - strlen(short_buf) - 1);
        if (strchr(short_buf, ')') == NULL) {
            while (p_peek(P)->kind != ATOK_EOF) {
                AstToken *it = p_next(P);
                strncat(short_buf, " ", sizeof(short_buf) - strlen(short_buf) - 1);
                strncat(short_buf, it->text, sizeof(short_buf) - strlen(short_buf) - 1);
                if (strchr(it->text, ')') != NULL) break;
            }
        }
        char *cp = strrchr(short_buf, ')');
        if (cp) *cp = '\0';
        char *sp_save = NULL;
        char *tk = strtok_s(short_buf, " \t", &sp_save);
        while (tk && item_count < NTZSH_MAX_ARGS - 1) {
            items[item_count++] = _strdup(tk);
            tk = strtok_s(NULL, " \t", &sp_save);
        }
    } else {
        if (p_is_kw(P, "in")) p_next(P);
        while (p_peek(P)->kind != ATOK_EOF && !p_is_kw(P, "do")) {
            if (p_peek(P)->kind == ATOK_SEMI || p_peek(P)->kind == ATOK_NEWLINE) {
                p_next(P);
                continue;
            }
            if (item_count < NTZSH_MAX_ARGS - 1) items[item_count++] = _strdup(p_next(P)->text);
            else p_next(P);
        }
    }
    p_skip_sep(P);
    if (p_is_kw(P, "do")) p_next(P);
    const char *done_stop[] = { "done" };
    ASTNode *body = parse_list(P, done_stop, 1);
    if (p_is_kw(P, "done")) p_next(P);

    ASTNode *n = ast_create_for(var_name, items, item_count, body);
    if (n && is_select) n->type = AST_SELECT;
    for (int i = 0; i < item_count; i++) free(items[i]);
    free(var_name);
    return n;
}

static ASTNode *parse_case(AstParser *P) {
    p_next(P); /* consume 'case' */
    char *word = (p_peek(P)->kind == ATOK_WORD) ? _strdup(p_next(P)->text) : _strdup("");
    while (p_peek(P)->kind == ATOK_NEWLINE) p_next(P);
    if (p_is_kw(P, "in")) p_next(P);
    p_skip_sep(P);

    CaseArm *arms = NULL;
    int arm_count = 0, arm_cap = 0;
    const char *esac_stop[] = { "esac" };

    while (p_peek(P)->kind != ATOK_EOF && !p_is_kw(P, "esac")) {
        int arm_pos = P->pos;
        char pat_str[NTZSH_MAX_INPUT] = {0};
        while ((p_peek(P)->kind == ATOK_WORD || p_peek(P)->kind == ATOK_PIPE) && !p_is_kw(P, "esac")) {
            AstToken *pt = p_next(P);
            strncat(pat_str, pt->text, sizeof(pat_str) - strlen(pat_str) - 1);
            strncat(pat_str, " ", sizeof(pat_str) - strlen(pat_str) - 1);
            if (!pt->quoted && strchr(pt->text, ')') != NULL) break;
        }
        ASTNode *body = parse_list(P, esac_stop, 1);
        bool fall = false;
        if (p_peek(P)->kind == ATOK_DSEMI) {
            p_next(P);
        } else if (p_peek(P)->kind == ATOK_SEMI_AND || p_peek(P)->kind == ATOK_SEMI_PIPE) {
            fall = true;
            p_next(P);
        }
        p_skip_sep(P);
        if (arm_count == arm_cap) {
            int nc = arm_cap ? arm_cap * 2 : 8;
            CaseArm *grown = (CaseArm *)realloc(arms, (size_t)nc * sizeof(CaseArm));
            if (!grown) { ast_destroy(body); break; }
            arms = grown;
            arm_cap = nc;
        }
        arms[arm_count].pattern = _strdup(pat_str);
        arms[arm_count].body = body;
        arms[arm_count].fallthrough = fall;
        arm_count++;
        if (P->pos == arm_pos) p_next(P);
    }
    if (p_is_kw(P, "esac")) p_next(P);

    ASTNode *n = (ASTNode *)calloc(1, sizeof(ASTNode));
    if (!n) {
        free(word);
        for (int i = 0; i < arm_count; i++) { free(arms[i].pattern); ast_destroy(arms[i].body); }
        free(arms);
        return NULL;
    }
    n->type = AST_CASE;
    n->case_stmt.word = word;
    n->case_stmt.arms = arms;
    n->case_stmt.arm_count = arm_count;
    return n;
}

static ASTNode *parse_brace_block(AstParser *P) {
    if (P->depth >= 128) return NULL;
    P->depth++;
    p_next(P); /* consume '{' */
    ASTNode *try_body = parse_list(P, NULL, 0);
    if (p_peek(P)->kind == ATOK_RBRACE) p_next(P);

    if (p_is_kw(P, "always")) {
        p_next(P);
        ASTNode *always_body = (p_peek(P)->kind == ATOK_LBRACE) ? parse_brace_block(P) : NULL;
        P->depth--;
        ASTNode *n = (ASTNode *)calloc(1, sizeof(ASTNode));
        if (!n) { ast_destroy(try_body); ast_destroy(always_body); return NULL; }
        n->type = AST_ALWAYS;
        n->always_stmt.try_body = try_body;
        n->always_stmt.always_body = always_body;
        return n;
    }
    P->depth--;
    ASTNode *blk = (ASTNode *)calloc(1, sizeof(ASTNode));
    if (!blk) { ast_destroy(try_body); return NULL; }
    blk->type = AST_BLOCK;
    blk->block.first = try_body;
    return blk;
}

static bool is_redir_token_str(const char *s) {
    if (!s || !*s) return false;
    if (s[0] == '<' || s[0] == '>') return true;
    if ((isdigit((unsigned char)s[0]) || s[0] == '&') && (s[1] == '>' || s[1] == '<')) return true;
    return false;
}

static bool redir_needs_target(const char *s) {
    size_t l = strlen(s);
    if (l == 0) return false;
    char last = s[l - 1];
    return (last == '<' || last == '>');
}

static ASTNode *maybe_wrap_compound_redir(AstParser *P, ASTNode *inner, const char **stops, int stop_cnt) {
    if (!inner) return NULL;
    char rbuf[NTZSH_MAX_INPUT] = {0};
    while (!p_at_stop(P, stops, stop_cnt) && p_peek(P)->kind == ATOK_WORD && !p_peek(P)->quoted && is_redir_token_str(p_peek(P)->text)) {
        AstToken *rt = p_next(P);
        if (rbuf[0]) strncat(rbuf, " ", sizeof(rbuf) - strlen(rbuf) - 1);
        strncat(rbuf, rt->text, sizeof(rbuf) - strlen(rbuf) - 1);
        if (redir_needs_target(rt->text) && p_peek(P)->kind == ATOK_WORD) {
            AstToken *target = p_next(P);
            strncat(rbuf, " ", sizeof(rbuf) - strlen(rbuf) - 1);
            strncat(rbuf, target->text, sizeof(rbuf) - strlen(rbuf) - 1);
        }
    }
    if (!rbuf[0]) return inner;
    ASTNode *n = (ASTNode *)calloc(1, sizeof(ASTNode));
    if (!n) { ast_destroy(inner); return NULL; }
    n->type = AST_REDIR;
    n->redir.inner = inner;
    n->redir.redir_str = _strdup(rbuf);
    return n;
}

static ASTNode *parse_command(AstParser *P, const char **stops, int stop_cnt) {
    p_skip_sep(P);
    if (p_at_stop(P, stops, stop_cnt)) return NULL;

    if (p_is_kw(P, "if")) return maybe_wrap_compound_redir(P, parse_if(P), stops, stop_cnt);
    if (p_is_kw(P, "while")) return maybe_wrap_compound_redir(P, parse_while(P, false), stops, stop_cnt);
    if (p_is_kw(P, "until")) return maybe_wrap_compound_redir(P, parse_while(P, true), stops, stop_cnt);
    if (p_is_kw(P, "for")) return maybe_wrap_compound_redir(P, parse_for(P, false), stops, stop_cnt);
    if (p_is_kw(P, "select")) return maybe_wrap_compound_redir(P, parse_for(P, true), stops, stop_cnt);
    if (p_is_kw(P, "case")) return maybe_wrap_compound_redir(P, parse_case(P), stops, stop_cnt);
    if (p_peek(P)->kind == ATOK_LBRACE) return maybe_wrap_compound_redir(P, parse_brace_block(P), stops, stop_cnt);

    if (p_peek(P)->kind == ATOK_DPAREN_L) {
        p_next(P);
        char expr[NTZSH_MAX_INPUT] = {0};
        while (p_peek(P)->kind != ATOK_EOF && p_peek(P)->kind != ATOK_DPAREN_R) {
            AstToken *t = p_next(P);
            strncat(expr, t->text, sizeof(expr) - strlen(expr) - 1);
            strncat(expr, " ", sizeof(expr) - strlen(expr) - 1);
        }
        if (p_peek(P)->kind == ATOK_DPAREN_R) p_next(P);
        return ast_create_arith(expr);
    }

    if (p_is_kw(P, "()")) {
        p_next(P);
        p_skip_sep(P);
        ASTNode *body = (p_peek(P)->kind == ATOK_LBRACE) ? parse_brace_block(P) : NULL;
        char *fn_args[NTZSH_MAX_ARGS];
        int fn_argc = 0;
        while (p_peek(P)->kind == ATOK_WORD && !p_at_stop(P, stops, stop_cnt)) {
            if (fn_argc < NTZSH_MAX_ARGS - 1) fn_args[fn_argc++] = _strdup(p_next(P)->text);
            else p_next(P);
        }
        ASTNode *n = (ASTNode *)calloc(1, sizeof(ASTNode));
        if (!n) { ast_destroy(body); for (int i = 0; i < fn_argc; i++) free(fn_args[i]); return NULL; }
        n->type = AST_ANON_FUNC;
        n->anon_func.body = body;
        n->anon_func.argc = fn_argc;
        n->anon_func.argv = fn_argc ? (char **)malloc((size_t)fn_argc * sizeof(char *)) : NULL;
        if (fn_argc > 0 && !n->anon_func.argv) {
            ast_destroy(body);
            free(n);
            for (int i = 0; i < fn_argc; i++) free(fn_args[i]);
            return NULL;
        }
        for (int i = 0; i < fn_argc; i++) n->anon_func.argv[i] = fn_args[i];
        return n;
    }

    /* Function definition: function f { ... } | f() { ... } | f () { ... } */
    if (p_is_kw(P, "function") && P->pos + 1 < P->count && P->toks[P->pos + 1].kind == ATOK_WORD) {
        p_next(P);
        char fname[256];
        strncpy(fname, p_next(P)->text, sizeof(fname) - 1);
        fname[sizeof(fname) - 1] = '\0';
        char *par = strstr(fname, "()");
        if (par) *par = '\0';
        if (p_is_kw(P, "()")) p_next(P);
        p_skip_sep(P);
        ASTNode *body = (p_peek(P)->kind == ATOK_LBRACE) ? parse_brace_block(P) : NULL;
        return ast_create_func(fname, body);
    }
    if (p_peek(P)->kind == ATOK_WORD && !p_peek(P)->quoted) {
        const char *t0 = p_peek(P)->text;
        const char *par = strstr(t0, "()");
        if (par && par[2] == '\0' && P->pos + 1 < P->count && P->toks[P->pos + 1].kind == ATOK_LBRACE) {
            char fname[256];
            size_t fl = (size_t)(par - t0);
            if (fl >= sizeof(fname)) fl = sizeof(fname) - 1;
            memcpy(fname, t0, fl);
            fname[fl] = '\0';
            p_next(P);
            ASTNode *body = parse_brace_block(P);
            return ast_create_func(fname, body);
        }
        if (P->pos + 2 < P->count && P->toks[P->pos + 1].kind == ATOK_WORD &&
            strcmp(P->toks[P->pos + 1].text, "()") == 0 &&
            P->toks[P->pos + 2].kind == ATOK_LBRACE) {
            char *fname = _strdup(p_next(P)->text);
            p_next(P); /* () */
            ASTNode *body = parse_brace_block(P);
            ASTNode *fn = ast_create_func(fname, body);
            free(fname);
            return fn;
        }
    }

    /* Simple command / pipeline segment */
    char line_cmd[NTZSH_MAX_INPUT] = {0};
    char *heredoc_body = NULL;
    bool heredoc_quoted = false;
    while (!p_at_stop(P, stops, stop_cnt)) {
        AstToken *t = p_peek(P);
        if (t->kind == ATOK_SEMI || t->kind == ATOK_AND_IF || t->kind == ATOK_OR_IF || t->kind == ATOK_PIPE) break;
        if (t->kind == ATOK_NEWLINE) {
            if (P->pos + 1 < P->count && P->toks[P->pos + 1].kind == ATOK_HEREDOC) {
                p_next(P);
                AstToken *ht = p_next(P);
                heredoc_body = _strdup(ht->text);
                heredoc_quoted = ht->quoted;
            }
            break;
        }
        if (t->kind == ATOK_HEREDOC) {
            AstToken *ht = p_next(P);
            heredoc_body = _strdup(ht->text);
            heredoc_quoted = ht->quoted;
            break;
        }
        p_next(P);
        if (line_cmd[0] != '\0') strncat(line_cmd, " ", sizeof(line_cmd) - strlen(line_cmd) - 1);
        strncat(line_cmd, t->text, sizeof(line_cmd) - strlen(line_cmd) - 1);
    }
    ASTNode *rn = ast_create_raw_line(line_cmd);
    if (rn) {
        rn->raw_line.heredoc_body = heredoc_body;
        rn->raw_line.heredoc_quoted = heredoc_quoted;
    }
    else free(heredoc_body);
    return rn;
}

static ASTNode *parse_pipeline(AstParser *P, const char **stops, int stop_cnt) {
    bool negate = false;
    if (p_is_kw(P, "!")) {
        p_next(P);
        negate = true;
    }
    ASTNode *left = parse_command(P, stops, stop_cnt);
    if (!left) return NULL;
    int chain = 0;
    while (p_peek(P)->kind == ATOK_PIPE && P->depth + chain < 128) {
        p_next(P); /* consume '|' */
        while (p_peek(P)->kind == ATOK_NEWLINE) p_next(P);
        ASTNode *right = parse_command(P, stops, stop_cnt);
        if (!right) break;
        if (left->type == AST_RAW_LINE && right->type == AST_RAW_LINE &&
            !left->raw_line.heredoc_body && !right->raw_line.heredoc_body) {
            size_t l1 = strlen(left->raw_line.line);
            size_t l2 = strlen(right->raw_line.line);
            char *merged = (char *)malloc(l1 + l2 + 4);
            if (merged) {
                snprintf(merged, l1 + l2 + 4, "%s | %s", left->raw_line.line, right->raw_line.line);
                free(left->raw_line.line);
                left->raw_line.line = merged;
            }
            ast_destroy(right);
        } else {
            ASTNode *pn = (ASTNode *)calloc(1, sizeof(ASTNode));
            if (!pn) {
                ast_destroy(left);
                ast_destroy(right);
                return NULL;
            }
            pn->type = AST_PIPELINE;
            pn->pipeline.left = left;
            pn->pipeline.right = right;
            left = pn;
            chain++;
        }
    }
    if (negate) {
        ASTNode *nn = (ASTNode *)calloc(1, sizeof(ASTNode));
        if (!nn) { ast_destroy(left); return NULL; }
        nn->type = AST_NOT;
        nn->not_stmt.child = left;
        return nn;
    }
    return left;
}

static ASTNode *parse_and_or(AstParser *P, const char **stops, int stop_cnt) {
    ASTNode *left = parse_pipeline(P, stops, stop_cnt);
    if (!left) return NULL;
    int chain = 0;
    while ((p_peek(P)->kind == ATOK_AND_IF || p_peek(P)->kind == ATOK_OR_IF) && P->depth + chain < 128) {
        int op = (p_next(P)->kind == ATOK_AND_IF) ? 1 : 2;
        while (p_peek(P)->kind == ATOK_NEWLINE) p_next(P);
        ASTNode *right = parse_pipeline(P, stops, stop_cnt);
        if (!right) break;
        left = ast_create_seq(left, right, op);
        if (!left) break;
        chain++;
    }
    return left;
}

static ASTNode *parse_list(AstParser *P, const char **stops, int stop_cnt) {
    if (P->depth >= 128) return NULL;
    P->depth++;
    ASTNode *head = NULL;
    ASTNode *tail = NULL;
    while (true) {
        p_skip_sep(P);
        if (p_at_stop(P, stops, stop_cnt)) break;
        int prev_pos = P->pos;
        ASTNode *stmt = parse_and_or(P, stops, stop_cnt);
        if (!stmt) {
            if (P->pos == prev_pos) p_next(P); /* safety advance */
            continue;
        }
        if (!head) { head = stmt; tail = stmt; }
        else { tail->next = stmt; tail = stmt; }
    }
    P->depth--;
    return head;
}

/* ========================================================================= */
/*                          6. SCRIPT ENTRY POINT                            */
/* ========================================================================= */

int ast_execute_script(Shell *self, const char *script_text) {
    if (!self || !script_text) return 0;

    bool has_blocks = (strstr(script_text, "if ") != NULL || strstr(script_text, "if\t") != NULL ||
                       strstr(script_text, "for ") != NULL || strstr(script_text, "for\t") != NULL ||
                       strstr(script_text, "while ") != NULL || strstr(script_text, "while\t") != NULL ||
                       strstr(script_text, "until ") != NULL || strstr(script_text, "case ") != NULL ||
                       strstr(script_text, "select ") != NULL || strstr(script_text, "function ") != NULL ||
                       (strstr(script_text, "()") != NULL && strchr(script_text, '{') != NULL) || strstr(script_text, "{ ") != NULL ||
                       strstr(script_text, "{\n") != NULL || strstr(script_text, "{\r") != NULL ||
                       strstr(script_text, "{\t") != NULL ||
                       (strstr(script_text, "((") != NULL && strstr(script_text, "$(( ") == NULL && strstr(script_text, "$((") == NULL));

    if (!has_blocks && strstr(script_text, "<<") != NULL) {
        /* Preserve here-document line feeding for linear scripts */
        char line_buf[NTZSH_MAX_INPUT];
        const char *p = script_text;
        int last_ret = 0;
        while (*p) {
            size_t i = 0;
            while (*p && *p != '\n' && *p != '\r' && i < sizeof(line_buf) - 1) {
                line_buf[i++] = *p++;
            }
            line_buf[i] = '\0';
            if (*p == '\r' && *(p + 1) == '\n') p += 2;
            else if (*p == '\n' || *p == '\r') p++;

            char *hpos = strstr(line_buf, "<<");
            if (hpos && strstr(line_buf, "<<<") == NULL) {
                hpos += 2;
                bool strip_tabs = (*hpos == '-');
                if (strip_tabs) hpos++;
                while (*hpos == ' ' || *hpos == '\t') hpos++;
                char delim[128] = {0};
                size_t dlen = 0;
                while (*hpos && *hpos != ' ' && *hpos != '\t' && *hpos != ';' && dlen < sizeof(delim) - 1) {
                    delim[dlen++] = *hpos++;
                }
                delim[dlen] = '\0';
                bool hd_quoted = (strchr(delim, '\'') != NULL || strchr(delim, '"') != NULL || strchr(delim, '\\') != NULL);
                if (delim[0] == '"' || delim[0] == '\'') {
                    if (dlen > 1 && delim[dlen - 1] == delim[0]) {
                        delim[dlen - 1] = '\0';
                        memmove(delim, delim + 1, dlen);
                    }
                }
                if (delim[0] != '\0') {
                    redir_clear_pending_heredoc();
                    redir_set_pending_heredoc_quoted(hd_quoted);
                    while (*p) {
                        char hline[NTZSH_MAX_INPUT];
                        size_t hi = 0;
                        while (*p && *p != '\n' && *p != '\r' && hi < sizeof(hline) - 1) {
                            hline[hi++] = *p++;
                        }
                        hline[hi] = '\0';
                        if (*p == '\r' && *(p + 1) == '\n') p += 2;
                        else if (*p == '\n' || *p == '\r') p++;

                        char *ptest = hline;
                        if (strip_tabs) while (*ptest == '\t') ptest++;
                        if (strcmp(ptest, delim) == 0) break;
                        const char *ptake = hline;
                        if (strip_tabs) while (*ptake == '\t') ptake++;
                        redir_append_pending_heredoc(ptake, true);
                    }
                }
            }

            last_ret = self->vptr->execute_line(self, line_buf);
            redir_clear_pending_heredoc();
            if (!self->running || (self->opt_errexit && !self->suppress_errexit && last_ret != 0)) return last_ret;
        }
        return last_ret;
    }

    AstTokenList tlist;
    ast_tokenize(script_text, &tlist);
    AstParser P = { tlist.items, tlist.count, 0, 0 };
    ASTNode *root = parse_list(&P, NULL, 0);
    tok_list_free(&tlist);

    int ret = ast_execute(self, root);
    ast_destroy(root);
    return ret;
}
