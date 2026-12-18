/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "math_eval.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>

typedef struct {
    const char *src;
    MathVarLookupFn lookup;
    MathVarSetFn setter;
    void *ctx;
    bool error;
    bool evaluating;
    int depth;
} MathParser;

static void skip_ws(MathParser *p) {
    while (*p->src == ' ' || *p->src == '\t' || *p->src == '\r' || *p->src == '\n') {
        p->src++;
    }
}

static NumberValue make_int(long long v) {
    NumberValue val;
    val.type = NUM_INT;
    val.ival = v;
    return val;
}

static NumberValue make_float(double v) {
    NumberValue val;
    val.type = NUM_FLOAT;
    val.fval = v;
    return val;
}

static double to_double(NumberValue v) {
    return (v.type == NUM_FLOAT) ? v.fval : (double)v.ival;
}

double math_to_double(NumberValue v) {
    return to_double(v);
}

static long long to_long(NumberValue v) {
    return (v.type == NUM_INT) ? v.ival : (long long)v.fval;
}

/* Forward declarations for recursive descent */
static NumberValue parse_assignment(MathParser *p);
static NumberValue parse_ternary(MathParser *p);
static NumberValue parse_lor(MathParser *p);
static NumberValue parse_land(MathParser *p);
static NumberValue parse_bor(MathParser *p);
static NumberValue parse_bxor(MathParser *p);
static NumberValue parse_band(MathParser *p);
static NumberValue parse_equality(MathParser *p);
static NumberValue parse_relational(MathParser *p);
static NumberValue parse_shift(MathParser *p);
static NumberValue parse_add(MathParser *p);
static NumberValue parse_mul(MathParser *p);
static NumberValue parse_power(MathParser *p);
static NumberValue parse_unary(MathParser *p);
static NumberValue parse_primary(MathParser *p);

static NumberValue math_add_vals(NumberValue a, NumberValue b) {
    if (a.type == NUM_FLOAT || b.type == NUM_FLOAT) {
        return make_float(to_double(a) + to_double(b));
    }
    long long res = 0;
    if (__builtin_add_overflow(a.ival, b.ival, &res)) {
        return make_float((double)a.ival + (double)b.ival);
    }
    return make_int(res);
}

static NumberValue math_sub_vals(NumberValue a, NumberValue b) {
    if (a.type == NUM_FLOAT || b.type == NUM_FLOAT) {
        return make_float(to_double(a) - to_double(b));
    }
    long long res = 0;
    if (__builtin_sub_overflow(a.ival, b.ival, &res)) {
        return make_float((double)a.ival - (double)b.ival);
    }
    return make_int(res);
}

static NumberValue math_mul_vals(NumberValue a, NumberValue b) {
    if (a.type == NUM_FLOAT || b.type == NUM_FLOAT) {
        return make_float(to_double(a) * to_double(b));
    }
    long long res = 0;
    if (__builtin_mul_overflow(a.ival, b.ival, &res)) {
        return make_float((double)a.ival * (double)b.ival);
    }
    return make_int(res);
}

static NumberValue call_math_func(const char *name, NumberValue a, NumberValue b, int arg_count, bool *err) {
    double da = to_double(a);
    double db = to_double(b);

    if (_stricmp(name, "sin") == 0) return make_float(sin(da));
    if (_stricmp(name, "cos") == 0) return make_float(cos(da));
    if (_stricmp(name, "tan") == 0) return make_float(tan(da));
    if (_stricmp(name, "asin") == 0) return make_float(asin(da));
    if (_stricmp(name, "acos") == 0) return make_float(acos(da));
    if (_stricmp(name, "atan") == 0) return make_float(atan(da));
    if (_stricmp(name, "sqrt") == 0) {
        if (da < 0) { *err = true; return make_float(0.0); }
        return make_float(sqrt(da));
    }
    if (_stricmp(name, "cbrt") == 0) return make_float(cbrt(da));
    if (_stricmp(name, "abs") == 0 || _stricmp(name, "fabs") == 0) {
        if (a.type == NUM_INT) {
            if (a.ival == LLONG_MIN) return make_float(-(double)LLONG_MIN);
            return make_int(a.ival < 0 ? -a.ival : a.ival);
        }
        return make_float(fabs(da));
    }
    if (_stricmp(name, "log") == 0) return make_float(log(da));
    if (_stricmp(name, "log10") == 0) return make_float(log10(da));
    if (_stricmp(name, "exp") == 0) return make_float(exp(da));
    if (_stricmp(name, "ceil") == 0) return make_float(ceil(da));
    if (_stricmp(name, "floor") == 0) return make_float(floor(da));
    if (_stricmp(name, "round") == 0) return make_float(round(da));
    if (_stricmp(name, "pow") == 0) {
        if (arg_count < 2) { *err = true; return make_float(0.0); }
        return make_float(pow(da, db));
    }

    *err = true;
    return make_int(0);
}

static NumberValue parse_primary(MathParser *p) {
    skip_ws(p);

    if (*p->src == '(') {
        p->src++;
        NumberValue val = parse_assignment(p);
        skip_ws(p);
        if (*p->src == ')') p->src++;
        else p->error = true;
        return val;
    }

    /* Number literal (hex, int, or float) */
    if (isdigit((unsigned char)*p->src) || (*p->src == '.' && isdigit((unsigned char)*(p->src + 1)))) {
        char *endptr;
        /* Check if float (contains . or e/E) or integer */
        const char *scan = p->src;
        bool is_flt = false;
        if (scan[0] == '0' && (scan[1] == 'x' || scan[1] == 'X')) {
            /* Hex int */
            long long ival = _strtoi64(p->src, &endptr, 16);
            p->src = endptr;
            return make_int(ival);
        }

        while (isdigit((unsigned char)*scan) || *scan == '.' || *scan == 'e' || *scan == 'E' ||
               ((*scan == '+' || *scan == '-') && (scan[-1] == 'e' || scan[-1] == 'E'))) {
            if (*scan == '.' || *scan == 'e' || *scan == 'E') is_flt = true;
            scan++;
        }

        if (is_flt) {
            double fval = strtod(p->src, &endptr);
            p->src = endptr;
            return make_float(fval);
        } else {
            long long ival = _strtoi64(p->src, &endptr, 10);
            p->src = endptr;
            return make_int(ival);
        }
    }

    /* Variable or Function */
    if (isalpha((unsigned char)*p->src) || *p->src == '_' || *p->src == '$') {
        if (*p->src == '$') p->src++;
        char name[128];
        size_t nlen = 0;
        while ((isalnum((unsigned char)*p->src) || *p->src == '_') && nlen < sizeof(name) - 1) {
            name[nlen++] = *p->src++;
        }
        name[nlen] = '\0';
        skip_ws(p);

        /* Function call */
        if (*p->src == '(') {
            p->src++;
            NumberValue arg1 = make_int(0);
            NumberValue arg2 = make_int(0);
            int arg_count = 0;
            skip_ws(p);
            if (*p->src != ')') {
                arg1 = parse_assignment(p);
                arg_count++;
                skip_ws(p);
                if (*p->src == ',') {
                    p->src++;
                    arg2 = parse_assignment(p);
                    arg_count++;
                    skip_ws(p);
                }
            }
            if (*p->src == ')') p->src++;
            else p->error = true;

            return p->evaluating ? call_math_func(name, arg1, arg2, arg_count, &p->error) : make_int(0);
        }

        /* Variable lookup */
        if (!p->evaluating) return make_int(0);
        const char *val_str = p->lookup ? p->lookup(p->ctx, name) : NULL;
        if (!val_str) val_str = "0";

        char *endptr;
        if (strchr(val_str, '.') != NULL || strchr(val_str, 'e') != NULL || strchr(val_str, 'E') != NULL) {
            return make_float(strtod(val_str, &endptr));
        }
        return make_int(_strtoi64(val_str, &endptr, 0));
    }

    p->error = true;
    return make_int(0);
}

static NumberValue parse_unary(MathParser *p) {
    skip_ws(p);
    if (p->depth > 256) {
        p->error = true;
        return make_int(0);
    }
    if (*p->src == '+') {
        p->src++;
        p->depth++;
        NumberValue v = parse_unary(p);
        p->depth--;
        return v;
    }
    if (*p->src == '-') {
        p->src++;
        p->depth++;
        NumberValue v = parse_unary(p);
        p->depth--;
        if (v.type == NUM_FLOAT) return make_float(-v.fval);
        if (v.ival == LLONG_MIN) return make_float(-(double)v.ival);
        return make_int(-v.ival);
    }
    if (*p->src == '!') {
        p->src++;
        p->depth++;
        NumberValue v = parse_unary(p);
        p->depth--;
        if (v.type == NUM_FLOAT) return make_int(v.fval == 0.0 ? 1 : 0);
        return make_int(v.ival == 0 ? 1 : 0);
    }
    if (*p->src == '~') {
        p->src++;
        p->depth++;
        NumberValue v = parse_unary(p);
        p->depth--;
        return make_int(~to_long(v));
    }
    return parse_primary(p);
}

static NumberValue parse_power(MathParser *p) {
    NumberValue base = parse_unary(p);
    skip_ws(p);
    if (p->src[0] == '*' && p->src[1] == '*') {
        p->src += 2;
        if (++p->depth > 256) {
            p->error = true;
            p->depth--;
            return base;
        }
        NumberValue exp_val = parse_power(p);
        p->depth--;
        return make_float(pow(to_double(base), to_double(exp_val)));
    }
    return base;
}

static NumberValue parse_mul(MathParser *p) {
    NumberValue left = parse_power(p);
    while (true) {
        skip_ws(p);
        if (*p->src == '*' && *(p->src + 1) != '*') {
            p->src++;
            NumberValue right = parse_power(p);
            left = math_mul_vals(left, right);
        } else if (*p->src == '/') {
            p->src++;
            NumberValue right = parse_power(p);
            double r = to_double(right);
            if (!p->evaluating) {
                left = make_int(0);
            } else if (r == 0.0) {
                p->error = true;
                return make_float(0.0);
            } else if (left.type == NUM_INT && right.type == NUM_INT && right.ival == 0) {
                p->error = true;
                return make_float(0.0);
            } else if (left.type == NUM_INT && right.type == NUM_INT && left.ival == LLONG_MIN && right.ival == -1) {
                left = make_float((double)LLONG_MIN / -1.0);
            } else if (left.type == NUM_FLOAT || right.type == NUM_FLOAT ||
                       (left.ival % right.ival != 0)) {
                left = make_float(to_double(left) / r);
            } else {
                left = make_int(left.ival / right.ival);
            }
        } else if (*p->src == '%') {
            p->src++;
            NumberValue right = parse_power(p);
            if (left.type == NUM_FLOAT || right.type == NUM_FLOAT) {
                double r = to_double(right);
                if (!p->evaluating) left = make_int(0);
                else if (r == 0.0) { p->error = true; return make_float(0.0); }
                else left = make_float(fmod(to_double(left), r));
            } else {
                if (!p->evaluating) left = make_int(0);
                else if (right.ival == 0) { p->error = true; return make_int(0); }
                else if (left.ival == LLONG_MIN && right.ival == -1) {
                    left = make_int(0);
                } else {
                    left = make_int(left.ival % right.ival);
                }
            }
        } else {
            break;
        }
    }
    return left;
}

static NumberValue parse_add(MathParser *p) {
    NumberValue left = parse_mul(p);
    while (true) {
        skip_ws(p);
        if (*p->src == '+' && *(p->src + 1) != '+') {
            p->src++;
            NumberValue right = parse_mul(p);
            left = math_add_vals(left, right);
        } else if (*p->src == '-' && *(p->src + 1) != '-') {
            p->src++;
            NumberValue right = parse_mul(p);
            left = math_sub_vals(left, right);
        } else {
            break;
        }
    }
    return left;
}

static NumberValue parse_shift(MathParser *p) {
    NumberValue left = parse_add(p);
    while (true) {
        skip_ws(p);
        if (p->src[0] == '<' && p->src[1] == '<') {
            p->src += 2;
            NumberValue right = parse_add(p);
            long long shift = to_long(right);
            if (shift < 0 || shift >= 64) left = make_int(0);
            else left = make_int((long long)((unsigned long long)to_long(left) << shift));
        } else if (p->src[0] == '>' && p->src[1] == '>') {
            p->src += 2;
            NumberValue right = parse_add(p);
            long long shift = to_long(right);
            if (shift < 0 || shift >= 64) left = make_int(0);
            else left = make_int(to_long(left) >> shift);
        } else {
            break;
        }
    }
    return left;
}

static NumberValue parse_relational(MathParser *p) {
    NumberValue left = parse_shift(p);
    while (true) {
        skip_ws(p);
        if (p->src[0] == '<' && p->src[1] == '=') {
            p->src += 2;
            NumberValue right = parse_shift(p);
            left = make_int(to_double(left) <= to_double(right) ? 1 : 0);
        } else if (p->src[0] == '>' && p->src[1] == '=') {
            p->src += 2;
            NumberValue right = parse_shift(p);
            left = make_int(to_double(left) >= to_double(right) ? 1 : 0);
        } else if (*p->src == '<' && p->src[1] != '<') {
            p->src++;
            NumberValue right = parse_shift(p);
            left = make_int(to_double(left) < to_double(right) ? 1 : 0);
        } else if (*p->src == '>' && p->src[1] != '>') {
            p->src++;
            NumberValue right = parse_shift(p);
            left = make_int(to_double(left) > to_double(right) ? 1 : 0);
        } else {
            break;
        }
    }
    return left;
}

static NumberValue parse_equality(MathParser *p) {
    NumberValue left = parse_relational(p);
    while (true) {
        skip_ws(p);
        if (p->src[0] == '=' && p->src[1] == '=') {
            p->src += 2;
            NumberValue right = parse_relational(p);
            if (left.type == NUM_FLOAT || right.type == NUM_FLOAT) {
                left = make_int(fabs(to_double(left) - to_double(right)) < 1e-9 ? 1 : 0);
            } else {
                left = make_int(left.ival == right.ival ? 1 : 0);
            }
        } else if (p->src[0] == '!' && p->src[1] == '=') {
            p->src += 2;
            NumberValue right = parse_relational(p);
            if (left.type == NUM_FLOAT || right.type == NUM_FLOAT) {
                left = make_int(fabs(to_double(left) - to_double(right)) >= 1e-9 ? 1 : 0);
            } else {
                left = make_int(left.ival != right.ival ? 1 : 0);
            }
        } else {
            break;
        }
    }
    return left;
}

static NumberValue parse_band(MathParser *p) {
    NumberValue left = parse_equality(p);
    while (true) {
        skip_ws(p);
        if (*p->src == '&' && *(p->src + 1) != '&') {
            p->src++;
            NumberValue right = parse_equality(p);
            left = make_int(to_long(left) & to_long(right));
        } else break;
    }
    return left;
}

static NumberValue parse_bxor(MathParser *p) {
    NumberValue left = parse_band(p);
    while (true) {
        skip_ws(p);
        if (*p->src == '^') {
            p->src++;
            NumberValue right = parse_band(p);
            left = make_int(to_long(left) ^ to_long(right));
        } else break;
    }
    return left;
}

static NumberValue parse_bor(MathParser *p) {
    NumberValue left = parse_bxor(p);
    while (true) {
        skip_ws(p);
        if (*p->src == '|' && *(p->src + 1) != '|') {
            p->src++;
            NumberValue right = parse_bxor(p);
            left = make_int(to_long(left) | to_long(right));
        } else break;
    }
    return left;
}

static NumberValue parse_land(MathParser *p) {
    NumberValue left = parse_bor(p);
    while (true) {
        skip_ws(p);
        if (p->src[0] == '&' && p->src[1] == '&') {
            p->src += 2;
            bool previous_evaluating = p->evaluating;
            bool l_true = (left.type == NUM_FLOAT) ? (left.fval != 0.0) : (left.ival != 0);
            p->evaluating = previous_evaluating && l_true;
            NumberValue right = parse_bor(p);
            p->evaluating = previous_evaluating;
            bool r_true = (right.type == NUM_FLOAT) ? (right.fval != 0.0) : (right.ival != 0);
            left = make_int((l_true && r_true) ? 1 : 0);
        } else break;
    }
    return left;
}

static NumberValue parse_lor(MathParser *p) {
    NumberValue left = parse_land(p);
    while (true) {
        skip_ws(p);
        if (p->src[0] == '|' && p->src[1] == '|') {
            p->src += 2;
            bool previous_evaluating = p->evaluating;
            bool l_true = (left.type == NUM_FLOAT) ? (left.fval != 0.0) : (left.ival != 0);
            p->evaluating = previous_evaluating && !l_true;
            NumberValue right = parse_land(p);
            p->evaluating = previous_evaluating;
            bool r_true = (right.type == NUM_FLOAT) ? (right.fval != 0.0) : (right.ival != 0);
            left = make_int((l_true || r_true) ? 1 : 0);
        } else break;
    }
    return left;
}

static NumberValue parse_ternary(MathParser *p) {
    NumberValue cond = parse_lor(p);
    skip_ws(p);
    if (*p->src == '?') {
        p->src++;
        bool is_true = (cond.type == NUM_FLOAT) ? (cond.fval != 0.0) : (cond.ival != 0);
        bool previous_evaluating = p->evaluating;
        p->evaluating = previous_evaluating && is_true;
        NumberValue then_val = parse_assignment(p);
        p->evaluating = previous_evaluating;
        skip_ws(p);
        if (*p->src == ':') {
            p->src++;
            p->evaluating = previous_evaluating && !is_true;
            NumberValue else_val = parse_assignment(p);
            p->evaluating = previous_evaluating;
            return is_true ? then_val : else_val;
        } else {
            p->error = true;
        }
    }
    return cond;
}

static NumberValue parse_assignment(MathParser *p) {
    if (++p->depth > 256) {
        p->error = true;
        p->depth--;
        return make_int(0);
    }
    skip_ws(p);
    /* Check if target is an identifier followed by =, +=, -=, *=, /= */
    const char *save = p->src;
    if (isalpha((unsigned char)*p->src) || *p->src == '_') {
        char var_name[128];
        size_t nlen = 0;
        while ((isalnum((unsigned char)*p->src) || *p->src == '_') && nlen < sizeof(var_name) - 1) {
            var_name[nlen++] = *p->src++;
        }
        var_name[nlen] = '\0';
        skip_ws(p);

        int op_type = 0; /* 1: =, 2: +=, 3: -=, 4: *=, 5: /=, 6: ++, 7: --, 8: %=, 9: &=, 10: |=, 11: ^=, 12: <<=, 13: >>= */
        if (*p->src == '=' && *(p->src + 1) != '=') { op_type = 1; p->src++; }
        else if (p->src[0] == '+' && p->src[1] == '=') { op_type = 2; p->src += 2; }
        else if (p->src[0] == '-' && p->src[1] == '=') { op_type = 3; p->src += 2; }
        else if (p->src[0] == '*' && p->src[1] == '=') { op_type = 4; p->src += 2; }
        else if (p->src[0] == '/' && p->src[1] == '=') { op_type = 5; p->src += 2; }
        else if (p->src[0] == '%' && p->src[1] == '=') { op_type = 8; p->src += 2; }
        else if (p->src[0] == '&' && p->src[1] == '=') { op_type = 9; p->src += 2; }
        else if (p->src[0] == '|' && p->src[1] == '=') { op_type = 10; p->src += 2; }
        else if (p->src[0] == '^' && p->src[1] == '=') { op_type = 11; p->src += 2; }
        else if (p->src[0] == '<' && p->src[1] == '<' && p->src[2] == '=') { op_type = 12; p->src += 3; }
        else if (p->src[0] == '>' && p->src[1] == '>' && p->src[2] == '=') { op_type = 13; p->src += 3; }
        else if (p->src[0] == '+' && p->src[1] == '+') { op_type = 6; p->src += 2; }
        else if (p->src[0] == '-' && p->src[1] == '-') { op_type = 7; p->src += 2; }

        if (op_type > 0) {
            NumberValue rhs = (op_type != 6 && op_type != 7) ? parse_assignment(p) : make_int(1);
            if (!p->evaluating) {
                p->depth--;
                return make_int(0);
            }
            NumberValue final_val = rhs;
            if (op_type > 1) {
                const char *old_str = p->lookup ? p->lookup(p->ctx, var_name) : "0";
                if (!old_str) old_str = "0";
                char *endp;
                NumberValue old_val = (strchr(old_str, '.') || strchr(old_str, 'e') || strchr(old_str, 'E')) ?
                                      make_float(strtod(old_str, &endp)) : make_int(_strtoi64(old_str, &endp, 0));
                if (op_type == 2 || op_type == 6) { /* += or ++ */
                    final_val = math_add_vals(old_val, rhs);
                } else if (op_type == 3 || op_type == 7) { /* -= or -- */
                    final_val = math_sub_vals(old_val, rhs);
                } else if (op_type == 4) { /* *= */
                    final_val = math_mul_vals(old_val, rhs);
                } else if (op_type == 5) { /* /= */
                    double r = to_double(rhs);
                    if (r == 0.0) { p->error = true; p->depth--; return make_float(0.0); }
                    final_val = make_float(to_double(old_val) / r);
                } else if (op_type == 8) { /* %= */
                    long long r = to_long(rhs);
                    long long l = to_long(old_val);
                    if (r == 0) { p->error = true; p->depth--; return make_int(0); }
                    if (l == LLONG_MIN && r == -1) final_val = make_int(0);
                    else final_val = make_int(l % r);
                } else if (op_type == 9) { /* &= */
                    final_val = make_int(to_long(old_val) & to_long(rhs));
                } else if (op_type == 10) { /* |= */
                    final_val = make_int(to_long(old_val) | to_long(rhs));
                } else if (op_type == 11) { /* ^= */
                    final_val = make_int(to_long(old_val) ^ to_long(rhs));
                } else if (op_type == 12) { /* <<= */
                    long long sh = to_long(rhs);
                    final_val = (sh < 0 || sh >= 64) ? make_int(0) : make_int((long long)((unsigned long long)to_long(old_val) << sh));
                } else if (op_type == 13) { /* >>= */
                    long long sh = to_long(rhs);
                    final_val = (sh < 0 || sh >= 64) ? make_int(0) : make_int(to_long(old_val) >> sh);
                }
            }
            if (p->setter) p->setter(p->ctx, var_name, final_val);
            p->depth--;
            return final_val;
        }
    }

    p->src = save;
    NumberValue ret_val = parse_ternary(p);
    p->depth--;
    return ret_val;
}

NumberValue math_eval(const char *expr, MathVarLookupFn lookup_fn, MathVarSetFn set_fn, void *ctx, bool *error) {
    if (!expr) {
        if (error) *error = true;
        return make_int(0);
    }

    MathParser parser;
    parser.src = expr;
    parser.lookup = lookup_fn;
    parser.setter = set_fn;
    parser.ctx = ctx;
    parser.error = false;
    parser.evaluating = true;
    parser.depth = 0;

    NumberValue res = parse_assignment(&parser);
    skip_ws(&parser);
    if (*parser.src != '\0') parser.error = true;
    if (error) *error = parser.error;
    return res;
}

void math_format_number(NumberValue val, int precision, char *out_buf, size_t max_len) {
    if (!out_buf || max_len == 0) return;
    if (val.type == NUM_INT) {
        snprintf(out_buf, max_len, "%lld", val.ival);
        return;
    }

    if (precision >= 0) {
        snprintf(out_buf, max_len, "%.*f", precision, val.fval);
    } else {
        /* Auto compact %.10g */
        char buf[64];
        snprintf(buf, sizeof(buf), "%.10g", val.fval);
        /* If no decimal point and no exp, it prints as int */
        strncpy(out_buf, buf, max_len - 1);
        out_buf[max_len - 1] = '\0';
    }
}
