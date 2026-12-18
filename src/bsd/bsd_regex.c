/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "bsd_regex.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#define MAX_OPCODES 2048
#define MAX_SUBS 16

enum {
    OP_END = 0,
    OP_CHAR,
    OP_ANY,
    OP_BOL,
    OP_EOL,
    OP_WBOUND,
    OP_NWBOUND,
    OP_CLASS,
    OP_NCLASS,
    OP_BRANCH,
    OP_JUMP,
    OP_SAVE_START,
    OP_SAVE_END
};

typedef struct Instruction {
    unsigned char op;
    char ch;
    int next1;
    int next2;
    int sub_idx;
    unsigned char cclass[32]; /* 256 bits */
} Instruction;

typedef struct RegexProgram {
    Instruction inst[MAX_OPCODES];
    int inst_count;
    int cflags;
    size_t nsub;
} RegexProgram;

static void set_class_bit(unsigned char *cclass, unsigned char c) {
    cclass[c / 8] |= (1 << (c % 8));
}

static bool test_class_bit(const unsigned char *cclass, unsigned char c) {
    return (cclass[c / 8] & (1 << (c % 8))) != 0;
}

typedef struct Compiler {
    const char *src;
    int cflags;
    RegexProgram *prog;
    int sub_counter;
    int err;
    int depth;
} Compiler;

static int emit(Compiler *c, unsigned char op) {
    if (c->prog->inst_count >= MAX_OPCODES - 1) {
        c->err = REG_ESPACE;
        return 0;
    }
    int idx = c->prog->inst_count++;
    memset(&c->prog->inst[idx], 0, sizeof(Instruction));
    c->prog->inst[idx].op = op;
    c->prog->inst[idx].next1 = -1;
    c->prog->inst[idx].next2 = -1;
    return idx;
}

typedef struct Frag {
    int start;
    int out_count;
    int out_nodes[64];
    int out_which[64]; /* 1 for next1, 2 for next2 */
} Frag;

static Frag make_frag(int start, int node, int which) {
    Frag f;
    f.start = start;
    f.out_count = 1;
    f.out_nodes[0] = node;
    f.out_which[0] = which;
    return f;
}

static Frag make_frag_empty(void) {
    Frag f;
    f.start = -1;
    f.out_count = 0;
    return f;
}

static void patch_frag(RegexProgram *prog, const Frag *f, int target) {
    for (int i = 0; i < f->out_count; i++) {
        if (f->out_which[i] == 1) {
            prog->inst[f->out_nodes[i]].next1 = target;
        } else if (f->out_which[i] == 2) {
            prog->inst[f->out_nodes[i]].next2 = target;
        }
    }
}

static void append_outs(Compiler *c, Frag *dst, const Frag *src) {
    for (int i = 0; i < src->out_count; i++) {
        if (dst->out_count >= 64) {
            c->err = REG_ESPACE;
            return;
        }
        dst->out_nodes[dst->out_count] = src->out_nodes[i];
        dst->out_which[dst->out_count] = src->out_which[i];
        dst->out_count++;
    }
}

static Frag parse_expr(Compiler *c);

static Frag parse_atom(Compiler *c) {
    if (*c->src == '\0') return make_frag_empty();
    if ((c->cflags & REG_EXTENDED) && (*c->src == ')' || *c->src == '|')) return make_frag_empty();
    if (!(c->cflags & REG_EXTENDED) && c->src[0] == '\\' && c->src[1] == ')') return make_frag_empty();

    if (*c->src == '^') {
        c->src++;
        int n = emit(c, OP_BOL);
        return make_frag(n, n, 1);
    }
    if (*c->src == '$') {
        c->src++;
        int n = emit(c, OP_EOL);
        return make_frag(n, n, 1);
    }
    if (*c->src == '.') {
        c->src++;
        int n = emit(c, OP_ANY);
        return make_frag(n, n, 1);
    }
    if (*c->src == '(' && (c->cflags & REG_EXTENDED)) {
        c->src++;
        int s_idx = ++c->sub_counter;
        if (s_idx < MAX_SUBS && (size_t)s_idx > c->prog->nsub) c->prog->nsub = s_idx;

        int s_start = emit(c, OP_SAVE_START);
        c->prog->inst[s_start].sub_idx = s_idx;

        Frag inner = parse_expr(c);
        if (*c->src == ')') {
            c->src++;
        } else {
            c->err = REG_EPAREN;
            return make_frag_empty();
        }

        int s_end = emit(c, OP_SAVE_END);
        c->prog->inst[s_end].sub_idx = s_idx;

        if (inner.start != -1) {
            c->prog->inst[s_start].next1 = inner.start;
            patch_frag(c->prog, &inner, s_end);
        } else {
            c->prog->inst[s_start].next1 = s_end;
        }
        return make_frag(s_start, s_end, 1);
    }
    if (*c->src == '\\') {
        c->src++;
        if (*c->src == '\0') {
            c->err = REG_BADPAT;
            return make_frag_empty();
        }
        char esc = *c->src++;
        if (esc == 'b') { int n = emit(c, OP_WBOUND); return make_frag(n, n, 1); }
        if (esc == 'B') { int n = emit(c, OP_NWBOUND); return make_frag(n, n, 1); }
        if (esc == '<' || esc == '>') { int n = emit(c, OP_WBOUND); return make_frag(n, n, 1); }
        if (esc == 's') {
            int node = emit(c, OP_CLASS);
            set_class_bit(c->prog->inst[node].cclass, ' ');
            set_class_bit(c->prog->inst[node].cclass, '\t');
            set_class_bit(c->prog->inst[node].cclass, '\r');
            set_class_bit(c->prog->inst[node].cclass, '\n');
            return make_frag(node, node, 1);
        }
        if (esc == 'd') {
            int node = emit(c, OP_CLASS);
            for (char d = '0'; d <= '9'; d++) set_class_bit(c->prog->inst[node].cclass, (unsigned char)d);
            return make_frag(node, node, 1);
        }
        if (esc == 'w') {
            int node = emit(c, OP_CLASS);
            for (char d = '0'; d <= '9'; d++) set_class_bit(c->prog->inst[node].cclass, (unsigned char)d);
            for (char a = 'a'; a <= 'z'; a++) set_class_bit(c->prog->inst[node].cclass, (unsigned char)a);
            for (char A = 'A'; A <= 'Z'; A++) set_class_bit(c->prog->inst[node].cclass, (unsigned char)A);
            set_class_bit(c->prog->inst[node].cclass, '_');
            return make_frag(node, node, 1);
        }
        if (!(c->cflags & REG_EXTENDED) && esc == '(') {
            int s_idx = ++c->sub_counter;
            if (s_idx < MAX_SUBS && (size_t)s_idx > c->prog->nsub) c->prog->nsub = s_idx;
            int s_start = emit(c, OP_SAVE_START);
            c->prog->inst[s_start].sub_idx = s_idx;
            Frag inner = parse_expr(c);
            if (c->src[0] == '\\' && c->src[1] == ')') {
                c->src += 2;
            } else {
                c->err = REG_EPAREN;
                return make_frag_empty();
            }
            int s_end = emit(c, OP_SAVE_END);
            c->prog->inst[s_end].sub_idx = s_idx;
            if (inner.start != -1) {
                c->prog->inst[s_start].next1 = inner.start;
                patch_frag(c->prog, &inner, s_end);
            } else {
                c->prog->inst[s_start].next1 = s_end;
            }
            return make_frag(s_start, s_end, 1);
        }
        int node = emit(c, OP_CHAR);
        c->prog->inst[node].ch = esc;
        return make_frag(node, node, 1);
    }
    if (*c->src == '[') {
        c->src++;
        bool invert = false;
        if (*c->src == '^') { invert = true; c->src++; }
        int node = emit(c, invert ? OP_NCLASS : OP_CLASS);

        if (*c->src == ']') {
            set_class_bit(c->prog->inst[node].cclass, ']');
            c->src++;
        }

        while (*c->src && *c->src != ']') {
            if (c->src[0] == '[' && c->src[1] == ':') {
                const char *end_c = strstr(c->src + 2, ":]");
                if (end_c) {
                    char cname[32] = {0};
                    size_t c_len = end_c - (c->src + 2);
                    if (c_len < sizeof(cname)) {
                        strncpy(cname, c->src + 2, c_len);
                        cname[c_len] = '\0';
                        for (int i = 0; i < 256; i++) {
                            bool set = false;
                            if (strcmp(cname, "alpha") == 0) set = isalpha(i);
                            else if (strcmp(cname, "alnum") == 0) set = isalnum(i);
                            else if (strcmp(cname, "digit") == 0) set = isdigit(i);
                            else if (strcmp(cname, "space") == 0) set = isspace(i);
                            else if (strcmp(cname, "lower") == 0) set = islower(i);
                            else if (strcmp(cname, "upper") == 0) set = isupper(i);
                            else if (strcmp(cname, "punct") == 0) set = ispunct(i);
                            else if (strcmp(cname, "xdigit") == 0) set = isxdigit(i);
                            if (set) {
                                set_class_bit(c->prog->inst[node].cclass, (unsigned char)i);
                                if (c->cflags & REG_ICASE) {
                                    set_class_bit(c->prog->inst[node].cclass, (unsigned char)tolower(i));
                                    set_class_bit(c->prog->inst[node].cclass, (unsigned char)toupper(i));
                                }
                            }
                        }
                    }
                    c->src = end_c + 2;
                    continue;
                }
            }

            unsigned char start_c = (unsigned char)*c->src++;
            if (*c->src == '-' && *(c->src + 1) != ']' && *(c->src + 1) != '\0') {
                c->src++;
                unsigned char end_c = (unsigned char)*c->src++;
                for (int ch = start_c; ch <= end_c; ch++) {
                    set_class_bit(c->prog->inst[node].cclass, (unsigned char)ch);
                    if (c->cflags & REG_ICASE) {
                        set_class_bit(c->prog->inst[node].cclass, (unsigned char)tolower(ch));
                        set_class_bit(c->prog->inst[node].cclass, (unsigned char)toupper(ch));
                    }
                }
            } else {
                set_class_bit(c->prog->inst[node].cclass, start_c);
                if (c->cflags & REG_ICASE) {
                    set_class_bit(c->prog->inst[node].cclass, (unsigned char)tolower(start_c));
                    set_class_bit(c->prog->inst[node].cclass, (unsigned char)toupper(start_c));
                }
            }
        }
        if (*c->src == ']') {
            c->src++;
        } else {
            c->err = REG_BADPAT;
            return make_frag_empty();
        }
        return make_frag(node, node, 1);
    }

    int node = emit(c, OP_CHAR);
    c->prog->inst[node].ch = *c->src++;
    return make_frag(node, node, 1);
}

static Frag parse_piece(Compiler *c) {
    Frag atom = parse_atom(c);
    if (atom.start == -1) return atom;

    bool is_ext = (c->cflags & REG_EXTENDED) != 0;
    char q = *c->src;

    if (q == '*' || (is_ext && (q == '+' || q == '?'))) {
        c->src++;
        int branch = emit(c, OP_BRANCH);
        if (q == '*') {
            c->prog->inst[branch].next1 = atom.start;
            patch_frag(c->prog, &atom, branch);
            Frag res;
            res.start = branch;
            res.out_count = 1;
            res.out_nodes[0] = branch;
            res.out_which[0] = 2;
            return res;
        } else if (q == '+') {
            c->prog->inst[branch].next1 = atom.start;
            patch_frag(c->prog, &atom, branch);
            Frag res;
            res.start = atom.start;
            res.out_count = 1;
            res.out_nodes[0] = branch;
            res.out_which[0] = 2;
            return res;
        } else if (q == '?') {
            c->prog->inst[branch].next1 = atom.start;
            Frag res;
            res.start = branch;
            res.out_count = 0;
            append_outs(c, &res, &atom);
            if (res.out_count < 64) {
                res.out_nodes[res.out_count] = branch;
                res.out_which[res.out_count] = 2;
                res.out_count++;
            } else {
                c->err = REG_ESPACE;
            }
            return res;
        }
    }
    return atom;
}

static Frag parse_branch(Compiler *c) {
    Frag result = make_frag_empty();
    while (*c->src) {
        if ((c->cflags & REG_EXTENDED) && (*c->src == '|' || *c->src == ')')) break;
        if (!(c->cflags & REG_EXTENDED) && c->src[0] == '\\' && c->src[1] == ')') break;
        Frag piece = parse_piece(c);
        if (piece.start == -1) break;
        if (result.start == -1) {
            result = piece;
        } else {
            patch_frag(c->prog, &result, piece.start);
            result.out_count = piece.out_count;
            for (int i = 0; i < piece.out_count; i++) {
                result.out_nodes[i] = piece.out_nodes[i];
                result.out_which[i] = piece.out_which[i];
            }
        }
    }
    return result;
}

static Frag parse_expr(Compiler *c) {
    if (c->depth >= 128) {
        c->err = REG_ESPACE;
        return make_frag_empty();
    }
    c->depth++;
    Frag left = parse_branch(c);
    if ((c->cflags & REG_EXTENDED) && *c->src == '|') {
        c->src++;
        Frag right = parse_expr(c);
        int fork_node = emit(c, OP_BRANCH);
        c->prog->inst[fork_node].next1 = left.start;
        c->prog->inst[fork_node].next2 = right.start;
        Frag res;
        res.start = fork_node;
        res.out_count = 0;
        append_outs(c, &res, &left);
        append_outs(c, &res, &right);
        c->depth--;
        return res;
    }
    c->depth--;
    return left;
}

int bsd_regcomp(regex_t *preg, const char *pattern, int cflags) {
    if (!preg || !pattern) return REG_BADPAT;

    RegexProgram *prog = (RegexProgram *)calloc(1, sizeof(RegexProgram));
    if (!prog) return REG_ESPACE;

    Compiler comp;
    comp.src = pattern;
    comp.cflags = cflags;
    comp.prog = prog;
    comp.sub_counter = 0;
    comp.err = 0;
    comp.depth = 0;

    int root = emit(&comp, OP_SAVE_START);
    prog->inst[root].sub_idx = 0;

    Frag body = parse_expr(&comp);
    if (comp.err != 0) {
        free(prog);
        return comp.err;
    }
    if (*comp.src != '\0') {
        free(prog);
        return REG_EBRACK;
    }

    int end = emit(&comp, OP_SAVE_END);
    prog->inst[end].sub_idx = 0;
    emit(&comp, OP_END);
    if (comp.err != 0) {
        free(prog);
        return comp.err;
    }

    if (body.start != -1) {
        prog->inst[root].next1 = body.start;
        patch_frag(prog, &body, end);
    } else {
        prog->inst[root].next1 = end;
    }

    preg->internal_prog = prog;
    preg->cflags = cflags;
    preg->re_nsub = prog->nsub;
    return 0;
}

typedef struct MatchState {
    const char *text_start;
    regmatch_t subs[MAX_SUBS];
    int steps;
} MatchState;

static bool is_word_char(char ch) {
    return isalnum((unsigned char)ch) || ch == '_';
}

static bool exec_node(const RegexProgram *prog, int pc, const char *text, MatchState *st, int cflags, int depth) {
    if (pc < 0) return true;
    if (depth > 2000 || ++st->steps > 200000) return false;
    const Instruction *inst = &prog->inst[pc];

    switch (inst->op) {
        case OP_END:
            return true;

        case OP_CHAR: {
            if (*text == '\0') return false;
            char tc = *text;
            char ic = inst->ch;
            if (cflags & REG_ICASE) {
                tc = (char)tolower((unsigned char)tc);
                ic = (char)tolower((unsigned char)ic);
            }
            if (tc != ic) return false;
            return exec_node(prog, inst->next1, text + 1, st, cflags, depth + 1);
        }

        case OP_ANY: {
            if (*text == '\0' || *text == '\n') return false;
            return exec_node(prog, inst->next1, text + 1, st, cflags, depth + 1);
        }

        case OP_BOL: {
            if (text == st->text_start || *(text - 1) == '\n') {
                return exec_node(prog, inst->next1, text, st, cflags, depth + 1);
            }
            return false;
        }

        case OP_EOL: {
            if (*text == '\0' || *text == '\r' || *text == '\n') {
                return exec_node(prog, inst->next1, text, st, cflags, depth + 1);
            }
            return false;
        }

        case OP_WBOUND: {
            bool left = (text > st->text_start && is_word_char(*(text - 1)));
            bool right = (*text != '\0' && is_word_char(*text));
            if (left != right) {
                return exec_node(prog, inst->next1, text, st, cflags, depth + 1);
            }
            return false;
        }

        case OP_NWBOUND: {
            bool left = (text > st->text_start && is_word_char(*(text - 1)));
            bool right = (*text != '\0' && is_word_char(*text));
            if (left == right) {
                return exec_node(prog, inst->next1, text, st, cflags, depth + 1);
            }
            return false;
        }

        case OP_CLASS: {
            if (*text == '\0') return false;
            if (test_class_bit(inst->cclass, (unsigned char)*text)) {
                return exec_node(prog, inst->next1, text + 1, st, cflags, depth + 1);
            }
            return false;
        }

        case OP_NCLASS: {
            if (*text == '\0' || *text == '\n') return false;
            if (!test_class_bit(inst->cclass, (unsigned char)*text)) {
                return exec_node(prog, inst->next1, text + 1, st, cflags, depth + 1);
            }
            return false;
        }

        case OP_BRANCH: {
            MatchState backup = *st;
            if (exec_node(prog, inst->next1, text, st, cflags, depth + 1)) return true;
            int cur_steps = st->steps;
            *st = backup;
            st->steps = cur_steps;
            if (inst->next2 != -1) {
                return exec_node(prog, inst->next2, text, st, cflags, depth + 1);
            }
            return false;
        }

        case OP_SAVE_START: {
            int idx = inst->sub_idx;
            int prev = (idx < MAX_SUBS) ? st->subs[idx].rm_so : -1;
            if (idx < MAX_SUBS) st->subs[idx].rm_so = (int)(text - st->text_start);
            if (exec_node(prog, inst->next1, text, st, cflags, depth + 1)) return true;
            if (idx < MAX_SUBS) st->subs[idx].rm_so = prev;
            return false;
        }

        case OP_SAVE_END: {
            int idx = inst->sub_idx;
            int prev = (idx < MAX_SUBS) ? st->subs[idx].rm_eo : -1;
            if (idx < MAX_SUBS) st->subs[idx].rm_eo = (int)(text - st->text_start);
            if (exec_node(prog, inst->next1, text, st, cflags, depth + 1)) return true;
            if (idx < MAX_SUBS) st->subs[idx].rm_eo = prev;
            return false;
        }
    }
    return false;
}

int bsd_regexec(const regex_t *preg, const char *string, size_t nmatch, regmatch_t pmatch[], int eflags) {
    (void)eflags;
    if (!preg || !preg->internal_prog || !string) return REG_NOMATCH;
    const RegexProgram *prog = (const RegexProgram *)preg->internal_prog;

    MatchState st;
    st.text_start = string;
    st.steps = 0;

    const char *p = string;
    while (true) {
        st.steps = 0;
        for (int i = 0; i < MAX_SUBS; i++) {
            st.subs[i].rm_so = -1;
            st.subs[i].rm_eo = -1;
        }

        if (exec_node(prog, 0, p, &st, preg->cflags, 0)) {
            if (pmatch && nmatch > 0 && !(preg->cflags & REG_NOSUB)) {
                for (size_t m = 0; m < nmatch; m++) {
                    if (m < MAX_SUBS) pmatch[m] = st.subs[m];
                    else { pmatch[m].rm_so = -1; pmatch[m].rm_eo = -1; }
                }
            }
            return 0; /* Match success */
        }

        if (*p == '\0') break;
        p++;
    }

    return REG_NOMATCH;
}

void bsd_regfree(regex_t *preg) {
    if (!preg || !preg->internal_prog) return;
    free(preg->internal_prog);
    preg->internal_prog = NULL;
}

size_t bsd_regerror(int errcode, const regex_t *preg, char *errbuf, size_t errbuf_size) {
    (void)preg;
    const char *msg = "Regex error";
    switch (errcode) {
        case REG_NOMATCH: msg = "No match"; break;
        case REG_BADPAT:  msg = "Invalid regular expression"; break;
        case REG_ESPACE:  msg = "Out of memory or regex too large"; break;
    }
    if (errbuf && errbuf_size > 0) {
        strncpy(errbuf, msg, errbuf_size - 1);
        errbuf[errbuf_size - 1] = '\0';
        return strlen(errbuf);
    }
    return strlen(msg);
}
