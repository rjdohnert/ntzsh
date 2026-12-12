/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#ifndef NTZSH_MATH_EVAL_H
#define NTZSH_MATH_EVAL_H

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    NUM_INT,
    NUM_FLOAT
} NumberType;

typedef struct NumberValue {
    NumberType type;
    union {
        long long ival;
        double fval;
    };
} NumberValue;

typedef const char *(*MathVarLookupFn)(void *ctx, const char *var_name);
typedef void (*MathVarSetFn)(void *ctx, const char *var_name, NumberValue val);

/* Evaluate an arithmetic expression string with full float and function support */
NumberValue math_eval(const char *expr, MathVarLookupFn lookup_fn, MathVarSetFn set_fn, void *ctx, bool *error);

/* Helper to convert NumberValue to double */
double math_to_double(NumberValue v);

/* Format a NumberValue into a string according to float precision rules */
void math_format_number(NumberValue val, int precision, char *out_buf, size_t max_len);

#endif /* NTZSH_MATH_EVAL_H */
