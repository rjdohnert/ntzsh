/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#ifndef NTZSH_SELF_TEST_H
#define NTZSH_SELF_TEST_H

typedef struct Shell Shell;

/* Run full internal regression self-test suite.
 * Returns 0 if all tests pass, non-zero if any test fails. */
int run_self_tests(Shell *shell);

#endif /* NTZSH_SELF_TEST_H */
