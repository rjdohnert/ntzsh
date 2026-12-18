/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#ifndef NTZSH_AST_H
#define NTZSH_AST_H

#include <stdbool.h>
#include <stddef.h>

struct Shell;

typedef enum {
    AST_COMMAND,
    AST_IF,
    AST_FOR,
    AST_WHILE,
    AST_UNTIL,
    AST_FUNC_DEF,
    AST_BLOCK,
    AST_ARITH,
    AST_SEQUENCE,
    AST_CASE,
    AST_ALWAYS,
    AST_RAW_LINE,
    AST_FOR_ARITH,
    AST_SELECT,
    AST_ANON_FUNC,
    AST_REDIR,
    AST_PIPELINE,
    AST_NOT
} ASTNodeType;

typedef struct CaseArm {
    char *pattern;
    struct ASTNode *body;
    bool fallthrough;
} CaseArm;

typedef struct ASTNode ASTNode;

struct ASTNode {
    ASTNodeType type;
    union {
        struct {
            char **argv;
            int argc;
        } cmd;
        struct {
            ASTNode *cond;
            ASTNode *then_branch;
            ASTNode *else_branch;
        } if_stmt;
        struct {
            char *var_name;
            char **items;
            int item_count;
            ASTNode *body;
        } for_loop;
        struct {
            ASTNode *cond;
            ASTNode *body;
        } while_loop;
        struct {
            char *name;
            ASTNode *body;
        } func_def;
        struct {
            ASTNode *first;
        } block;
        struct {
            char *expr;
        } arith;
        struct {
            ASTNode *left;
            ASTNode *right;
            int op; /* 0: semicolon/newline, 1: &&, 2: || */
        } seq;
        struct {
            char *word;
            CaseArm *arms;
            int arm_count;
        } case_stmt;
        struct {
            ASTNode *try_body;
            ASTNode *always_body;
        } always_stmt;
        struct {
            char *line;
            char *heredoc_body;
            bool heredoc_quoted;
        } raw_line;
        struct {
            char *init_expr;
            char *cond_expr;
            char *step_expr;
            ASTNode *body;
        } for_arith;
        struct {
            ASTNode *body;
            char **argv;
            int argc;
        } anon_func;
        struct {
            ASTNode *inner;
            char *redir_str;
        } redir;
        struct {
            ASTNode *left;
            ASTNode *right;
        } pipeline;
        struct {
            ASTNode *child;
        } not_stmt;
    };
    ASTNode *next;
};

/* User-defined Function Table Entry */
typedef struct UserFunc {
    char *name;
    ASTNode *body;
    struct UserFunc *next;
} UserFunc;

/* Local variable frame for function scopes */
typedef struct LocalVar {
    char *name;
    char *val;
    char *previous_env;
    bool had_previous_env;
    bool is_nameref;
    struct LocalVar *next;
} LocalVar;

typedef struct CallFrame {
    LocalVar *locals;
    int argc;
    char **argv;
    bool saved_opts;
    bool prev_autocd;
    bool prev_correct;
    bool prev_posix;
    bool prev_autopair;
    bool prev_transient;
    bool prev_errexit;
    bool prev_pipefail;
    bool prev_extended_glob;
    bool prev_ksh_arrays;
    bool prev_nounset;
    bool prev_noglob;
    bool prev_xtrace;
    bool prev_allexport;
    bool prev_noclobber;
    bool prev_sh_word_split;
    struct CallFrame *prev;
} CallFrame;

/* Function management */
void func_table_set(struct Shell *self, const char *name, ASTNode *body);
UserFunc *func_table_get(struct Shell *self, const char *name);
void func_table_destroy(struct Shell *self);

/* Scope management */
bool call_frame_push(struct Shell *self, int argc, char **argv);
void call_frame_pop(struct Shell *self);
void local_var_set(struct Shell *self, const char *name, const char *val);
void local_var_set_nameref(struct Shell *self, const char *name, const char *target);
const char *local_var_resolve_nameref(struct Shell *self, const char *name);
const char *local_var_get(struct Shell *self, const char *name);

/* AST construction & destruction */
ASTNode *ast_create_cmd(char **argv, int argc);
ASTNode *ast_create_if(ASTNode *cond, ASTNode *then_branch, ASTNode *else_branch);
ASTNode *ast_create_for(const char *var, char **items, int item_count, ASTNode *body);
ASTNode *ast_create_while(ASTNode *cond, ASTNode *body, bool is_until);
ASTNode *ast_create_func(const char *name, ASTNode *body);
ASTNode *ast_create_seq(ASTNode *left, ASTNode *right, int op);
ASTNode *ast_create_arith(const char *expr);
void ast_destroy(ASTNode *node);

/* Script parsing and execution */
int ast_execute(struct Shell *self, ASTNode *node);
int ast_execute_script(struct Shell *self, const char *script_text);

#endif /* NTZSH_AST_H */
