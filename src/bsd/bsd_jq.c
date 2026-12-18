/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "bsd_jq.h"
#include "bsd_builtins.h"
#include "core/shell.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <ctype.h>
#include <errno.h>
#include <stdint.h>

/* ========================================================================= */
/*                          1. PURE C99 JSON AST                             */
/* ========================================================================= */

typedef enum JsonType {
    JSON_NULL = 0,
    JSON_BOOL,
    JSON_NUMBER,
    JSON_STRING,
    JSON_ARRAY,
    JSON_OBJECT
} JsonType;

typedef struct JsonValue JsonValue;

typedef struct JsonMember {
    char *key;
    JsonValue *val;
    struct JsonMember *next;
} JsonMember;

typedef struct JsonArrayItem {
    JsonValue *val;
    struct JsonArrayItem *next;
} JsonArrayItem;

struct JsonValue {
    JsonType type;
    union {
        bool bool_val;
        double num_val;
        char *str_val;
        struct {
            JsonArrayItem *head;
            JsonArrayItem *tail;
            int count;
        } arr;
        struct {
            JsonMember *head;
            JsonMember *tail;
            int count;
        } obj;
    } u;
};

static void json_free(JsonValue *v) {
    if (!v) return;
    if (v->type == JSON_STRING) {
        free(v->u.str_val);
    } else if (v->type == JSON_ARRAY) {
        JsonArrayItem *it = v->u.arr.head;
        while (it) {
            JsonArrayItem *next = it->next;
            json_free(it->val);
            free(it);
            it = next;
        }
    } else if (v->type == JSON_OBJECT) {
        JsonMember *m = v->u.obj.head;
        while (m) {
            JsonMember *next = m->next;
            free(m->key);
            json_free(m->val);
            free(m);
            m = next;
        }
    }
    free(v);
}

/* ========================================================================= */
/*                          2. JSON RECURSIVE PARSER                         */
/* ========================================================================= */

typedef struct JsonParser {
    const char *src;
    size_t len;
    size_t pos;
    int depth;
    char error[128];
} JsonParser;

static void json_skip_ws(JsonParser *p) {
    while (p->pos < p->len && (p->src[p->pos] == ' ' || p->src[p->pos] == '\t' ||
                               p->src[p->pos] == '\r' || p->src[p->pos] == '\n')) {
        p->pos++;
    }
}

static char json_peek(JsonParser *p) {
    json_skip_ws(p);
    return (p->pos < p->len) ? p->src[p->pos] : '\0';
}

static char json_getc(JsonParser *p) {
    json_skip_ws(p);
    return (p->pos < p->len) ? p->src[p->pos++] : '\0';
}

static JsonValue *json_parse_value(JsonParser *p);

static bool json_append_utf8(char **buf, size_t *cap, size_t *length, unsigned long cp) {
    unsigned char utf8[4];
    size_t count;
    if (cp <= 0x7f) {
        utf8[0] = (unsigned char)cp;
        count = 1;
    } else if (cp <= 0x7ff) {
        utf8[0] = (unsigned char)(0xc0 | (cp >> 6));
        utf8[1] = (unsigned char)(0x80 | (cp & 0x3f));
        count = 2;
    } else if (cp <= 0xffff) {
        utf8[0] = (unsigned char)(0xe0 | (cp >> 12));
        utf8[1] = (unsigned char)(0x80 | ((cp >> 6) & 0x3f));
        utf8[2] = (unsigned char)(0x80 | (cp & 0x3f));
        count = 3;
    } else if (cp <= 0x10ffff) {
        utf8[0] = (unsigned char)(0xf0 | (cp >> 18));
        utf8[1] = (unsigned char)(0x80 | ((cp >> 12) & 0x3f));
        utf8[2] = (unsigned char)(0x80 | ((cp >> 6) & 0x3f));
        utf8[3] = (unsigned char)(0x80 | (cp & 0x3f));
        count = 4;
    } else {
        return false;
    }
    if (*length + count + 1 > *cap) {
        size_t next = *cap;
        while (next < *length + count + 1) {
            if (next > SIZE_MAX / 2) return false;
            next *= 2;
        }
        char *grown = (char *)realloc(*buf, next);
        if (!grown) return false;
        *buf = grown;
        *cap = next;
    }
    memcpy(*buf + *length, utf8, count);
    *length += count;
    return true;
}

static char *json_parse_string_raw(JsonParser *p) {
    if (json_getc(p) != '"') return NULL;
    size_t cap = 64;
    size_t out_len = 0;
    char *buf = (char *)malloc(cap);
    if (!buf) return NULL;

    while (p->pos < p->len) {
        char c = p->src[p->pos++];
        if (c == '"') {
            buf[out_len] = '\0';
            return buf;
        }
        if ((unsigned char)c < 0x20) {
            snprintf(p->error, sizeof(p->error), "unescaped control character");
            free(buf);
            return NULL;
        }
        if (c == '\\') {
            if (p->pos >= p->len) { free(buf); return NULL; }
            char esc = p->src[p->pos++];
            if (esc == '"') c = '"';
            else if (esc == '\\') c = '\\';
            else if (esc == '/') c = '/';
            else if (esc == 'b') c = '\b';
            else if (esc == 'f') c = '\f';
            else if (esc == 'n') c = '\n';
            else if (esc == 'r') c = '\r';
            else if (esc == 't') c = '\t';
            else if (esc == 'u' && p->pos + 4 <= p->len) {
                unsigned long cp = 0;
                for (int i = 0; i < 4; i++) {
                    unsigned char h = (unsigned char)p->src[p->pos++];
                    int digit;
                    if (h >= '0' && h <= '9') digit = h - '0';
                    else if (h >= 'a' && h <= 'f') digit = h - 'a' + 10;
                    else if (h >= 'A' && h <= 'F') digit = h - 'A' + 10;
                    else { free(buf); return NULL; }
                    cp = cp * 16 + (unsigned long)digit;
                }
                if (cp >= 0xd800 && cp <= 0xdbff) {
                    if (p->pos + 6 > p->len || p->src[p->pos] != '\\' ||
                        p->src[p->pos + 1] != 'u') {
                        snprintf(p->error, sizeof(p->error), "missing low surrogate");
                        free(buf);
                        return NULL;
                    }
                    p->pos += 2;
                    unsigned long low = 0;
                    for (int i = 0; i < 4; i++) {
                        unsigned char h = (unsigned char)p->src[p->pos++];
                        int digit;
                        if (h >= '0' && h <= '9') digit = h - '0';
                        else if (h >= 'a' && h <= 'f') digit = h - 'a' + 10;
                        else if (h >= 'A' && h <= 'F') digit = h - 'A' + 10;
                        else { free(buf); return NULL; }
                        low = low * 16 + (unsigned long)digit;
                    }
                    if (low < 0xdc00 || low > 0xdfff) {
                        snprintf(p->error, sizeof(p->error), "invalid low surrogate");
                        free(buf);
                        return NULL;
                    }
                    cp = 0x10000 + ((cp - 0xd800) << 10) + (low - 0xdc00);
                } else if (cp >= 0xdc00 && cp <= 0xdfff) {
                    snprintf(p->error, sizeof(p->error), "unexpected low surrogate");
                    free(buf);
                    return NULL;
                }
                if (!json_append_utf8(&buf, &cap, &out_len, cp)) {
                    free(buf);
                    return NULL;
                }
                continue;
            } else {
                free(buf);
                return NULL;
            }
        }
        if (out_len + 2 >= cap) {
            if (cap > SIZE_MAX / 2) { free(buf); return NULL; }
            cap *= 2;
            char *nb = (char *)realloc(buf, cap);
            if (!nb) { free(buf); return NULL; }
            buf = nb;
        }
        buf[out_len++] = c;
    }
    free(buf);
    return NULL;
}

static JsonValue *json_parse_number(JsonParser *p) {
    size_t start = p->pos;
    if (p->src[p->pos] == '-') p->pos++;
    if (p->pos >= p->len) return NULL;
    if (p->src[p->pos] == '0') {
        p->pos++;
        if (p->pos < p->len && isdigit((unsigned char)p->src[p->pos])) return NULL;
    } else if (p->src[p->pos] >= '1' && p->src[p->pos] <= '9') {
        do { p->pos++; } while (p->pos < p->len && isdigit((unsigned char)p->src[p->pos]));
    } else {
        return NULL;
    }
    if (p->pos < p->len && p->src[p->pos] == '.') {
        p->pos++;
        if (p->pos >= p->len || !isdigit((unsigned char)p->src[p->pos])) return NULL;
        while (p->pos < p->len && isdigit((unsigned char)p->src[p->pos])) p->pos++;
    }
    if (p->pos < p->len && (p->src[p->pos] == 'e' || p->src[p->pos] == 'E')) {
        p->pos++;
        if (p->pos < p->len && (p->src[p->pos] == '+' || p->src[p->pos] == '-')) p->pos++;
        if (p->pos >= p->len || !isdigit((unsigned char)p->src[p->pos])) return NULL;
        while (p->pos < p->len && isdigit((unsigned char)p->src[p->pos])) p->pos++;
    }
    size_t num_len = p->pos - start;
    if (num_len == SIZE_MAX) return NULL;
    char *tmp = (char *)malloc(num_len + 1);
    if (!tmp) return NULL;
    memcpy(tmp, p->src + start, num_len);
    tmp[num_len] = '\0';

    errno = 0;
    char *end = NULL;
    double number = strtod(tmp, &end);
    bool valid = (errno != ERANGE && end == tmp + num_len);
    free(tmp);
    if (!valid) return NULL;

    JsonValue *v = (JsonValue *)calloc(1, sizeof(JsonValue));
    if (!v) return NULL;
    v->type = JSON_NUMBER;
    v->u.num_val = number;
    return v;
}

static JsonValue *json_parse_array(JsonParser *p) {
    if (json_getc(p) != '[') return NULL;
    JsonValue *v = (JsonValue *)calloc(1, sizeof(JsonValue));
    if (!v) return NULL;
    v->type = JSON_ARRAY;

    if (json_peek(p) == ']') {
        json_getc(p);
        return v;
    }

    while (p->pos < p->len) {
        JsonValue *item = json_parse_value(p);
        if (!item) { json_free(v); return NULL; }

        JsonArrayItem *ai = (JsonArrayItem *)malloc(sizeof(JsonArrayItem));
        if (!ai) { json_free(item); json_free(v); return NULL; }
        ai->val = item;
        ai->next = NULL;
        if (!v->u.arr.head) v->u.arr.head = ai;
        else v->u.arr.tail->next = ai;
        v->u.arr.tail = ai;
        v->u.arr.count++;

        char sep = json_peek(p);
        if (sep == ',') {
            json_getc(p);
        } else if (sep == ']') {
            json_getc(p);
            return v;
        } else {
            json_free(v);
            return NULL;
        }
    }
    json_free(v);
    return NULL;
}

static JsonValue *json_parse_object(JsonParser *p) {
    if (json_getc(p) != '{') return NULL;
    JsonValue *v = (JsonValue *)calloc(1, sizeof(JsonValue));
    if (!v) return NULL;
    v->type = JSON_OBJECT;

    if (json_peek(p) == '}') {
        json_getc(p);
        return v;
    }

    while (p->pos < p->len) {
        if (json_peek(p) != '"') { json_free(v); return NULL; }
        char *key = json_parse_string_raw(p);
        if (!key) { json_free(v); return NULL; }

        if (json_getc(p) != ':') { free(key); json_free(v); return NULL; }

        JsonValue *val = json_parse_value(p);
        if (!val) { free(key); json_free(v); return NULL; }

        JsonMember *m = (JsonMember *)malloc(sizeof(JsonMember));
        if (!m) { free(key); json_free(val); json_free(v); return NULL; }
        m->key = key;
        m->val = val;
        m->next = NULL;
        if (!v->u.obj.head) v->u.obj.head = m;
        else v->u.obj.tail->next = m;
        v->u.obj.tail = m;
        v->u.obj.count++;

        char sep = json_peek(p);
        if (sep == ',') {
            json_getc(p);
        } else if (sep == '}') {
            json_getc(p);
            return v;
        } else {
            json_free(v);
            return NULL;
        }
    }
    json_free(v);
    return NULL;
}

static JsonValue *json_parse_value(JsonParser *p) {
    if (p->depth > 256) return NULL;
    p->depth++;
    char c = json_peek(p);
    JsonValue *res = NULL;
    if (c == '"') {
        char *s = json_parse_string_raw(p);
        if (s) {
            JsonValue *v = (JsonValue *)calloc(1, sizeof(JsonValue));
            if (!v) { free(s); p->depth--; return NULL; }
            v->type = JSON_STRING;
            v->u.str_val = s;
            res = v;
        }
    } else if (c == '{') {
        res = json_parse_object(p);
    } else if (c == '[') {
        res = json_parse_array(p);
    } else if (isdigit((unsigned char)c) || c == '-') {
        res = json_parse_number(p);
    } else if (p->len - p->pos >= 4 && memcmp(p->src + p->pos, "true", 4) == 0) {
        p->pos += 4;
        JsonValue *v = (JsonValue *)calloc(1, sizeof(JsonValue));
        if (!v) { res = NULL; p->depth--; return NULL; }
        v->type = JSON_BOOL;
        v->u.bool_val = true;
        res = v;
    } else if (p->len - p->pos >= 5 && memcmp(p->src + p->pos, "false", 5) == 0) {
        p->pos += 5;
        JsonValue *v = (JsonValue *)calloc(1, sizeof(JsonValue));
        if (!v) { res = NULL; p->depth--; return NULL; }
        v->type = JSON_BOOL;
        v->u.bool_val = false;
        res = v;
    } else if (p->len - p->pos >= 4 && memcmp(p->src + p->pos, "null", 4) == 0) {
        p->pos += 4;
        JsonValue *v = (JsonValue *)calloc(1, sizeof(JsonValue));
        if (!v) { res = NULL; p->depth--; return NULL; }
        v->type = JSON_NULL;
        res = v;
    }
    p->depth--;
    return res;
}

static JsonValue *json_parse(const char *text, size_t len) {
    JsonParser p;
    memset(&p, 0, sizeof(p));
    p.src = text;
    p.len = len;
    p.pos = 0;
    JsonValue *value = json_parse_value(&p);
    json_skip_ws(&p);
    if (!value || p.pos != p.len) {
        json_free(value);
        return NULL;
    }
    return value;
}

/* ========================================================================= */
/*                          3. JSON PRINTING / EMISSION                      */
/* ========================================================================= */

static void json_print_string(const char *value) {
    putchar('"');
    for (const unsigned char *s = (const unsigned char *)value; *s; s++) {
        if (*s == '"') printf("\\\"");
        else if (*s == '\\') printf("\\\\");
        else if (*s == '\b') printf("\\b");
        else if (*s == '\f') printf("\\f");
        else if (*s == '\n') printf("\\n");
        else if (*s == '\r') printf("\\r");
        else if (*s == '\t') printf("\\t");
        else if (*s < 0x20) printf("\\u%04x", *s);
        else putchar(*s);
    }
    putchar('"');
}

static void json_print(const JsonValue *v, int indent, bool raw_string, bool compact, int level) {
    if (!v) return;

    switch (v->type) {
        case JSON_NULL:
            printf("null");
            break;
        case JSON_BOOL:
            printf(v->u.bool_val ? "true" : "false");
            break;
        case JSON_NUMBER:
            if (v->u.num_val >= -9007199254740992.0 &&
                v->u.num_val <= 9007199254740992.0 &&
                v->u.num_val == (double)(long long)v->u.num_val) {
                printf("%lld", (long long)v->u.num_val);
            } else {
                printf("%g", v->u.num_val);
            }
            break;
        case JSON_STRING:
            if (raw_string && level == 0) {
                printf("%s", v->u.str_val);
            } else {
                json_print_string(v->u.str_val);
            }
            break;
        case JSON_ARRAY: {
            if (v->u.arr.count == 0) {
                printf("[]");
                break;
            }
            printf(compact ? "[" : "[\n");
            JsonArrayItem *it = v->u.arr.head;
            while (it) {
                if (!compact) {
                    for (int i = 0; i < (level + 1) * indent; i++) putchar(' ');
                }
                json_print(it->val, indent, false, compact, level + 1);
                if (it->next) printf(compact ? "," : ",\n");
                else if (!compact) printf("\n");
                it = it->next;
            }
            if (!compact) {
                for (int i = 0; i < level * indent; i++) putchar(' ');
            }
            printf("]");
            break;
        }
        case JSON_OBJECT: {
            if (v->u.obj.count == 0) {
                printf("{}");
                break;
            }
            printf(compact ? "{" : "{\n");
            JsonMember *m = v->u.obj.head;
            while (m) {
                if (!compact) {
                    for (int i = 0; i < (level + 1) * indent; i++) putchar(' ');
                }
                json_print_string(m->key);
                printf(":%s", compact ? "" : " ");
                json_print(m->val, indent, false, compact, level + 1);
                if (m->next) printf(compact ? "," : ",\n");
                else if (!compact) printf("\n");
                m = m->next;
            }
            if (!compact) {
                for (int i = 0; i < level * indent; i++) putchar(' ');
            }
            printf("}");
            break;
        }
    }
}

/* ========================================================================= */
/*                          4. JQ FILTER EVALUATION                          */
/* ========================================================================= */

/* Handles expressions like ., .foo, .foo.bar, .items[], .items[0], .items[0].name, keys, length */
static void eval_filter_node(const JsonValue *root, const char *filter, bool raw_string, bool compact, int depth);

static const JsonValue *lookup_field(const JsonValue *obj, const char *key) {
    if (!obj || obj->type != JSON_OBJECT) return NULL;
    for (JsonMember *m = obj->u.obj.head; m; m = m->next) {
        if (strcmp(m->key, key) == 0) return m->val;
    }
    return NULL;
}

static const JsonValue *lookup_index(const JsonValue *arr, int idx) {
    if (!arr || arr->type != JSON_ARRAY) return NULL;
    if (idx < 0) idx = arr->u.arr.count + idx;
    if (idx < 0 || idx >= arr->u.arr.count) return NULL;
    JsonArrayItem *it = arr->u.arr.head;
    for (int i = 0; i < idx && it; i++) it = it->next;
    return it ? it->val : NULL;
}

static void eval_filter_node(const JsonValue *v, const char *filter, bool raw_string, bool compact, int depth) {
    if (!v || depth > 256) return;

    /* Trim leading spaces */
    while (*filter == ' ') filter++;

    /* Handle piped filters: e.g. .foo | length */
    const char *pipe_pos = strchr(filter, '|');
    if (pipe_pos) {
        char lhs[256];
        size_t llen = (size_t)(pipe_pos - filter);
        if (llen >= sizeof(lhs)) llen = sizeof(lhs) - 1;
        memcpy(lhs, filter, llen);
        lhs[llen] = '\0';
        while (llen > 0 && lhs[llen - 1] == ' ') lhs[--llen] = '\0';
        const char *rhs = pipe_pos + 1;
        while (*rhs == ' ') rhs++;

        const JsonValue *target = v;
        const char *lp = lhs;
        if (*lp == '.') lp++;
        while (*lp) {
            char seg[128] = {0};
            int si = 0;
            while (*lp && *lp != '.' && *lp != '[') {
                if (si < (int)sizeof(seg) - 1) seg[si++] = *lp++;
                else lp++;
            }
            seg[si] = '\0';
            if (si > 0) {
                target = lookup_field(target, seg);
                if (!target) return;
            }
            while (*lp == '[') {
                lp++;
                char nb[32] = {0};
                int ni = 0;
                while (*lp && *lp != ']') {
                    if (ni < (int)sizeof(nb) - 1) nb[ni++] = *lp++;
                    else lp++;
                }
                if (*lp == ']') lp++;
                char *ep = NULL;
                long idx = strtol(nb, &ep, 10);
                if (nb[0] == '\0' || !ep || *ep != '\0') return;
                target = lookup_index(target, (int)idx);
                if (!target) return;
            }
            if (*lp == '.') lp++;
        }
        eval_filter_node(target, rhs, raw_string, compact, depth + 1);
        return;
    }

    /* Special functions */
    if (strcmp(filter, "keys") == 0 || strcmp(filter, ". | keys") == 0) {
        if (v->type == JSON_OBJECT) {
            printf(compact ? "[" : "[\n");
            for (JsonMember *m = v->u.obj.head; m; m = m->next) {
                if (!compact) printf("  ");
                json_print_string(m->key);
                printf("%s", m->next ? (compact ? "," : ",\n") : (compact ? "" : "\n"));
            }
            printf("]\n");
        } else if (v->type == JSON_ARRAY) {
            printf(compact ? "[" : "[\n");
            for (int i = 0; i < v->u.arr.count; i++) {
                if (!compact) printf("  ");
                printf("%d%s", i, (i < v->u.arr.count - 1) ? (compact ? "," : ",\n") : (compact ? "" : "\n"));
            }
            printf("]\n");
        }
        return;
    }
    if (strcmp(filter, "length") == 0 || strcmp(filter, ". | length") == 0) {
        if (v->type == JSON_ARRAY) printf("%d\n", v->u.arr.count);
        else if (v->type == JSON_OBJECT) printf("%d\n", v->u.obj.count);
        else if (v->type == JSON_STRING) printf("%d\n", (int)strlen(v->u.str_val));
        else printf("0\n");
        return;
    }

    if (*filter == '\0' || strcmp(filter, ".") == 0) {
        json_print(v, 2, raw_string, compact, 0);
        printf("\n");
        return;
    }

    if (*filter == '.') filter++;

    /* Parse next segment: field name or [idx] or [] */
    char segment[128] = {0};
    int s_idx = 0;
    bool is_array_iterate = false;
    int array_index = 0;

    while (*filter && *filter != '.' && *filter != '[') {
        if (s_idx < (int)sizeof(segment) - 1) segment[s_idx++] = *filter++;
        else filter++;
    }
    segment[s_idx] = '\0';

    const JsonValue *curr = v;
    if (s_idx > 0) {
        curr = lookup_field(v, segment);
        if (!curr) return;
    }

    /* Check if bracket followed: [], [0], [-1] */
    while (*filter == '[') {
        filter++;
        if (*filter == ']') {
            filter++;
            is_array_iterate = true;
            break;
        } else {
            char num_buf[32] = {0};
            int ni = 0;
            while (*filter && *filter != ']') {
                if (ni < (int)sizeof(num_buf) - 1) num_buf[ni++] = *filter++;
                else filter++;
            }
            if (*filter == ']') filter++;
            char *endp = NULL;
            long idx_val = strtol(num_buf, &endp, 10);
            if (num_buf[0] == '\0' || !endp || *endp != '\0') return;
            array_index = (int)idx_val;
            curr = lookup_index(curr, array_index);
            if (!curr) return;
        }
    }

    if (is_array_iterate) {
        if (!curr || curr->type != JSON_ARRAY) return;
        for (JsonArrayItem *it = curr->u.arr.head; it; it = it->next) {
            eval_filter_node(it->val, filter, raw_string, compact, depth + 1);
        }
        return;
    }

    /* Recurse with rest of path */
    eval_filter_node(curr, filter, raw_string, compact, depth + 1);
}

/* ========================================================================= */
/*                          5. CMD_JQ ENTRY POINT                            */
/* ========================================================================= */

int cmd_jq(Shell *self, int argc, char **argv) {
    (void)self;
    bool raw_output = false;
    bool compact = false;
    const char *filter = ".";
    bool filter_set = false;
    const char *file_name = NULL;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-r") == 0 || strcmp(arg, "--raw-output") == 0) raw_output = true;
        else if (strcmp(arg, "-c") == 0 || strcmp(arg, "--compact-output") == 0) compact = true;
        else if (arg[0] == '-' && arg[1] != '\0') {
            fprintf(stderr, "jq: unrecognized option '%s'\n", arg);
            return 1;
        } else if (!filter_set) {
            filter = arg;
            filter_set = true;
        } else if (!file_name) {
            file_name = arg;
        }
    }

    /* Read input into memory (stdin or file) */
    char *input_buf = NULL;
    size_t input_len = 0;

    if (file_name) {
        char win_file[MAX_PATH];
        path_to_win32(file_name, win_file, sizeof(win_file));
        FILE *f = fopen(win_file, "rb");
        if (!f) {
            fprintf(stderr, "jq: error: could not open file %s\n", file_name);
            return 1;
        }
        if (_fseeki64(f, 0, SEEK_END) != 0) { fclose(f); return 1; }
        __int64 file_len = _ftelli64(f);
        if (file_len < 0 || (unsigned long long)file_len >= SIZE_MAX ||
            _fseeki64(f, 0, SEEK_SET) != 0) { fclose(f); return 1; }
        input_len = (size_t)file_len;
        input_buf = (char *)malloc(input_len + 1);
        if (!input_buf) { fclose(f); return 1; }
        if (fread(input_buf, 1, input_len, f) != input_len) {
            free(input_buf);
            fclose(f);
            return 1;
        }
        {
            input_buf[input_len] = '\0';
        }
        if (fclose(f) != 0) { free(input_buf); return 1; }
    } else {
        size_t cap = 16384;
        input_buf = (char *)malloc(cap);
        if (!input_buf) return 1;
        size_t rd = 0;
        char chunk[4096];
        while ((rd = fread(chunk, 1, sizeof(chunk), stdin)) > 0) {
            if (input_len + rd + 1 >= cap) {
                if (cap > (SIZE_MAX - rd - 1) / 2) { free(input_buf); return 1; }
                cap = (cap * 2) + rd;
                char *nb = (char *)realloc(input_buf, cap);
                if (!nb) { free(input_buf); return 1; }
                input_buf = nb;
            }
            memcpy(input_buf + input_len, chunk, rd);
            input_len += rd;
        }
        if (ferror(stdin)) { free(input_buf); return 1; }
        input_buf[input_len] = '\0';
    }

    if (!input_buf || input_len == 0) {
        if (input_buf) free(input_buf);
        return 0;
    }

    JsonValue *root = json_parse(input_buf, input_len);
    free(input_buf);

    if (!root) {
        fprintf(stderr, "jq: parse error: Invalid JSON input\n");
        return 2;
    }

    eval_filter_node(root, filter, raw_output, compact, 0);
    json_free(root);
    return 0;
}
