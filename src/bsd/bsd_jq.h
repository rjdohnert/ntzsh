/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#ifndef NTZSH_BSD_JQ_H
#define NTZSH_BSD_JQ_H

typedef struct Shell Shell;

/* Pure C99 lightweight JSON filter built-in */
int cmd_jq(Shell *self, int argc, char **argv);

#endif /* NTZSH_BSD_JQ_H */
