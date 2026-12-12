/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#ifndef NTZSH_BSD_REGEX_H
#define NTZSH_BSD_REGEX_H

#include <stddef.h>
#include <stdbool.h>

#define REG_EXTENDED 1
#define REG_ICASE    2
#define REG_NOSUB    4
#define REG_NEWLINE  8

#define REG_NOMATCH  1
#define REG_BADPAT   2
#define REG_ECOLLATE 3
#define REG_ECTYPE   4
#define REG_EESCAPE  5
#define REG_ESUBREG  6
#define REG_EBRACK   7
#define REG_EPAREN   8
#define REG_EBRACE   9
#define REG_BADBR    10
#define REG_ERANGE   11
#define REG_ESPACE   12
#define REG_BADRPT   13

typedef struct regmatch_t {
    int rm_so; /* Start offset */
    int rm_eo; /* End offset */
} regmatch_t;

typedef struct regex_t {
    void *internal_prog;
    int cflags;
    size_t re_nsub;
} regex_t;

int bsd_regcomp(regex_t *preg, const char *pattern, int cflags);
int bsd_regexec(const regex_t *preg, const char *string, size_t nmatch, regmatch_t pmatch[], int eflags);
void bsd_regfree(regex_t *preg);
size_t bsd_regerror(int errcode, const regex_t *preg, char *errbuf, size_t errbuf_size);

#endif /* NTZSH_BSD_REGEX_H */
