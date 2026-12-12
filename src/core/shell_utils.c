/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "shell_utils.h"
#include "shell.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void shell_trim_whitespace(char *str) {
    if (!str) return;
    char *start = str;
    while (*start && isspace((unsigned char)*start)) start++;
    if (start != str) memmove(str, start, strlen(start) + 1);
    size_t len = strlen(str);
    while (len > 0 && isspace((unsigned char)str[len - 1])) str[--len] = '\0';
}

void shell_strip_surrounding_quotes(char *str) {
    if (!str) return;
    size_t len = strlen(str);
    if (len >= 2 &&
        ((str[0] == '"' && str[len - 1] == '"') ||
         (str[0] == '\'' && str[len - 1] == '\''))) {
        memmove(str, str + 1, len - 2);
        str[len - 2] = '\0';
    }
}

int shell_levenshtein_distance(const char *left, const char *right) {
    if (!left || !right) return 999;
    int left_len = (int)strlen(left);
    int right_len = (int)strlen(right);
    if (left_len > 64 || right_len > 64) return 999;
    int matrix[65][65];
    for (int i = 0; i <= left_len; i++) matrix[i][0] = i;
    for (int j = 0; j <= right_len; j++) matrix[0][j] = j;
    for (int i = 1; i <= left_len; i++) {
        for (int j = 1; j <= right_len; j++) {
            int cost = tolower((unsigned char)left[i - 1]) ==
                       tolower((unsigned char)right[j - 1]) ? 0 : 1;
            int del = matrix[i - 1][j] + 1;
            int ins = matrix[i][j - 1] + 1;
            int sub = matrix[i - 1][j - 1] + cost;
            int best = del < ins ? del : ins;
            matrix[i][j] = best < sub ? best : sub;
        }
    }
    return matrix[left_len][right_len];
}

bool shell_option_matches(const char *name, const char *target) {
    if (!name || !target) return false;
    while (*name && *target) {
        if (*name == '_') { name++; continue; }
        if (*target == '_') { target++; continue; }
        if (tolower((unsigned char)*name) != tolower((unsigned char)*target)) return false;
        name++;
        target++;
    }
    while (*name == '_') name++;
    while (*target == '_') target++;
    return *name == '\0' && *target == '\0';
}

bool shell_append_quoted_arg(char *dest, size_t dest_size, size_t *length,
                             const char *arg, bool separate) {
    if (!dest || !length || !arg || *length >= dest_size) return false;
    size_t pos = *length;
    if (separate && pos > 0) {
        if (pos + 1 >= dest_size) return false;
        dest[pos++] = ' ';
    }
    if (pos + 1 >= dest_size) return false;
    dest[pos++] = '\'';
    for (const char *p = arg; *p; p++) {
        if (*p == '\'') {
            if (pos + 5 >= dest_size) return false;
            memcpy(dest + pos, "'\\''", 4);
            pos += 4;
        } else {
            if (pos + 1 >= dest_size) return false;
            dest[pos++] = *p;
        }
    }
    if (pos + 2 > dest_size) return false;
    dest[pos++] = '\'';
    dest[pos] = '\0';
    *length = pos;
    return true;
}

int shell_execute_argv(Shell *self, int argc, char **argv) {
    if (!self || argc <= 0 || !argv || !argv[0]) return 1;
    size_t capacity = 1;
    for (int i = 0; i < argc; i++) {
        if (!argv[i]) return 1;
        size_t arg_len = strlen(argv[i]);
        if (arg_len > (SIZE_MAX - capacity - 3) / 4) return 1;
        capacity += arg_len * 4 + 3;
    }
    char *line = (char *)malloc(capacity);
    if (!line) return 1;
    size_t length = 0;
    line[0] = '\0';
    for (int i = 0; i < argc; i++) {
        if (!shell_append_quoted_arg(line, capacity, &length, argv[i], i > 0)) {
            free(line);
            return 1;
        }
    }
    int result = self->vptr->execute_line(self, line);
    free(line);
    return result;
}
