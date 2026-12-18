/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "ast.h"
#include "../core/shell.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void func_table_set(Shell *self, const char *name, ASTNode *body) {
    if (!self || !name) return;
    UserFunc *f = self->func_table;
    while (f) {
        if (strcmp(f->name, name) == 0) {
            ast_destroy(f->body);
            f->body = body;
            return;
        }
        f = f->next;
    }
    UserFunc *nf = (UserFunc *)malloc(sizeof(UserFunc));
    if (!nf) {
        ast_destroy(body);
        return;
    }
    nf->name = _strdup(name);
    if (!nf->name) {
        free(nf);
        ast_destroy(body);
        return;
    }
    nf->body = body;
    nf->next = self->func_table;
    self->func_table = nf;
}

UserFunc *func_table_get(Shell *self, const char *name) {
    if (!self || !name) return NULL;
    for (UserFunc *f = self->func_table; f; f = f->next) {
        if (strcmp(f->name, name) == 0) return f;
    }
    return NULL;
}

void func_table_destroy(Shell *self) {
    if (!self) return;
    UserFunc *f = self->func_table;
    while (f) {
        UserFunc *next = f->next;
        free(f->name);
        ast_destroy(f->body);
        free(f);
        f = next;
    }
    self->func_table = NULL;
}

bool call_frame_push(Shell *self, int argc, char **argv) {
    if (!self) return false;
    int depth = 0;
    for (CallFrame *chk = self->call_stack; chk; chk = chk->prev) depth++;
    if (depth >= 256) {
        fprintf(stderr, "ntzsh: maximum function call recursion depth (256) exceeded\n");
        return false;
    }

    CallFrame *cf = (CallFrame *)calloc(1, sizeof(CallFrame));
    if (!cf) return false;
    cf->argc = argc;
    cf->argv = argc > 0 ? (char **)malloc((argc + 1) * sizeof(char *)) : NULL;
    if (argc > 0 && !cf->argv) {
        free(cf);
        return false;
    }
    for (int i = 0; i < argc; i++) {
        cf->argv[i] = _strdup(argv[i] ? argv[i] : "");
        if (!cf->argv[i]) {
            for (int j = 0; j < i; j++) free(cf->argv[j]);
            free(cf->argv);
            free(cf);
            return false;
        }
    }
    if (cf->argv) cf->argv[argc] = NULL;
    cf->prev_autocd = self->opt_autocd;
    cf->prev_correct = self->opt_correct;
    cf->prev_posix = self->opt_posix;
    cf->prev_autopair = self->opt_autopair;
    cf->prev_transient = self->opt_transient;
    cf->prev_errexit = self->opt_errexit;
    cf->prev_pipefail = self->opt_pipefail;
    cf->prev_extended_glob = self->opt_extended_glob;
    cf->prev_ksh_arrays = self->opt_ksh_arrays;
    cf->prev_nounset = self->opt_nounset;
    cf->prev_noglob = self->opt_noglob;
    cf->prev_xtrace = self->opt_xtrace;
    cf->prev_allexport = self->opt_allexport;
    cf->prev_noclobber = self->opt_noclobber;
    cf->prev_sh_word_split = self->opt_sh_word_split;
    cf->prev = self->call_stack;
    self->call_stack = cf;
    return true;
}

void call_frame_pop(Shell *self) {
    if (!self || !self->call_stack) return;
    CallFrame *cf = self->call_stack;
    self->call_stack = cf->prev;
    if (cf->saved_opts) {
        self->opt_autocd = cf->prev_autocd;
        self->opt_correct = cf->prev_correct;
        self->opt_posix = cf->prev_posix;
        self->opt_autopair = cf->prev_autopair;
        self->opt_transient = cf->prev_transient;
        self->opt_errexit = cf->prev_errexit;
        self->opt_pipefail = cf->prev_pipefail;
        self->opt_extended_glob = cf->prev_extended_glob;
        self->opt_ksh_arrays = cf->prev_ksh_arrays;
        self->opt_nounset = cf->prev_nounset;
        self->opt_noglob = cf->prev_noglob;
        self->opt_xtrace = cf->prev_xtrace;
        self->opt_allexport = cf->prev_allexport;
        self->opt_noclobber = cf->prev_noclobber;
        self->opt_sh_word_split = cf->prev_sh_word_split;
    }
    for (LocalVar *lv = cf->locals; lv;) {
        LocalVar *next = lv->next;
        if (lv->had_previous_env) SetEnvironmentVariableA(lv->name, lv->previous_env);
        else SetEnvironmentVariableA(lv->name, NULL);
        free(lv->name);
        free(lv->val);
        free(lv->previous_env);
        free(lv);
        lv = next;
    }
    if (cf->argv) {
        for (int i = 0; i < cf->argc; i++) free(cf->argv[i]);
        free(cf->argv);
    }
    free(cf);
}

static void local_var_set_depth(Shell *self, const char *name, const char *val, int depth) {
    if (!self || !self->call_stack || !name || depth > 8) return;
    for (LocalVar *lv = self->call_stack->locals; lv; lv = lv->next) {
        if (strcmp(lv->name, name) == 0) {
            if (lv->is_nameref && lv->val && lv->val[0]) {
                SetEnvironmentVariableA(lv->val, val ? val : "");
                local_var_set_depth(self, lv->val, val, depth + 1);
                return;
            }
            char *copy = _strdup(val ? val : "");
            if (!copy) return;
            free(lv->val);
            lv->val = copy;
            return;
        }
    }

    LocalVar *lv = (LocalVar *)calloc(1, sizeof(LocalVar));
    if (!lv) return;
    lv->name = _strdup(name);
    if (!lv->name) { free(lv); return; }
    lv->val = _strdup(val ? val : "");
    if (!lv->val) { free(lv->name); free(lv); return; }
    DWORD env_len = GetEnvironmentVariableA(name, NULL, 0);
    if (env_len > 0) {
        lv->previous_env = (char *)malloc(env_len);
        if (!lv->previous_env) {
            free(lv->name);
            free(lv->val);
            free(lv);
            return;
        }
        DWORD copied = GetEnvironmentVariableA(name, lv->previous_env, env_len);
        lv->had_previous_env = copied > 0 && copied < env_len;
    }
    lv->next = self->call_stack->locals;
    self->call_stack->locals = lv;
}

void local_var_set(Shell *self, const char *name, const char *val) {
    local_var_set_depth(self, name, val, 0);
}

void local_var_set_nameref(Shell *self, const char *name, const char *target) {
    if (!self || !self->call_stack || !name || !target) return;
    for (LocalVar *lv = self->call_stack->locals; lv; lv = lv->next) {
        if (strcmp(lv->name, name) == 0) {
            char *copy = _strdup(target);
            if (!copy) return;
            free(lv->val);
            lv->val = copy;
            lv->is_nameref = true;
            return;
        }
    }
    local_var_set(self, name, target);
    if (self->call_stack->locals && strcmp(self->call_stack->locals->name, name) == 0) {
        self->call_stack->locals->is_nameref = true;
    }
}

const char *local_var_resolve_nameref(Shell *self, const char *name) {
    if (!self || !name) return name;
    const char *cur = name;
    for (int depth = 0; depth < 8; depth++) {
        bool found = false;
        for (CallFrame *cf = self->call_stack; cf; cf = cf->prev) {
            for (LocalVar *lv = cf->locals; lv; lv = lv->next) {
                if (strcmp(lv->name, cur) == 0) {
                    if (lv->is_nameref && lv->val && lv->val[0]) {
                        cur = lv->val;
                        found = true;
                    }
                    break;
                }
            }
            if (found) break;
        }
        if (!found) break;
    }
    return cur;
}

const char *local_var_get(Shell *self, const char *name) {
    if (!self || !name) return NULL;
    const char *resolved = local_var_resolve_nameref(self, name);
    for (CallFrame *cf = self->call_stack; cf; cf = cf->prev) {
        for (LocalVar *lv = cf->locals; lv; lv = lv->next) {
            if (strcmp(lv->name, resolved) == 0 && !lv->is_nameref) {
                return lv->val;
            }
        }
    }
    return NULL;
}
