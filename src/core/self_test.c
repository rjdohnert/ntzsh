/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "self_test.h"
#include "shell.h"
#include "shell_utils.h"
#include "zsh_omz.h"
#include "unicode_width.h"
#include "azure.h"
#include "prompt.h"
#include "../path/path_utils.h"
#include "../math/math_eval.h"
#include "../bsd/bsd_builtins.h"
#include "../bsd/bsd_regex.h"
#include "../bsd/bsd_jq.h"
#include "../io/redir.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <math.h>
#include <io.h>
#include <fcntl.h>
#include <time.h>

/* ========================================================================= */
/*                          1. TEST RUNNER HELPERS                           */
/* ========================================================================= */

typedef struct TestCase {
    const char *category;
    const char *name;
    bool (*run_fn)(Shell *shell, char *err_msg, size_t err_size);
} TestCase;

static bool run_cmd_capture(int (*fn)(Shell*, int, char**), Shell *shell, int argc, char **argv, char *out, size_t out_sz, int *out_rc) {
    fflush(stdout);
    char temp_path[MAX_PATH];
    char temp_dir[MAX_PATH];
    DWORD temp_dir_len = GetTempPathA(sizeof(temp_dir), temp_dir);
    if (temp_dir_len == 0 || temp_dir_len >= sizeof(temp_dir) ||
        GetTempFileNameA(temp_dir, "ntz", 0, temp_path) == 0) {
        return false;
    }

    FILE *tmp = fopen(temp_path, "w");
    if (!tmp) return false;

    int orig_fd = _dup(_fileno(stdout));
    if (orig_fd < 0) {
        fclose(tmp);
        remove(temp_path);
        return false;
    }
    if (_dup2(_fileno(tmp), _fileno(stdout)) != 0) {
        _dup2(orig_fd, _fileno(stdout));
        _close(orig_fd);
        fclose(tmp);
        remove(temp_path);
        return false;
    }
    fclose(tmp);

    int rc = fn(shell, argc, argv);
    fflush(stdout);

    if (_dup2(orig_fd, _fileno(stdout)) != 0) {
        _close(orig_fd);
        remove(temp_path);
        return false;
    }
    _close(orig_fd);
    clearerr(stdout);

    if (out_rc) *out_rc = rc;

    FILE *rf = fopen(temp_path, "r");
    out[0] = '\0';
    if (rf) {
        size_t n = fread(out, 1, out_sz - 1, rf);
        out[n] = '\0';
        fclose(rf);
    }
    remove(temp_path);
    return true;
}

static bool run_line_capture(Shell *shell, const char *line, char *out, size_t out_sz, int *out_rc) {
    fflush(stdout);
    char temp_path[MAX_PATH];
    char temp_dir[MAX_PATH];
    DWORD temp_dir_len = GetTempPathA(sizeof(temp_dir), temp_dir);
    if (temp_dir_len == 0 || temp_dir_len >= sizeof(temp_dir) ||
        GetTempFileNameA(temp_dir, "nzl", 0, temp_path) == 0) {
        return false;
    }

    FILE *tmp = fopen(temp_path, "w");
    if (!tmp) return false;

    int orig_fd = _dup(_fileno(stdout));
    if (orig_fd < 0) {
        fclose(tmp);
        remove(temp_path);
        return false;
    }
    if (_dup2(_fileno(tmp), _fileno(stdout)) != 0) {
        _dup2(orig_fd, _fileno(stdout));
        _close(orig_fd);
        fclose(tmp);
        remove(temp_path);
        return false;
    }
    fclose(tmp);

    int rc = shell->vptr->execute_line(shell, line);
    fflush(stdout);

    if (_dup2(orig_fd, _fileno(stdout)) != 0) {
        _close(orig_fd);
        remove(temp_path);
        return false;
    }
    _close(orig_fd);
    clearerr(stdout);

    if (out_rc) *out_rc = rc;

    FILE *rf = fopen(temp_path, "r");
    out[0] = '\0';
    if (rf) {
        size_t n = fread(out, 1, out_sz - 1, rf);
        out[n] = '\0';
        fclose(rf);
    }
    remove(temp_path);
    return true;
}

static bool run_ast_capture(Shell *shell, ASTNode *node, char *out, size_t out_sz, int *out_rc) {
    fflush(stdout);
    char temp_dir[MAX_PATH] = {0};
    char temp_path[MAX_PATH] = {0};
    DWORD tp_len = GetTempPathA(sizeof(temp_dir), temp_dir);
    if (tp_len == 0 || tp_len >= sizeof(temp_dir) ||
        GetTempFileNameA(temp_dir, "nza", 0, temp_path) == 0) {
        return false;
    }

    FILE *tmp = fopen(temp_path, "w");
    if (!tmp) return false;

    int orig_fd = _dup(_fileno(stdout));
    if (orig_fd < 0) {
        fclose(tmp);
        remove(temp_path);
        return false;
    }
    _dup2(_fileno(tmp), _fileno(stdout));
    fclose(tmp);

    int rc = ast_execute(shell, node);
    fflush(stdout);

    _dup2(orig_fd, _fileno(stdout));
    _close(orig_fd);
    clearerr(stdout);

    if (out_rc) *out_rc = rc;
    FILE *rf = fopen(temp_path, "r");
    out[0] = '\0';
    if (rf) {
        size_t n = fread(out, 1, out_sz - 1, rf);
        out[n] = '\0';
        fclose(rf);
    }
    remove(temp_path);
    return true;
}

static void create_temp_file(char *out_path, size_t max_len, const char *content) {
    char temp_dir[MAX_PATH];
    if (!out_path || max_len == 0) return;
    out_path[0] = '\0';
    DWORD temp_dir_len = GetTempPathA(sizeof(temp_dir), temp_dir);
    if (temp_dir_len == 0 || temp_dir_len >= sizeof(temp_dir)) return;
    char unique_path[MAX_PATH];
    if (GetTempFileNameA(temp_dir, "nzf", 0, unique_path) == 0) return;
    if (strlen(unique_path) >= max_len) {
        DeleteFileA(unique_path);
        return;
    }
    strcpy(out_path, unique_path);
    FILE *fp = fopen(out_path, "w");
    if (fp) {
        bool write_failed = fputs(content, fp) == EOF;
        bool close_failed = fclose(fp) != 0;
        if (write_failed || close_failed) {
            DeleteFileA(out_path);
            out_path[0] = '\0';
        }
    } else {
        DeleteFileA(out_path);
        out_path[0] = '\0';
    }
}

/* ========================================================================= */
/*                          2. TEST IMPLEMENTATIONS                          */
/* ========================================================================= */

/* Group 1: Math Evaluation */
static bool test_math_arithmetic(Shell *shell, char *err, size_t err_sz) {
    (void)shell;
    bool error = false;
    NumberValue v = math_eval("2 + 3 * 4", NULL, NULL, NULL, &error);
    if (error || v.ival != 14) {
        snprintf(err, err_sz, "2 + 3 * 4: expected 14, got %lld", v.ival);
        return false;
    }
    v = math_eval("(2 + 3) * 4", NULL, NULL, NULL, &error);
    if (error || v.ival != 20) {
        snprintf(err, err_sz, "(2 + 3) * 4: expected 20, got %lld", v.ival);
        return false;
    }
    v = math_eval("100 / 4 - 5", NULL, NULL, NULL, &error);
    if (error || v.ival != 20) {
        snprintf(err, err_sz, "100 / 4 - 5: expected 20, got %lld", v.ival);
        return false;
    }
    v = math_eval("17 % 5", NULL, NULL, NULL, &error);
    if (error || v.ival != 2) {
        snprintf(err, err_sz, "17 %% 5: expected 2, got %lld", v.ival);
        return false;
    }
    return true;
}

static bool test_math_bitwise(Shell *shell, char *err, size_t err_sz) {
    (void)shell;
    bool error = false;
    NumberValue v = math_eval("1 << 8", NULL, NULL, NULL, &error);
    if (error || v.ival != 256) {
        snprintf(err, err_sz, "1 << 8: expected 256, got %lld", v.ival);
        return false;
    }
    v = math_eval("0xFF & 0x0F", NULL, NULL, NULL, &error);
    if (error || v.ival != 15) {
        snprintf(err, err_sz, "0xFF & 0x0F: expected 15, got %lld", v.ival);
        return false;
    }
    v = math_eval("0x55 ^ 0xAA", NULL, NULL, NULL, &error);
    if (error || v.ival != 255) {
        snprintf(err, err_sz, "0x55 ^ 0xAA: expected 255, got %lld", v.ival);
        return false;
    }
    return true;
}

static bool test_math_functions(Shell *shell, char *err, size_t err_sz) {
    (void)shell;
    bool error = false;
    NumberValue v = math_eval("sqrt(100)", NULL, NULL, NULL, &error);
    double val = math_to_double(v);
    if (error || fabs(val - 10.0) > 0.001) {
        snprintf(err, err_sz, "sqrt(100): expected 10.0, got %f", val);
        return false;
    }
    v = math_eval("abs(-42)", NULL, NULL, NULL, &error);
    if (error || v.ival != 42) {
        snprintf(err, err_sz, "abs(-42): expected 42, got %lld", v.ival);
        return false;
    }
    v = math_eval("10 > 5 ? 42 : 99", NULL, NULL, NULL, &error);
    if (error || v.ival != 42) {
        snprintf(err, err_sz, "Ternary: expected 42, got %lld", v.ival);
        return false;
    }
    return true;
}

typedef struct {
    int writes;
} MathShortCircuitContext;

static const char *test_math_lookup(void *ctx, const char *name) {
    (void)ctx;
    (void)name;
    return "0";
}

static void test_math_setter(void *ctx, const char *name, NumberValue val) {
    MathShortCircuitContext *state = (MathShortCircuitContext *)ctx;
    (void)name;
    (void)val;
    state->writes++;
}

static bool test_math_short_circuit(Shell *shell, char *err, size_t err_sz) {
    (void)shell;
    MathShortCircuitContext state = {0};
    bool error = false;
    NumberValue v = math_eval("0 && (regression_math = 1)", test_math_lookup, test_math_setter, &state, &error);
    if (error || v.type != NUM_INT || v.ival != 0 || state.writes != 0) {
        snprintf(err, err_sz, "false && RHS did not short-circuit");
        return false;
    }
    v = math_eval("1 || (1 / 0)", test_math_lookup, test_math_setter, &state, &error);
    if (error || v.type != NUM_INT || v.ival != 1) {
        snprintf(err, err_sz, "true || RHS evaluated or changed result");
        return false;
    }
    v = math_eval("1 && (regression_math = 2)", test_math_lookup, test_math_setter, &state, &error);
    if (error || v.ival != 1 || state.writes != 1) {
        snprintf(err, err_sz, "true && RHS was not evaluated exactly once");
        return false;
    }
    v = math_eval("1 || 0 && (regression_math = 3)", test_math_lookup, test_math_setter, &state, &error);
    if (error || v.ival != 1 || state.writes != 1) {
        snprintf(err, err_sz, "logical precedence or nested short-circuit failed");
        return false;
    }
    v = math_eval("1 ? 2 : (regression_math = 4)", test_math_lookup, test_math_setter, &state, &error);
    if (error || v.ival != 2 || state.writes != 1) {
        snprintf(err, err_sz, "true ternary branch evaluated the false branch");
        return false;
    }
    v = math_eval("0 ? (regression_math = 5) : 6", test_math_lookup, test_math_setter, &state, &error);
    if (error || v.ival != 6 || state.writes != 1) {
        snprintf(err, err_sz, "false ternary branch evaluated the true branch");
        return false;
    }
    math_eval("1 + 2 trailing", test_math_lookup, test_math_setter, &state, &error);
    if (!error) {
        snprintf(err, err_sz, "trailing arithmetic input was accepted");
        return false;
    }
    return true;
}

/* Group 2: Path Handling */
static bool test_path_conversions(Shell *shell, char *err, size_t err_sz) {
    char out[MAX_PATH];

    path_to_win32("/c/Windows/System32", out, sizeof(out));
    if (_strnicmp(out, "C:\\Windows\\System32", 19) != 0) {
        snprintf(err, err_sz, "path_to_win32: expected C:\\Windows\\System32, got %s", out);
        return false;
    }

    path_to_unix("C:\\Windows", out, sizeof(out));
    if (_strnicmp(out, "/c/Windows", 10) != 0) {
        snprintf(err, err_sz, "path_to_unix: expected /c/Windows, got %s", out);
        return false;
    }

    path_normalize("C:\\foo\\bar\\..\\baz", out, sizeof(out));
    if (strstr(out, "bar") != NULL || strstr(out, "baz") == NULL) {
        snprintf(err, err_sz, "path_normalize: expected C:\\foo\\baz, got %s", out);
        return false;
    }

    path_to_win32("//server/share", out, sizeof(out));
    if (_stricmp(out, "\\\\server\\share") != 0) {
        snprintf(err, err_sz, "path_to_win32: UNC path was not preserved, got %s", out);
        return false;
    }

    const char drive_root[] = "cd C:\\";
    const char drive_path[] = "cd C:\\Users\\name\\";
    const char relative_path[] = "cd Github\\cross-shell-cpp-unix\\";
    const char quoted_drive_root[] = "cd \"C:\\\"";
    const char normal_escape[] = "echo foo\\";
    if (shell_continuation_needed(drive_root, (int)strlen(drive_root)) != NULL ||
        shell_continuation_needed(drive_path, (int)strlen(drive_path)) != NULL ||
        shell_continuation_needed(relative_path, (int)strlen(relative_path)) != NULL ||
        shell_continuation_needed(quoted_drive_root,
                                  (int)strlen(quoted_drive_root)) != NULL) {
        snprintf(err, err_sz, "Windows path separators triggered line continuation");
        return false;
    }
    if (shell_continuation_needed(normal_escape,
                                  (int)strlen(normal_escape)) == NULL) {
        snprintf(err, err_sz, "ordinary trailing backslash no longer continues");
        return false;
    }

    char captured[128];
    int rc = 0;
    if (!run_line_capture(shell, "echo \"C:\\\"", captured, sizeof(captured), &rc) ||
        rc != 0 || strncmp(captured, "C:\\", 3) != 0) {
        snprintf(err, err_sz, "quoted drive root was parsed incorrectly: '%s'", captured);
        return false;
    }

    if (!run_line_capture(shell, "echo \"\\\\server\\share\"", captured, sizeof(captured), &rc) ||
        rc != 0 || strncmp(captured, "\\\\server\\share", 14) != 0) {
        snprintf(err, err_sz, "quoted UNC path was parsed incorrectly: '%s'", captured);
        return false;
    }

    char saved_cwd[MAX_PATH], saved_oldpwd[MAX_PATH];
    char saved_dirstack[NTZSH_DIRSTACK_CAP][MAX_PATH];
    int saved_dirstack_count = shell->dirstack_count;
    GetCurrentDirectoryA(sizeof(saved_cwd), saved_cwd);
    strncpy(saved_oldpwd, shell->oldpwd, sizeof(saved_oldpwd) - 1);
    saved_oldpwd[sizeof(saved_oldpwd) - 1] = '\0';
    memcpy(saved_dirstack, shell->dirstack, sizeof(saved_dirstack));

    char cd_line[32];
    snprintf(cd_line, sizeof(cd_line), "cd \"%c:\\\"", saved_cwd[0]);
    bool cd_ok = run_line_capture(shell, cd_line, captured, sizeof(captured), &rc) &&
                 rc == 0;
    SetCurrentDirectoryA(saved_cwd);
    strncpy(shell->cwd, saved_cwd, sizeof(shell->cwd) - 1);
    shell->cwd[sizeof(shell->cwd) - 1] = '\0';
    strncpy(shell->oldpwd, saved_oldpwd, sizeof(shell->oldpwd) - 1);
    shell->oldpwd[sizeof(shell->oldpwd) - 1] = '\0';
    memcpy(shell->dirstack, saved_dirstack, sizeof(saved_dirstack));
    shell->dirstack_count = saved_dirstack_count;
    SetEnvironmentVariableA("PWD", saved_cwd);
    SetEnvironmentVariableA("OLDPWD", saved_oldpwd);
    if (!cd_ok) {
        snprintf(err, err_sz, "cd of a quoted drive root failed");
        return false;
    }
    return true;
}

/* Group 3: POSIX Regular Expressions */
static bool test_bsd_regex(Shell *shell, char *err, size_t err_sz) {
    (void)shell;
    regex_t re;
    int rc = bsd_regcomp(&re, "^[a-z]+[0-9]+$", REG_EXTENDED);
    if (rc != 0) {
        snprintf(err, err_sz, "bsd_regcomp failed on valid pattern");
        return false;
    }
    rc = bsd_regexec(&re, "test1234", 0, NULL, 0);
    if (rc != 0) {
        bsd_regfree(&re);
        snprintf(err, err_sz, "bsd_regexec should match 'test1234'");
        return false;
    }
    rc = bsd_regexec(&re, "1234test", 0, NULL, 0);
    if (rc == 0) {
        bsd_regfree(&re);
        snprintf(err, err_sz, "bsd_regexec should not match '1234test'");
        return false;
    }
    bsd_regfree(&re);
    return true;
}

static bool test_bsd_regex_case(Shell *shell, char *err, size_t err_sz) {
    (void)shell;
    regex_t re;
    int rc = bsd_regcomp(&re, "HELLO_WORLD", REG_ICASE);
    if (rc != 0) {
        snprintf(err, err_sz, "bsd_regcomp failed with REG_ICASE");
        return false;
    }
    rc = bsd_regexec(&re, "hello_world", 0, NULL, 0);
    bsd_regfree(&re);
    if (rc != 0) {
        snprintf(err, err_sz, "bsd_regexec case-insensitive failed");
        return false;
    }
    return true;
}

static bool test_bsd_regex_rejects_trailing_syntax(Shell *shell, char *err, size_t err_sz) {
    (void)shell;
    regex_t re;
    int rc = bsd_regcomp(&re, "a)", REG_EXTENDED);
    if (rc == 0) {
        bsd_regfree(&re);
        snprintf(err, err_sz, "invalid ERE trailing syntax was accepted");
        return false;
    }
    return true;
}

/* Group 4: Cryptographic Hashes */
static bool test_crypto_md5(Shell *shell, char *err, size_t err_sz) {
    char out[256];
    int rc = 0;
    char *argv[] = { "md5", "-q", "-s", "test", NULL };
    if (!run_cmd_capture(cmd_md5, shell, 4, argv, out, sizeof(out), &rc) || rc != 0) {
        snprintf(err, err_sz, "md5 execution failed with exit code %d", rc);
        return false;
    }
    if (strstr(out, "098f6bcd4621d373cade4e832627b4f6") == NULL) {
        snprintf(err, err_sz, "md5 mismatch: expected 098f6bcd..., got %s", out);
        return false;
    }
    return true;
}

static bool test_crypto_sha256(Shell *shell, char *err, size_t err_sz) {
    char out[256];
    int rc = 0;
    char *argv[] = { "sha256", "-q", "-s", "test", NULL };
    if (!run_cmd_capture(cmd_sha256, shell, 4, argv, out, sizeof(out), &rc) || rc != 0) {
        snprintf(err, err_sz, "sha256 execution failed with exit code %d", rc);
        return false;
    }
    if (strstr(out, "9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08") == NULL) {
        snprintf(err, err_sz, "sha256 mismatch: expected 9f86d081..., got %s", out);
        return false;
    }
    return true;
}

static bool test_crypto_cksum(Shell *shell, char *err, size_t err_sz) {
    char tmp[MAX_PATH];
    create_temp_file(tmp, sizeof(tmp), "123456789\n");
    char out[256];
    int rc = 0;
    char *argv[] = { "cksum", tmp, NULL };
    bool ok = run_cmd_capture(cmd_cksum, shell, 2, argv, out, sizeof(out), &rc);
    remove(tmp);
    if (!ok || rc != 0 || strlen(out) < 5) {
        snprintf(err, err_sz, "cksum execution failed on fixture");
        return false;
    }
    return true;
}

/* Group 5: JSON Processor (jq) */
static bool test_jq_object(Shell *shell, char *err, size_t err_sz) {
    char tmp[MAX_PATH];
    create_temp_file(tmp, sizeof(tmp), "{\"name\":\"ntzsh\",\"version\":5.9}\n");
    char out[512];
    int rc = 0;
    char *argv[] = { "jq", ".name", tmp, NULL };
    bool ok = run_cmd_capture(cmd_jq, shell, 3, argv, out, sizeof(out), &rc);
    remove(tmp);
    if (!ok || rc != 0 || strstr(out, "ntzsh") == NULL) {
        snprintf(err, err_sz, "jq .name failed: expected 'ntzsh', got '%s'", out);
        return false;
    }
    return true;
}

static bool test_jq_array(Shell *shell, char *err, size_t err_sz) {
    char tmp[MAX_PATH];
    create_temp_file(tmp, sizeof(tmp), "[\"first\", \"second\", \"third\"]\n");
    char out[512];
    int rc = 0;
    char *argv[] = { "jq", ".[1]", tmp, NULL };
    bool ok = run_cmd_capture(cmd_jq, shell, 3, argv, out, sizeof(out), &rc);
    remove(tmp);
    if (!ok || rc != 0 || strstr(out, "second") == NULL) {
        snprintf(err, err_sz, "jq .[1] failed: expected 'second', got '%s'", out);
        return false;
    }
    return true;
}

static bool test_jq_nested(Shell *shell, char *err, size_t err_sz) {
    char tmp[MAX_PATH];
    create_temp_file(tmp, sizeof(tmp), "{\"os\":{\"platform\":\"windows\",\"arch\":\"x64\"}}\n");
    char out[512];
    int rc = 0;
    char *argv[] = { "jq", ".os.platform", tmp, NULL };
    bool ok = run_cmd_capture(cmd_jq, shell, 3, argv, out, sizeof(out), &rc);
    remove(tmp);
    if (!ok || rc != 0 || strstr(out, "windows") == NULL) {
        snprintf(err, err_sz, "jq .os.platform failed: expected 'windows', got '%s'", out);
        return false;
    }
    return true;
}

static bool test_jq_unicode_and_escaped_keys(Shell *shell, char *err, size_t err_sz) {
    char tmp[MAX_PATH];
    create_temp_file(tmp, sizeof(tmp), "{\"a\\\"b\":\"\\u00e9\",\"emoji\":\"\\ud83d\\ude00\"}\n");
    char out[1024];
    int rc = 0;
    char *argv[] = { "jq", ".", tmp, NULL };
    bool ok = run_cmd_capture(cmd_jq, shell, 3, argv, out, sizeof(out), &rc);
    remove(tmp);
    if (!ok || rc != 0 || strstr(out, "a\\\"b") == NULL ||
        strstr(out, "\xc3\xa9") == NULL || strstr(out, "\xf0\x9f\x98\x80") == NULL) {
        snprintf(err, err_sz, "jq corrupted Unicode or object-key escaping: '%s'", out);
        return false;
    }
    return true;
}

/* Group 6: BSD Text & Stream Utilities */
static bool test_grep(Shell *shell, char *err, size_t err_sz) {
    char tmp[MAX_PATH];
    create_temp_file(tmp, sizeof(tmp), "apple\nbanana\ncherry\n");
    char out[512];
    int rc = 0;
    char *argv[] = { "grep", "banana", tmp, NULL };
    bool ok = run_cmd_capture(cmd_grep, shell, 3, argv, out, sizeof(out), &rc);
    if (!ok || rc != 0 || strstr(out, "banana") == NULL || strstr(out, "apple") != NULL) {
        remove(tmp);
        snprintf(err, err_sz, "grep match failed: got '%s'", out);
        return false;
    }

    char *argv_v[] = { "grep", "-v", "banana", tmp, NULL };
    ok = run_cmd_capture(cmd_grep, shell, 4, argv_v, out, sizeof(out), &rc);
    remove(tmp);
    if (!ok || rc != 0 || strstr(out, "banana") != NULL || strstr(out, "cherry") == NULL) {
        snprintf(err, err_sz, "grep -v inverted match failed: got '%s'", out);
        return false;
    }
    return true;
}

static bool test_sed(Shell *shell, char *err, size_t err_sz) {
    char tmp[MAX_PATH];
    create_temp_file(tmp, sizeof(tmp), "Hello World\n");
    char out[512];
    int rc = 0;
    char *argv[] = { "sed", "s/World/ntzsh/", tmp, NULL };
    bool ok = run_cmd_capture(cmd_sed, shell, 3, argv, out, sizeof(out), &rc);
    remove(tmp);
    if (!ok || rc != 0 || strstr(out, "Hello ntzsh") == NULL) {
        snprintf(err, err_sz, "sed s/World/ntzsh/ failed: got '%s'", out);
        return false;
    }
    return true;
}

static bool test_sed_preserves_final_newline(Shell *shell, char *err, size_t err_sz) {
    char tmp[MAX_PATH];
    create_temp_file(tmp, sizeof(tmp), "no-final-newline");
    char out[512];
    int rc = 0;
    char *argv[] = { "sed", "s/no/has-no/", tmp, NULL };
    bool ok = run_cmd_capture(cmd_sed, shell, 3, argv, out, sizeof(out), &rc);
    remove(tmp);
    if (!ok || rc != 0 || strcmp(out, "has-no-final-newline") != 0) {
        snprintf(err, err_sz, "sed changed final-newline state: got '%s'", out);
        return false;
    }
    return true;
}

static bool test_awk(Shell *shell, char *err, size_t err_sz) {
    char tmp[MAX_PATH];
    create_temp_file(tmp, sizeof(tmp), "alpha beta gamma\n");
    char out[512];
    int rc = 0;
    char *argv[] = { "awk", "{print $2, $1}", tmp, NULL };
    bool ok = run_cmd_capture(cmd_awk, shell, 3, argv, out, sizeof(out), &rc);
    remove(tmp);
    if (!ok || rc != 0 || strstr(out, "beta alpha") == NULL) {
        snprintf(err, err_sz, "awk column swap failed: got '%s'", out);
        return false;
    }
    return true;
}

static bool test_cut(Shell *shell, char *err, size_t err_sz) {
    char tmp[MAX_PATH];
    create_temp_file(tmp, sizeof(tmp), "one,two,three\n");
    char out[512];
    int rc = 0;
    char *argv[] = { "cut", "-d,", "-f2", tmp, NULL };
    bool ok = run_cmd_capture(cmd_cut, shell, 4, argv, out, sizeof(out), &rc);
    remove(tmp);
    if (!ok || rc != 0 || strstr(out, "two") == NULL) {
        snprintf(err, err_sz, "cut -d, -f2 failed: got '%s'", out);
        return false;
    }
    return true;
}

static bool test_tr(Shell *shell, char *err, size_t err_sz) {
    char out[512];
    int rc = 0;
    bool ok = run_line_capture(shell, "echo abcdef | tr a-z A-Z", out, sizeof(out), &rc);
    if (!ok || rc != 0 || strstr(out, "ABCDEF") == NULL) {
        snprintf(err, err_sz, "tr a-z A-Z pipeline failed: got '%s'", out);
        return false;
    }
    return true;
}

static bool test_sort_uniq(Shell *shell, char *err, size_t err_sz) {
    char tmp[MAX_PATH];
    create_temp_file(tmp, sizeof(tmp), "pear\napple\npear\nbanana\n");
    char out[512];
    int rc = 0;
    char *argv[] = { "sort", "-u", tmp, NULL };
    bool ok = run_cmd_capture(cmd_sort, shell, 3, argv, out, sizeof(out), &rc);
    remove(tmp);
    if (!ok || rc != 0 || strstr(out, "apple\nbanana\npear") == NULL) {
        snprintf(err, err_sz, "sort -u failed: got '%s'", out);
        return false;
    }
    return true;
}

static bool test_hexdump(Shell *shell, char *err, size_t err_sz) {
    char tmp[MAX_PATH];
    create_temp_file(tmp, sizeof(tmp), "ABC");
    char out[512];
    int rc = 0;
    char *argv[] = { "hexdump", "-C", tmp, NULL };
    bool ok = run_cmd_capture(cmd_hexdump, shell, 3, argv, out, sizeof(out), &rc);
    remove(tmp);
    if (!ok || rc != 0 || (strstr(out, "41") == NULL && strstr(out, "ABC") == NULL)) {
        snprintf(err, err_sz, "hexdump output missing hex bytes: got '%s'", out);
        return false;
    }
    return true;
}

static bool test_base64(Shell *shell, char *err, size_t err_sz) {
    char tmp[MAX_PATH];
    create_temp_file(tmp, sizeof(tmp), "ntzsh");
    char out[512];
    int rc = 0;
    char *argv[] = { "base64", tmp, NULL };
    bool ok = run_cmd_capture(cmd_base64, shell, 2, argv, out, sizeof(out), &rc);
    remove(tmp);
    if (!ok || rc != 0 || strstr(out, "bnR6c2g=") == NULL) {
        snprintf(err, err_sz, "base64 encode failed: expected 'bnR6c2g=', got '%s'", out);
        return false;
    }
    return true;
}

/* Group 7: Process & Resource Inspection */
static bool test_ps(Shell *shell, char *err, size_t err_sz) {
    char out[4096];
    int rc = 0;
    char *argv[] = { "ps", NULL };
    bool ok = run_cmd_capture(cmd_ps, shell, 1, argv, out, sizeof(out), &rc);
    if (!ok || rc != 0 || strstr(out, "PID") == NULL) {
        snprintf(err, err_sz, "ps failed or missing PID column: got '%s'", out);
        return false;
    }
    return true;
}

static bool test_free(Shell *shell, char *err, size_t err_sz) {
    char out[1024];
    int rc = 0;
    char *argv[] = { "free", "-m", NULL };
    bool ok = run_cmd_capture(cmd_free, shell, 2, argv, out, sizeof(out), &rc);
    if (!ok || rc != 0 || strstr(out, "Mem:") == NULL) {
        snprintf(err, err_sz, "free -m failed: got '%s'", out);
        return false;
    }
    return true;
}

static bool test_uptime(Shell *shell, char *err, size_t err_sz) {
    char out[512];
    int rc = 0;
    char *argv[] = { "uptime", NULL };
    bool ok = run_cmd_capture(cmd_uptime, shell, 1, argv, out, sizeof(out), &rc);
    if (!ok || rc != 0 || strstr(out, "up") == NULL) {
        snprintf(err, err_sz, "uptime failed: got '%s'", out);
        return false;
    }
    return true;
}

static bool test_vmstat(Shell *shell, char *err, size_t err_sz) {
    char out[1024];
    int rc = 0;
    char *argv[] = { "vmstat", "-c", "1", NULL };
    bool ok = run_cmd_capture(cmd_vmstat, shell, 3, argv, out, sizeof(out), &rc);
    if (!ok || rc != 0 || strstr(out, "procs") == NULL) {
        snprintf(err, err_sz, "vmstat failed: got '%s'", out);
        return false;
    }
    return true;
}

static bool test_top_utility(Shell *shell, char *err, size_t err_sz) {
    char out[8192];
    int rc = 0;
    char *argv[] = { "top", "-b", "-n", "1", NULL };
    bool ok = run_cmd_capture(cmd_top, shell, 4, argv, out, sizeof(out), &rc);
    if (!ok || rc != 0) {
        snprintf(err, err_sz, "top -b -n 1 exited with code %d", rc);
        return false;
    }
    if (strstr(out, "top -") == NULL || strstr(out, "Tasks:") == NULL || strstr(out, "%Cpu(s):") == NULL) {
        snprintf(err, err_sz, "top summary header missing in output");
        return false;
    }
    if (strstr(out, "COMMAND") == NULL) {
        snprintf(err, err_sz, "top column header missing in output");
        return false;
    }
    return true;
}

/* Group 8: Shell Variables, State & Environment */
static bool test_shell_variables(Shell *shell, char *err, size_t err_sz) {
    char out[256];
    int rc = 0;
    run_line_capture(shell, "export NTZSH_SELFTEST_VAR=regression_check_pass", out, sizeof(out), &rc);
    char val[128] = {0};
    DWORD len = GetEnvironmentVariableA("NTZSH_SELFTEST_VAR", val, sizeof(val));
    if (len == 0 || strcmp(val, "regression_check_pass") != 0) {
        snprintf(err, err_sz, "export failed: GetEnvironmentVariableA returned %lu ('%s')", len, val);
        return false;
    }
    run_line_capture(shell, "unset NTZSH_SELFTEST_VAR", out, sizeof(out), &rc);
    len = GetEnvironmentVariableA("NTZSH_SELFTEST_VAR", val, sizeof(val));
    if (len != 0) {
        snprintf(err, err_sz, "unset failed: variable still present ('%s')", val);
        return false;
    }
    return true;
}

static bool test_shell_arith_expansion(Shell *shell, char *err, size_t err_sz) {
    char out[256];
    shell_expand_variables(shell, "$(( 10 * 10 + 5 ))", out, sizeof(out));
    if (strcmp(out, "105") != 0) {
        snprintf(err, err_sz, "Arithmetic expansion: expected 105, got '%s'", out);
        return false;
    }
    return true;
}

static bool test_shell_alias(Shell *shell, char *err, size_t err_sz) {
    char out[256];
    int rc = 0;
    run_line_capture(shell, "alias test_selftest_cmd=\"echo 42\"", out, sizeof(out), &rc);
    const char *resolved = shell_resolve_alias(shell, "test_selftest_cmd");
    if (!resolved || strstr(resolved, "echo 42") == NULL) {
        snprintf(err, err_sz, "alias resolution failed");
        return false;
    }
    run_line_capture(shell, "unalias test_selftest_cmd", out, sizeof(out), &rc);
    resolved = shell_resolve_alias(shell, "test_selftest_cmd");
    if (resolved && strstr(resolved, "echo 42") != NULL) {
        snprintf(err, err_sz, "unalias failed");
        return false;
    }
    return true;
}

static bool test_kill_l(Shell *shell, char *err, size_t err_sz) {
    char out[1024];
    int rc = 0;
    char *argv[] = { "kill", "-l", NULL };
    bool ok = run_cmd_capture(cmd_kill, shell, 2, argv, out, sizeof(out), &rc);
    if (!ok || rc != 0 || strstr(out, "SIGTERM") == NULL || strstr(out, "SIGKILL") == NULL) {
        snprintf(err, err_sz, "kill -l output missing standard signal names");
        return false;
    }
    return true;
}

static bool test_uname(Shell *shell, char *err, size_t err_sz) {
    char out[512];
    int rc = 0;
    char *argv[] = { "uname", "-a", NULL };
    bool ok = run_cmd_capture(cmd_uname, shell, 2, argv, out, sizeof(out), &rc);
    if (!ok || rc != 0 || (strstr(out, "Windows") == NULL && strstr(out, "NT") == NULL && strstr(out, "x86_64") == NULL)) {
        snprintf(err, err_sz, "uname -a returned invalid platform identifier: got '%s'", out);
        return false;
    }
    return true;
}

static bool test_which(Shell *shell, char *err, size_t err_sz) {
    char out[512];
    int rc = 0;
    char *argv[] = { "which", "top", NULL };
    bool ok = run_cmd_capture(cmd_which, shell, 2, argv, out, sizeof(out), &rc);
    if (!ok || rc != 0 || strstr(out, "top") == NULL) {
        snprintf(err, err_sz, "which top failed to identify top builtin: got '%s'", out);
        return false;
    }
    return true;
}

static bool test_uuidgen(Shell *shell, char *err, size_t err_sz) {
    char out[256] = {0};
    int rc = 0;
    char *argv[] = { "uuidgen", NULL };
    bool ok = run_cmd_capture(cmd_uuidgen, shell, 1, argv, out, sizeof(out), &rc);
    if (!ok || rc != 0 || strlen(out) < 36) {
        snprintf(err, err_sz, "uuidgen output too short");
        return false;
    }
    int hyphens = 0;
    for (size_t i = 0; i < strlen(out); i++) {
        if (out[i] == '-') hyphens++;
    }
    if (hyphens != 4) {
        snprintf(err, err_sz, "uuidgen output not a valid UUID format: got '%s'", out);
        return false;
    }
    return true;
}

static bool test_signify_fails_closed(Shell *shell, char *err, size_t err_sz) {
    char temp_dir[MAX_PATH];
    char sig_path[MAX_PATH];
    if (GetTempPathA(sizeof(temp_dir), temp_dir) == 0 ||
        GetTempFileNameA(temp_dir, "nzs", 0, sig_path) == 0) {
        snprintf(err, err_sz, "signify: could not allocate temporary path");
        return false;
    }
    DeleteFileA(sig_path);

    char out[128] = {0};
    int rc = 0;
    char *sign_argv[] = { "signify", "-S", "-m", "missing", "-x", sig_path, NULL };
    bool ok = run_cmd_capture(cmd_signify, shell, 6, sign_argv, out, sizeof(out), &rc);
    if (!ok || rc == 0 || GetFileAttributesA(sig_path) != INVALID_FILE_ATTRIBUTES) {
        DeleteFileA(sig_path);
        snprintf(err, err_sz, "signify -S did not fail closed");
        return false;
    }

    char *verify_argv[] = { "signify", "-V", "-m", "missing", "-x", sig_path, NULL };
    ok = run_cmd_capture(cmd_signify, shell, 6, verify_argv, out, sizeof(out), &rc);
    if (!ok || rc == 0) {
        snprintf(err, err_sz, "signify -V did not fail closed");
        return false;
    }
    return true;
}

static bool test_shell_argument_quoting(Shell *shell, char *err, size_t err_sz) {
    SetEnvironmentVariableA("NTZSH_AUDIT_INJECTED", NULL);
    char line[512] = "echo ";
    size_t len = strlen(line);
    if (!bsd_append_shell_arg(line, sizeof(line), &len,
                              "safe; export NTZSH_AUDIT_INJECTED=1", false)) {
        snprintf(err, err_sz, "could not build quoted test command");
        return false;
    }
    char out[512];
    int rc = 0;
    bool ok = run_line_capture(shell, line, out, sizeof(out), &rc);
    bool injected = GetEnvironmentVariableA("NTZSH_AUDIT_INJECTED", NULL, 0) != 0;
    SetEnvironmentVariableA("NTZSH_AUDIT_INJECTED", NULL);
    if (!ok || rc != 0 || injected || strstr(out, "safe; export NTZSH_AUDIT_INJECTED=1") == NULL) {
        snprintf(err, err_sz, "shell metacharacters escaped argument boundaries");
        return false;
    }
    return true;
}

static bool test_quoted_compound_text_stays_literal(Shell *shell, char *err, size_t err_sz) {
    char out[512];
    int rc = 0;
    bool ok = run_line_capture(
        shell,
        "echo 'if (unlikely) for while until function () (( $(( 1 )) ))'",
        out, sizeof(out), &rc);
    if (!ok || rc != 0 ||
        strstr(out, "if (unlikely) for while until function ()") == NULL) {
        snprintf(err, err_sz, "quoted compound syntax was reparsed: '%s'", out);
        return false;
    }
    return true;
}

static bool test_large_heredoc_redirection(Shell *shell, char *err, size_t err_sz) {
    (void)shell;
    RedirInfo info;
    memset(&info, 0, sizeof(info));
    info.has_heredoc = true;
    size_t content_len = 12000;
    info.heredoc_content = (char *)malloc(content_len + 1);
    if (!info.heredoc_content) {
        snprintf(err, err_sz, "out of memory");
        return false;
    }
    memset(info.heredoc_content, 'x', content_len);
    info.heredoc_content[content_len] = '\0';
    info.heredoc_len = content_len;

    RedirContext ctx;
    if (!redir_apply_crt(&info, &ctx)) {
        redir_info_free(&info);
        snprintf(err, err_sz, "large here-document setup failed");
        return false;
    }
    redir_info_free(&info);
    char buf[1024];
    size_t read_total = 0;
    while (read_total < content_len) {
        size_t got = fread(buf, 1, sizeof(buf), stdin);
        if (got == 0) break;
        read_total += got;
    }
    redir_restore_crt(&ctx);
    if (read_total != content_len) {
        snprintf(err, err_sz, "large here-document read %zu of %zu bytes",
                 read_total, content_len);
        return false;
    }
    return true;
}

static bool test_pipeline_execution(Shell *shell, char *err, size_t err_sz) {
    char out[512];
    int rc = 0;
    bool ok = run_line_capture(shell,
                               "echo regression_pipeline_verified | tr a-z A-Z",
                               out, sizeof(out), &rc);
    if (!ok || rc != 0 || strstr(out, "REGRESSION_PIPELINE_VERIFIED") == NULL) {
        snprintf(err, err_sz, "pipeline execution failed");
        return false;
    }
    return true;
}

static bool test_batch_call_arguments(Shell *shell, char *err, size_t err_sz) {
    char temp_dir[MAX_PATH];
    char script_path[MAX_PATH];
    if (GetTempPathA(sizeof(temp_dir), temp_dir) == 0 ||
        GetTempFileNameA(temp_dir, "nzb", 0, script_path) == 0) {
        snprintf(err, err_sz, "could not allocate batch test path");
        return false;
    }
    FILE *fp = fopen(script_path, "w");
    if (!fp) return false;
    fprintf(fp, "@echo off\ncall :sub hello world\ngoto :eof\n:sub\n"
                "echo %%1-%%2-%%*\ngoto :eof\n");
    fclose(fp);

    char command[MAX_PATH + 16];
    snprintf(command, sizeof(command), "call \"%s\"", script_path);
    char out[256];
    int rc = 0;
    bool ok = run_line_capture(shell, command, out, sizeof(out), &rc);
    remove(script_path);
    if (!ok || rc != 0 || strstr(out, "hello-world-hello world") == NULL) {
        snprintf(err, err_sz, "batch call arguments were not propagated: '%s'", out);
        return false;
    }
    return true;
}

static bool test_ast_argv_boundaries(Shell *shell, char *err, size_t err_sz) {
    char *argv[] = {"echo", "alpha beta", "", "it's", NULL};
    ASTNode *node = ast_create_cmd(argv, 4);
    if (!node) {
        snprintf(err, err_sz, "failed to create AST command");
        return false;
    }
    char out[256];
    int rc = 0;
    bool ok = run_ast_capture(shell, node, out, sizeof(out), &rc);
    ast_destroy(node);
    if (!ok || rc != 0 || strcmp(out, "alpha beta  it's\n") != 0) {
        snprintf(err, err_sz, "AST argv boundaries changed: rc=%d output='%s'", rc, out);
        return false;
    }
    return true;
}

static bool test_function_scope_restore(Shell *shell, char *err, size_t err_sz) {
    const char *name = "NTZSH_TEST_LOCAL_SCOPE";
    SetEnvironmentVariableA(name, "outer");
    if (!call_frame_push(shell, 0, NULL)) {
        snprintf(err, err_sz, "could not push test call frame");
        SetEnvironmentVariableA(name, NULL);
        return false;
    }
    local_var_set(shell, name, "inner");
    SetEnvironmentVariableA(name, "inner");
    if (local_var_get(shell, name) == NULL || strcmp(local_var_get(shell, name), "inner") != 0) {
        snprintf(err, err_sz, "local variable was not visible in its function");
        call_frame_pop(shell);
        SetEnvironmentVariableA(name, NULL);
        return false;
    }
    call_frame_pop(shell);
    char restored[64] = {0};
    GetEnvironmentVariableA(name, restored, sizeof(restored));
    if (strcmp(restored, "outer") != 0 || local_var_get(shell, name) != NULL) {
        snprintf(err, err_sz, "process environment/local scope was not restored: '%s'", restored);
        SetEnvironmentVariableA(name, NULL);
        return false;
    }

    CallFrame *before = shell->call_stack;
    for (int i = 0; i < 256; i++) {
        if (!call_frame_push(shell, 0, NULL)) {
            snprintf(err, err_sz, "recursion fixture failed at depth %d", i);
            while (shell->call_stack != before) call_frame_pop(shell);
            SetEnvironmentVariableA(name, NULL);
            return false;
        }
    }
    CallFrame *full = shell->call_stack;
    if (call_frame_push(shell, 0, NULL) || shell->call_stack != full) {
        snprintf(err, err_sz, "recursion-limit refusal altered the existing frame");
        while (shell->call_stack != before) call_frame_pop(shell);
        SetEnvironmentVariableA(name, NULL);
        return false;
    }
    while (shell->call_stack != before) call_frame_pop(shell);
    SetEnvironmentVariableA(name, NULL);
    return true;
}

static bool test_redir_rollback(Shell *shell, char *err, size_t err_sz) {
    (void)shell;
    char baseline_path[MAX_PATH];
    char input_path[MAX_PATH];
    char redirected_path[MAX_PATH];
    char capture_path[MAX_PATH];
    create_temp_file(baseline_path, sizeof(baseline_path), "ORIGINAL");
    create_temp_file(input_path, sizeof(input_path), "REDIRECTED");
    create_temp_file(redirected_path, sizeof(redirected_path), "");
    create_temp_file(capture_path, sizeof(capture_path), "");

    int saved_stdin = _dup(_fileno(stdin));
    int saved_stdout = _dup(_fileno(stdout));
    int baseline_fd = _open(baseline_path, _O_RDONLY);
    int capture_fd = _open(capture_path, _O_WRONLY | _O_TRUNC);
    if (saved_stdin < 0 || saved_stdout < 0 || baseline_fd < 0 || capture_fd < 0 ||
        _dup2(baseline_fd, _fileno(stdin)) != 0 || _dup2(capture_fd, _fileno(stdout)) != 0) {
        snprintf(err, err_sz, "could not prepare redirection rollback fixture");
        if (baseline_fd >= 0) _close(baseline_fd);
        if (capture_fd >= 0) _close(capture_fd);
        if (saved_stdin >= 0) { _dup2(saved_stdin, _fileno(stdin)); _close(saved_stdin); }
        if (saved_stdout >= 0) { _dup2(saved_stdout, _fileno(stdout)); _close(saved_stdout); }
        remove(baseline_path); remove(input_path); remove(redirected_path); remove(capture_path);
        return false;
    }
    _close(baseline_fd);
    _close(capture_fd);
    clearerr(stdin);
    clearerr(stdout);

    RedirInfo info = {0};
    strcpy(info.stdin_file, input_path);
    strcpy(info.stdout_file, redirected_path);
    snprintf(info.stderr_file, sizeof(info.stderr_file), "%s.no_such_directory\\failure.log", capture_path);
    info.has_stdin = true;
    info.has_stdout = true;
    info.has_stderr = true;
    RedirContext ctx;
    bool applied = redir_apply_crt(&info, &ctx);
    const char marker[] = "rollback stdout restored\n";
    if (!applied) {
        _write(_fileno(stdout), marker, (unsigned int)(sizeof(marker) - 1));
    }
    char input_char = '\0';
    int read_count = _read(_fileno(stdin), &input_char, 1);

    fflush(stdout);
    _dup2(saved_stdin, _fileno(stdin));
    _close(saved_stdin);
    _dup2(saved_stdout, _fileno(stdout));
    _close(saved_stdout);
    clearerr(stdin);
    clearerr(stdout);

    FILE *capture = fopen(capture_path, "r");
    char captured[128] = {0};
    if (capture) {
        size_t n = fread(captured, 1, sizeof(captured) - 1, capture);
        captured[n] = '\0';
        fclose(capture);
    }
    remove(baseline_path); remove(input_path); remove(redirected_path); remove(capture_path);
    if (applied || read_count != 1 || input_char != 'O' || strcmp(captured, marker) != 0) {
        snprintf(err, err_sz, "failed redirection did not restore all CRT descriptors");
        return false;
    }
    return true;
}

static bool test_signify_ed25519_roundtrip(Shell *shell, char *err, size_t err_sz) {
    char pub_path[MAX_PATH], sec_path[MAX_PATH], msg_path[MAX_PATH], sig_path[MAX_PATH];
    create_temp_file(pub_path, sizeof(pub_path), "");
    create_temp_file(sec_path, sizeof(sec_path), "");
    create_temp_file(msg_path, sizeof(msg_path), "ntzsh-ed25519-payload");
    create_temp_file(sig_path, sizeof(sig_path), "");

    char out[256] = {0};
    int rc = 0;
    char *gen_argv[] = { "signify", "-G", "-p", pub_path, "-s", sec_path, NULL };
    bool ok = run_cmd_capture(cmd_signify, shell, 6, gen_argv, out, sizeof(out), &rc);
    if (!ok || rc != 0) {
        remove(pub_path); remove(sec_path); remove(msg_path); remove(sig_path);
        snprintf(err, err_sz, "signify -G failed (rc=%d)", rc);
        return false;
    }

    char *sign_argv[] = { "signify", "-S", "-s", sec_path, "-m", msg_path, "-x", sig_path, NULL };
    ok = run_cmd_capture(cmd_signify, shell, 8, sign_argv, out, sizeof(out), &rc);
    if (!ok || rc != 0) {
        remove(pub_path); remove(sec_path); remove(msg_path); remove(sig_path);
        snprintf(err, err_sz, "signify -S failed (rc=%d)", rc);
        return false;
    }

    char *ver_argv[] = { "signify", "-V", "-p", pub_path, "-m", msg_path, "-x", sig_path, NULL };
    ok = run_cmd_capture(cmd_signify, shell, 8, ver_argv, out, sizeof(out), &rc);
    if (!ok || rc != 0 || strstr(out, "Signature Verified") == NULL) {
        remove(pub_path); remove(sec_path); remove(msg_path); remove(sig_path);
        snprintf(err, err_sz, "signify -V failed on valid signature");
        return false;
    }

    FILE *mf = fopen(msg_path, "wb");
    if (mf) { fputs("tampered-payload", mf); fclose(mf); }
    ok = run_cmd_capture(cmd_signify, shell, 8, ver_argv, out, sizeof(out), &rc);
    remove(pub_path); remove(sec_path); remove(msg_path); remove(sig_path);
    if (!ok || rc == 0) {
        snprintf(err, err_sz, "signify -V accepted tampered payload");
        return false;
    }
    return true;
}

static bool test_ast_elif_and_nested_if(Shell *shell, char *err, size_t err_sz) {
    char out[512] = {0};
    int saved_stdout = _dup(_fileno(stdout));
    char cap_path[MAX_PATH];
    create_temp_file(cap_path, sizeof(cap_path), "");
    FILE *fp = fopen(cap_path, "w");
    if (saved_stdout < 0 || !fp) {
        if (saved_stdout >= 0) _close(saved_stdout);
        if (fp) fclose(fp);
        remove(cap_path);
        snprintf(err, err_sz, "could not prepare capture file");
        return false;
    }
    _dup2(_fileno(fp), _fileno(stdout));
    fclose(fp);

    const char *script =
        "X=2\n"
        "if [ \"$X\" = \"1\" ]; then\n"
        "  echo one\n"
        "elif [ \"$X\" = \"2\" ]; then\n"
        "  if [ \"a\" = \"a\" ]; then\n"
        "    echo nested_two\n"
        "  fi\n"
        "else\n"
        "  echo other\n"
        "fi\n";
    int rc = ast_execute_script(shell, script);
    fflush(stdout);
    _dup2(saved_stdout, _fileno(stdout));
    _close(saved_stdout);

    FILE *rf = fopen(cap_path, "r");
    if (rf) {
        size_t n = fread(out, 1, sizeof(out) - 1, rf);
        out[n] = '\0';
        fclose(rf);
    }
    remove(cap_path);

    if (rc != 0 || strstr(out, "nested_two") == NULL || strstr(out, "other") != NULL) {
        snprintf(err, err_sz, "elif/nested if output unexpected: '%s'", out);
        return false;
    }
    return true;
}

static bool test_batch_if_block_and_goto(Shell *shell, char *err, size_t err_sz) {
    char bat_path[MAX_PATH];
    create_temp_file(bat_path, sizeof(bat_path),
        "@echo off\n"
        "if \"1\"==\"1\" (\n"
        "  goto :target\n"
        ") else (\n"
        "  set NTZSH_BATCH_IF_TEST=else_branch\n"
        ")\n"
        "set NTZSH_BATCH_IF_TEST=fell_through\n"
        "goto :done\n"
        ":target\n"
        "set NTZSH_BATCH_IF_TEST=jumped\n"
        ":done\n");
    SetEnvironmentVariableA("NTZSH_BATCH_IF_TEST", NULL);
    int rc = batch_engine_execute_file(shell, bat_path, 0, NULL);
    char val[64] = {0};
    GetEnvironmentVariableA("NTZSH_BATCH_IF_TEST", val, sizeof(val));
    SetEnvironmentVariableA("NTZSH_BATCH_IF_TEST", NULL);
    remove(bat_path);
    if (rc != 0 || strcmp(val, "jumped") != 0) {
        snprintf(err, err_sz, "batch IF block GOTO produced '%s' (rc=%d)", val, rc);
        return false;
    }
    return true;
}

static bool test_assoc_arrays_and_zsh_flags(Shell *shell, char *err, size_t err_sz) {
    char out[256] = {0};
    int rc = 0;
    shell->vptr->execute_line(shell, "typeset -A NTZSH_MAP");
    shell->vptr->execute_line(shell, "NTZSH_MAP[host]=WinServer");
    bool ok = run_line_capture(shell, "echo ${NTZSH_MAP[host]} ${(U)NTZSH_MAP[host]} ${(L)NTZSH_MAP[host]}",
                               out, sizeof(out), &rc);
    if (!ok || rc != 0 || strstr(out, "WinServer WINSERVER winserver") == NULL) {
        snprintf(err, err_sz, "assoc array/flags produced '%s'", out);
        return false;
    }
    return true;
}

static bool test_nameref_zmodload_and_globs(Shell *shell, char *err, size_t err_sz) {
    char out[256] = {0};
    int rc = 0;

    bool ok = run_line_capture(shell, "zmodload zsh/datetime", out, sizeof(out), &rc);
    if (!ok || rc != 0) {
        snprintf(err, err_sz, "zmodload zsh/datetime failed (rc=%d)", rc);
        return false;
    }

    ok = run_line_capture(shell, "echo no_such_file_xyz_*(N) done", out, sizeof(out), &rc);
    if (!ok || rc != 0 || strstr(out, "done") == NULL || strstr(out, "no_such_file_xyz_") != NULL) {
        snprintf(err, err_sz, "nullglob *(N) failed: '%s'", out);
        return false;
    }

    const char *nr_script =
        "set_ref() {\n"
        "  local -n r=$1\n"
        "  r=nameref_ok\n"
        "}\n"
        "NTZSH_NR_TARGET=initial\n"
        "set_ref NTZSH_NR_TARGET\n";
    rc = ast_execute_script(shell, nr_script);
    char val[64] = {0};
    GetEnvironmentVariableA("NTZSH_NR_TARGET", val, sizeof(val));
    SetEnvironmentVariableA("NTZSH_NR_TARGET", NULL);
    if (rc != 0 || strcmp(val, "nameref_ok") != 0) {
        snprintf(err, err_sz, "local -n nameref produced '%s' (rc=%d)", val, rc);
        return false;
    }
    return true;
}

static bool test_batch_caret_and_for_tokens(Shell *shell, char *err, size_t err_sz) {
    char bat_path[MAX_PATH];
    create_temp_file(bat_path, sizeof(bat_path),
        "@echo off\n"
        "set NTZSH_CARE_TEST=hello^\n"
        "world\n"
        "for /f \"tokens=1,2* delims=:\" %%a in (\"alpha:beta:gamma:delta\") do set NTZSH_FOR_TOK=%%a-%%b-%%c\n");
    SetEnvironmentVariableA("NTZSH_CARE_TEST", NULL);
    SetEnvironmentVariableA("NTZSH_FOR_TOK", NULL);
    int rc = batch_engine_execute_file(shell, bat_path, 0, NULL);
    char v1[64] = {0}, v2[64] = {0};
    GetEnvironmentVariableA("NTZSH_CARE_TEST", v1, sizeof(v1));
    GetEnvironmentVariableA("NTZSH_FOR_TOK", v2, sizeof(v2));
    SetEnvironmentVariableA("NTZSH_CARE_TEST", NULL);
    SetEnvironmentVariableA("NTZSH_FOR_TOK", NULL);
    remove(bat_path);
    if (rc != 0 || strcmp(v1, "helloworld") != 0 || strcmp(v2, "alpha-beta-gamma:delta") != 0) {
        snprintf(err, err_sz, "batch caret/for-tokens got '%s' / '%s' (rc=%d)", v1, v2, rc);
        return false;
    }
    return true;
}

static bool test_omz_arrays_and_param_flags(Shell *shell, char *err, size_t err_sz) {
    char out[512] = {0};
    int rc = 0;
    shell->vptr->execute_line(shell, "NTZSH_ARR=(one two three)");
    shell->vptr->execute_line(shell, "NTZSH_ARR+=(four)");
    bool ok = run_line_capture(shell, "echo ${NTZSH_ARR[2]} ${#NTZSH_ARR} ${(j/:/)NTZSH_ARR}",
                               out, sizeof(out), &rc);
    if (!ok || rc != 0 || strstr(out, "two 4 one:two:three:four") == NULL) {
        snprintf(err, err_sz, "1-based array/flags produced '%s'", out);
        return false;
    }

    ok = run_line_capture(shell, "[[ \"abc-123\" =~ ([a-z]+)-([0-9]+) ]] && echo $MATCH:${match[1]}:${match[2]}",
                          out, sizeof(out), &rc);
    if (!ok || rc != 0 || strstr(out, "abc-123:abc:123") == NULL) {
        snprintf(err, err_sz, "[[ =~ ]] capture produced '%s'", out);
        return false;
    }
    return true;
}

static bool test_omz_fpath_autoload_and_always(Shell *shell, char *err, size_t err_sz) {
    char temp_dir[MAX_PATH] = {0};
    DWORD tp_len = GetTempPathA(sizeof(temp_dir), temp_dir);
    if (tp_len == 0 || tp_len >= sizeof(temp_dir)) {
        snprintf(err, err_sz, "GetTempPathA failed");
        return false;
    }
    size_t tlen = strlen(temp_dir);
    if (tlen > 0 && (temp_dir[tlen - 1] == '\\' || temp_dir[tlen - 1] == '/')) temp_dir[tlen - 1] = '\0';

    char fn_path[MAX_PATH];
    snprintf(fn_path, sizeof(fn_path), "%s\\ntzsh_auto_testfn", temp_dir);
    FILE *fp = fopen(fn_path, "w");
    if (!fp) {
        snprintf(err, err_sz, "could not create autoload fixture");
        return false;
    }
    fprintf(fp, "#autoload\nexport NTZSH_AUTO_OUT=loaded_ok\n");
    fclose(fp);

    char cmd[MAX_PATH + 64];
    snprintf(cmd, sizeof(cmd), "fpath=(%s)", temp_dir);
    shell->vptr->execute_line(shell, cmd);
    shell->vptr->execute_line(shell, "autoload -Uz ntzsh_auto_testfn");
    SetEnvironmentVariableA("NTZSH_AUTO_OUT", NULL);
    shell->vptr->execute_line(shell, "ntzsh_auto_testfn");
    char out_val[64] = {0};
    GetEnvironmentVariableA("NTZSH_AUTO_OUT", out_val, sizeof(out_val));
    SetEnvironmentVariableA("NTZSH_AUTO_OUT", NULL);
    remove(fn_path);
    if (strcmp(out_val, "loaded_ok") != 0) {
        snprintf(err, err_sz, "autoload from fpath produced '%s'", out_val);
        return false;
    }

    int rc = ast_execute_script(shell, "{ export NTZSH_ALWAYS=try; } always { export NTZSH_ALWAYS=always_ok; }\n");
    GetEnvironmentVariableA("NTZSH_ALWAYS", out_val, sizeof(out_val));
    SetEnvironmentVariableA("NTZSH_ALWAYS", NULL);
    if (rc != 0 || strcmp(out_val, "always_ok") != 0) {
        snprintf(err, err_sz, "always block produced '%s' (rc=%d)", out_val, rc);
        return false;
    }
    return true;
}

static bool test_omz_zstyle_compadd_zle_and_hooks(Shell *shell, char *err, size_t err_sz) {
    shell->vptr->execute_line(shell, "zstyle ':completion:*:git:*' tag-order local-branches");
    shell->vptr->execute_line(shell, "zstyle -s ':completion:*:git:status' tag-order NTZSH_ZS_VAL");
    char zs_val[64] = {0};
    GetEnvironmentVariableA("NTZSH_ZS_VAL", zs_val, sizeof(zs_val));
    SetEnvironmentVariableA("NTZSH_ZS_VAL", NULL);
    if (strcmp(zs_val, "local-branches") != 0) {
        snprintf(err, err_sz, "zstyle lookup produced '%s'", zs_val);
        return false;
    }

    zsh_compadd_clear(shell);
    shell->vptr->execute_line(shell, "compadd -P '--' alpha beta");
    if (shell->compadd_count != 2 || strcmp(shell->compadd_items[0].word, "--alpha") != 0) {
        zsh_compadd_clear(shell);
        snprintf(err, err_sz, "compadd produced %d items", shell->compadd_count);
        return false;
    }
    zsh_compadd_clear(shell);

    ast_execute_script(shell, "my_zle_fn() {\n  export BUFFER=\"prefix_$BUFFER\"\n}\n");
    shell->vptr->execute_line(shell, "zle -N my-widget my_zle_fn");
    char buf[NTZSH_MAX_INPUT] = "cmd";
    int cpos = 3, blen = 3;
    bool invoked = zsh_zle_invoke_widget(shell, "my-widget", buf, &cpos, &blen, sizeof(buf));
    if (!invoked || strcmp(buf, "prefix_cmd") != 0) {
        snprintf(err, err_sz, "zle widget produced '%s' (invoked=%d)", buf, (int)invoked);
        return false;
    }
    return true;
}

static bool test_omz_emulate_print_shortfor_devnull(Shell *shell, char *err, size_t err_sz) {
    /* emulate -L scoping */
    shell->opt_posix = false;
    ast_execute_script(shell, "emulate_test_fn() {\n  emulate -L sh\n}\nemulate_test_fn\n");
    if (shell->opt_posix) {
        snprintf(err, err_sz, "emulate -L leaked posix option outside function");
        shell->opt_posix = false;
        return false;
    }

    /* print -r / -P and /dev/null redirection */
    char out[256] = {0};
    int rc = 0;
    bool ok = run_line_capture(shell, "print -r -n hello_print && echo _ok > /dev/null", out, sizeof(out), &rc);
    if (!ok || rc != 0 || strcmp(out, "hello_print") != 0) {
        snprintf(err, err_sz, "print /dev/null produced '%s' (rc=%d)", out, rc);
        return false;
    }

    /* short for-loop & case ;& fallthrough */
    SetEnvironmentVariableA("NTZSH_SHORTFOR", NULL);
    rc = ast_execute_script(shell,
        "for x (a b); do\n"
        "  export NTZSH_SHORTFOR=\"$x\"\n"
        "done\n"
        "case b in\n"
        "  b) export NTZSH_CASE=first ;&\n"
        "  c) export NTZSH_CASE=\"${NTZSH_CASE}_fall\" ;;\n"
        "esac\n");
    char sf[32] = {0}, cf[32] = {0};
    GetEnvironmentVariableA("NTZSH_SHORTFOR", sf, sizeof(sf));
    GetEnvironmentVariableA("NTZSH_CASE", cf, sizeof(cf));
    SetEnvironmentVariableA("NTZSH_SHORTFOR", NULL);
    SetEnvironmentVariableA("NTZSH_CASE", NULL);
    if (rc != 0 || strcmp(sf, "b") != 0 || strcmp(cf, "first_fall") != 0) {
        snprintf(err, err_sz, "short-for/case-fallthrough got '%s' / '%s'", sf, cf);
        return false;
    }
    return true;
}

static bool test_omz_cmdsub_printf_zstat_compaudit(Shell *shell, char *err, size_t err_sz) {
    /* Nested $(...) command substitution & printf -v */
    char out[256] = {0};
    int rc = 0;
    shell->vptr->execute_line(shell, "printf -v NTZSH_PVAR '%s-%d' val 42");
    bool ok = run_line_capture(shell, "echo $(echo outer_$(echo inner)) $NTZSH_PVAR", out, sizeof(out), &rc);
    SetEnvironmentVariableA("NTZSH_PVAR", NULL);
    if (!ok || rc != 0 || strstr(out, "outer_inner val-42") == NULL) {
        snprintf(err, err_sz, "nested $() / printf -v produced '%s'", out);
        return false;
    }

    /* Multi-line && continuation */
    SetEnvironmentVariableA("NTZSH_ML_AND", NULL);
    rc = ast_execute_script(shell, "true &&\nexport NTZSH_ML_AND=ml_ok\n");
    char ml[32] = {0};
    GetEnvironmentVariableA("NTZSH_ML_AND", ml, sizeof(ml));
    SetEnvironmentVariableA("NTZSH_ML_AND", NULL);
    if (rc != 0 || strcmp(ml, "ml_ok") != 0) {
        snprintf(err, err_sz, "multi-line && produced '%s'", ml);
        return false;
    }

    /* zmodload zsh/stat + zstat + compaudit */
    ok = run_line_capture(shell, "zmodload zsh/stat && zstat -H NTZSH_ST bin/zsh.exe && echo ${NTZSH_ST[size]}",
                          out, sizeof(out), &rc);
    if (!ok || rc != 0 || atoi(out) <= 0) {
        snprintf(err, err_sz, "zstat produced '%s' (rc=%d)", out, rc);
        return false;
    }

    SetEnvironmentVariableA("ZSH_DISABLE_COMPFIX", "true");
    shell->vptr->execute_line(shell, "compaudit");
    rc = shell->last_exit_code;
    SetEnvironmentVariableA("ZSH_DISABLE_COMPFIX", NULL);
    if (rc != 0) {
        snprintf(err, err_sz, "compaudit with ZSH_DISABLE_COMPFIX=true returned %d", rc);
        return false;
    }

    /* /dev/tty mapping in redir_extract */
    char *rargv[5] = { "echo", "hi", ">", "/dev/tty", NULL };
    int rargc = 4;
    RedirInfo ri;
    if (!redir_extract(&rargc, rargv, &ri) || !ri.has_stdout || _stricmp(ri.stdout_file, "CONOUT$") != 0) {
        snprintf(err, err_sz, "/dev/tty did not map to CONOUT$ ('%s')", ri.stdout_file);
        return false;
    }
    return true;
}

static bool test_omz_slurp_eval_coproc_zpty(Shell *shell, char *err, size_t err_sz) {
    char tmp_path[MAX_PATH];
    create_temp_file(tmp_path, sizeof(tmp_path), "slurp_ok\n");
    char cmd[MAX_PATH + 32], out[256] = {0};
    int rc = 0;
    snprintf(cmd, sizeof(cmd), "echo $(<%s)", tmp_path);
    bool ok = run_line_capture(shell, cmd, out, sizeof(out), &rc);
    remove(tmp_path);
    if (!ok || rc != 0 || strstr(out, "slurp_ok") == NULL) {
        snprintf(err, err_sz, "$(<file) produced '%s' (rc=%d)", out, rc);
        return false;
    }

    SetEnvironmentVariableA("NTZSH_INNER_E", "eval_done");
    SetEnvironmentVariableA("NTZSH_OUTER_E", "$NTZSH_INNER_E");
    ok = run_line_capture(shell, "echo ${(e)NTZSH_OUTER_E}", out, sizeof(out), &rc);
    SetEnvironmentVariableA("NTZSH_INNER_E", NULL);
    SetEnvironmentVariableA("NTZSH_OUTER_E", NULL);
    if (!ok || rc != 0 || strstr(out, "eval_done") == NULL) {
        snprintf(err, err_sz, "${(e)var} produced '%s'", out);
        return false;
    }

    ok = run_line_capture(shell, "zmodload zsh/zpty && zpty -l", out, sizeof(out), &rc);
    if (!ok || rc != 0 || !is_builtin("coproc")) {
        snprintf(err, err_sz, "zpty/coproc check failed (rc=%d)", rc);
        return false;
    }
    return true;
}

static bool test_ast_recursive_descent_nesting_and_quoting(Shell *shell, char *err, size_t err_sz) {
    char out[512];
    int rc = -1;
    bool ok;

    /* 1. Deeply nested if inside case inside for inside brace+always block,
     *    with quoted keywords inside that must not terminate outer blocks. */
    const char *script1 =
        "{ "
        "  out_acc=''; "
        "  for item in a b; do "
        "    case $item in "
        "      a) "
        "        if [ \"$item\" = \"a\" ]; then "
        "          out_acc=\"${out_acc}$(echo \"if\" 'fi' \"done\" 'esac')|\"; "
        "        fi "
        "        ;; "
        "      b) "
        "        if [ \"$item\" = \"b\" ]; then "
        "          out_acc=\"${out_acc}B\"; "
        "        fi "
        "        ;; "
        "    esac; "
        "  done; "
        "} always { "
        "  out_acc=\"${out_acc}:FIN\"; "
        "}; "
        "printf '%s' \"$out_acc\"";

    ok = run_line_capture(shell, script1, out, sizeof(out), &rc);
    if (!ok || rc != 0 || strcmp(out, "if fi done esac|B:FIN") != 0) {
        snprintf(err, err_sz, "nested/quoted AST block failed (rc=%d, out='%s')", rc, out);
        return false;
    }

    /* 2. Multi-iteration while loop executing pre-parsed AST body cleanly */
    const char *script2 =
        "n=0; sum=0; "
        "while [ $n -lt 4 ]; do "
        "  if [ $n -eq 2 ]; then "
        "    sum=$((sum + 10)); "
        "  else "
        "    sum=$((sum + n)); "
        "  fi; "
        "  n=$((n + 1)); "
        "done; "
        "printf '%d:%d' \"$n\" \"$sum\"";

    ok = run_line_capture(shell, script2, out, sizeof(out), &rc);
    if (!ok || rc != 0 || strcmp(out, "4:14") != 0) {
        snprintf(err, err_sz, "multi-iteration while AST failed (rc=%d, out='%s')", rc, out);
        return false;
    }
    return true;
}

static bool test_omz_compound_redir_pipe_flags_and_params(Shell *shell, char *err, size_t err_sz) {
    char out[512];
    int rc = -1;
    bool ok;

    char tdir[MAX_PATH], tfile[MAX_PATH];
    if (!GetTempPathA(sizeof(tdir), tdir) || !GetTempFileNameA(tdir, "omr", 0, tfile)) {
        snprintf(err, err_sz, "temp file creation failed");
        return false;
    }

    /* 1. Compound redirections: { ... } > file and while read ... done < file */
    char cmd_redir[1024];
    snprintf(cmd_redir, sizeof(cmd_redir),
             "{ echo one; echo two; } > '%s'; "
             "acc=''; "
             "while IFS= read -r ln; do acc=\"${acc}[$ln]\"; done < '%s'; "
             "printf '%%s' \"$acc\"",
             tfile, tfile);
    ok = run_line_capture(shell, cmd_redir, out, sizeof(out), &rc);
    DeleteFileA(tfile);
    if (!ok || rc != 0 || strcmp(out, "[one][two]") != 0) {
        snprintf(err, err_sz, "compound redir failed (rc=%d, out='%s')", rc, out);
        return false;
    }

    /* 2. Compound pipeline: for ... done | sort */
    ok = run_line_capture(shell, "for x in c a b; do echo \"$x\"; done | sort", out, sizeof(out), &rc);
    const char *pa = strchr(out, 'a');
    const char *pb = strchr(out, 'b');
    const char *pc = strchr(out, 'c');
    if (!ok || rc != 0 || !pa || !pb || !pc || !(pa < pb && pb < pc)) {
        snprintf(err, err_sz, "compound pipeline failed (rc=%d, out='%s')", rc, out);
        return false;
    }

    /* 3. Zsh parameter flags (Q), (kv), (s.:.) */
    ok = run_line_capture(shell, "qstr=\"'hello world'\"; typeset -A am; am[k1]=v1; printf '%s|%s|%s' \"${(Q)qstr}\" \"${(kv)am}\" \"${(s.:.)PATH%%:*}\"", out, sizeof(out), &rc);
    if (!ok || rc != 0 || strncmp(out, "hello world|k1 v1|", 18) != 0) {
        snprintf(err, err_sz, "parameter flags (Q)/(kv) failed (rc=%d, out='%s')", rc, out);
        return false;
    }

    /* 4. Live zsh/parameter lookups ($+commands, $+functions, $+aliases, $options) */
    ok = run_line_capture(shell,
                          "omz_probe_fn() { :; }; alias omz_probe_al='echo ok'; "
                          "printf '%s:%s:%s:%s:%s' "
                          "\"${+commands[echo]}\" \"${+commands[no_such_ntzsh_cmd_xyz]}\" "
                          "\"${+functions[omz_probe_fn]}\" \"${+aliases[omz_probe_al]}\" "
                          "\"${options[errexit]}\"",
                          out, sizeof(out), &rc);
    if (!ok || rc != 0 || strcmp(out, "1:0:1:1:off") != 0) {
        snprintf(err, err_sz, "zsh/parameter lookups failed (rc=%d, out='%s')", rc, out);
        return false;
    }
    return true;
}

static bool test_compsys_compset_and_omz_bootstrap(Shell *shell, char *err, size_t err_sz) {
    char out[512];
    int rc = -1;
    bool ok;

    /* 1. compset -P, compstate[nmatches], _tags, _requested, _wanted */
    ok = run_line_capture(shell,
                          "compinit; "
                          "PREFIX='--branch=main'; IPREFIX=''; "
                          "compset -P '*='; "
                          "_tags branches; "
                          "_requested branches && _wanted branches expl 'branch' compadd main dev; "
                          "printf '%s|%s|%s' \"$IPREFIX\" \"$PREFIX\" \"${compstate[nmatches]}\"",
                          out, sizeof(out), &rc);
    if (!ok || rc != 0 || strcmp(out, "--branch=|main|2") != 0) {
        snprintf(err, err_sz, "compset/_tags/_wanted/compstate failed (rc=%d, out='%s')", rc, out);
        return false;
    }

    /* 2. Simulated OMZ $ZSH tree bootstrap */
    char tdir[MAX_PATH];
    if (!GetTempPathA(sizeof(tdir), tdir)) return false;
    char zdir[MAX_PATH];
    snprintf(zdir, sizeof(zdir), "%s\\ntzsh_omz_smoke_%lu", tdir, (unsigned long)GetCurrentProcessId());
    char lib_dir[MAX_PATH], plug_dir[MAX_PATH], theme_dir[MAX_PATH];
    snprintf(lib_dir, sizeof(lib_dir), "%s\\lib", zdir);
    snprintf(plug_dir, sizeof(plug_dir), "%s\\plugins\\git", zdir);
    snprintf(theme_dir, sizeof(theme_dir), "%s\\themes", zdir);
    CreateDirectoryA(zdir, NULL);
    CreateDirectoryA(lib_dir, NULL);
    char plugins_root[MAX_PATH];
    snprintf(plugins_root, sizeof(plugins_root), "%s\\plugins", zdir);
    CreateDirectoryA(plugins_root, NULL);
    CreateDirectoryA(plug_dir, NULL);
    CreateDirectoryA(theme_dir, NULL);

    char p_gitlib[MAX_PATH], p_gitplug[MAX_PATH], p_theme[MAX_PATH], p_omz[MAX_PATH];
    snprintf(p_gitlib, sizeof(p_gitlib), "%s\\git.zsh", lib_dir);
    snprintf(p_gitplug, sizeof(p_gitplug), "%s\\git.plugin.zsh", plug_dir);
    snprintf(p_theme, sizeof(p_theme), "%s\\robby.zsh-theme", theme_dir);
    snprintf(p_omz, sizeof(p_omz), "%s\\oh-my-zsh.sh", zdir);

    FILE *f = fopen(p_gitlib, "wb");
    if (f) { fprintf(f, "git_prompt_info() { emulate -L zsh; echo 'git:(main)'; }\n"); fclose(f); }
    f = fopen(p_gitplug, "wb");
    if (f) { fprintf(f, "alias gst='git status'\ncompdef _git gst\n"); fclose(f); }
    f = fopen(p_theme, "wb");
    if (f) { fprintf(f, "PROMPT='$(git_prompt_info)'\n"); fclose(f); }
    f = fopen(p_omz, "wb");
    if (f) {
        fprintf(f,
                "source \"%s/lib/git.zsh\"\n"
                "for p in $plugins; do source \"%s/plugins/$p/$p.plugin.zsh\"; done\n"
                "source \"%s/themes/$ZSH_THEME.zsh-theme\"\n",
                zdir, zdir, zdir);
        fclose(f);
    }

    char cmd_omz[1024];
    snprintf(cmd_omz, sizeof(cmd_omz),
             "ZSH_THEME=robby; plugins=(git); source '%s'; "
             "printf '%%s|%%s|%%s' \"$(git_prompt_info)\" \"${aliases[gst]}\" \"${(e)PROMPT}\"",
             p_omz);
    ok = run_line_capture(shell, cmd_omz, out, sizeof(out), &rc);

    DeleteFileA(p_omz);
    DeleteFileA(p_theme);
    DeleteFileA(p_gitplug);
    DeleteFileA(p_gitlib);
    RemoveDirectoryA(theme_dir);
    RemoveDirectoryA(plug_dir);
    RemoveDirectoryA(plugins_root);
    RemoveDirectoryA(lib_dir);
    RemoveDirectoryA(zdir);

    if (!ok || rc != 0 || strcmp(out, "git:(main)|git status|git:(main)") != 0) {
        snprintf(err, err_sz, "OMZ bootstrap smoke failed (rc=%d, out='%s')", rc, out);
        return false;
    }
    return true;
}

static bool test_nested_heredoc_subscript_params_and_win_posix_emu(Shell *shell, char *err, size_t err_sz) {
    char out[512];
    int rc = -1;
    bool ok;

    /* 1. Nested <<EOF inside compound if/for block */
    const char *hscript =
        "if true; then\n"
        "  cat <<EOF\n"
        "hello_nested\n"
        "EOF\n"
        "fi\n";
    ok = run_line_capture(shell, hscript, out, sizeof(out), &rc);
    if (!ok || rc != 0 || strstr(out, "hello_nested") == NULL) {
        snprintf(err, err_sz, "nested heredoc in if block failed (rc=%d, out='%s')", rc, out);
        return false;
    }

    /* 2. Array subscript search flags (i) and (r) + secondary zsh/parameter tables */
    ok = run_line_capture(shell,
                          "arr=(alpha beta gamma); "
                          "printf '%s:%s:%s' \"${arr[(i)bet*]}\" \"${arr[(r)gam*]}\" \"${+nameddirs[HOME]}\"",
                          out, sizeof(out), &rc);
    if (!ok || rc != 0 || strcmp(out, "2:gamma:1") != 0) {
        snprintf(err, err_sz, "subscript flags or nameddirs failed (rc=%d, out='%s')", rc, out);
        return false;
    }

    /* 3. Virtual /proc entries, /etc/os-release, and ssh-agent -s emulation */
    ok = run_line_capture(shell,
                          "grep -q processor /proc/cpuinfo && grep -q MemTotal /proc/meminfo && "
                          "grep -q windows /etc/os-release && [ -e /proc/self/exe ] && "
                          "eval \"$(ssh-agent -s)\" >/dev/null && printf '%s' \"$SSH_AUTH_SOCK\"",
                          out, sizeof(out), &rc);
    if (!ok || rc != 0 || strstr(out, "openssh-ssh-agent") == NULL) {
        snprintf(err, err_sz, "virtual /proc or ssh-agent emulation failed (rc=%d, out='%s')", rc, out);
        return false;
    }
    return true;
}

static bool test_zsh_bash_gap_fixes(Shell *shell, char *err, size_t err_sz) {
    char out[512];
    int rc = -1;
    bool ok;

    /* 1. Nested Zsh ${${...}} + Bash case modifiers ^^ / ^ / ,, / , + indirect ${!ref} */
    ok = run_line_capture(shell,
                          "lines='one\ntwo\nthree'; w='helloWorld'; target='ok_indir'; ref='target'; "
                          "printf '%s|%s|%s|%s|%s|%s' "
                          "\"${${(f)lines}[2]}\" \"${w^^}\" \"${w,,}\" \"${w,}\" \"${!ref}\" \"${${(U)w}%%WORLD}\"",
                          out, sizeof(out), &rc);
    if (!ok || rc != 0 || strcmp(out, "two|HELLOWORLD|helloworld|helloWorld|ok_indir|HELLO") != 0) {
        snprintf(err, err_sz, "nested/case/indirect expansion failed (rc=%d, out='%s')", rc, out);
        return false;
    }

    /* 2. Bash ${!arr[@]}, shopt -s ksharrays, emulate -L bash, and mapfile -t */
    ok = run_line_capture(shell,
                          "bfn() { emulate -L bash; declare -a ba=(x y z); printf '%s:%s' \"${ba[0]}\" \"${!ba[@]}\"; }; "
                          "bfn; "
                          "printf '|'; "
                          "shopt -s extglob && shopt -q extglob && printf 'S1'; "
                          "mapfile -t mf_arr <<< $'alpha\\nbeta'; "
                          "printf '|%s:%s' \"${mf_arr[1]}\" \"${mf_arr[2]}\"",
                          out, sizeof(out), &rc);
    if (!ok || rc != 0 || strcmp(out, "x:0 1 2|S1|alpha:beta") != 0) {
        snprintf(err, err_sz, "bash shopt/ksharrays/mapfile failed (rc=%d, out='%s')", rc, out);
        return false;
    }

    /* 3. Zsh glob qualifiers *(.) *(/) *(on) */
    char tdir[MAX_PATH], gdir[MAX_PATH];
    if (!GetTempPathA(sizeof(tdir), tdir)) return false;
    snprintf(gdir, sizeof(gdir), "%sntzsh_globq_%lu", tdir, (unsigned long)GetCurrentProcessId());
    CreateDirectoryA(gdir, NULL);
    char fa[MAX_PATH], fb[MAX_PATH], dsub[MAX_PATH];
    snprintf(fa, sizeof(fa), "%s\\b.txt", gdir);
    snprintf(fb, sizeof(fb), "%s\\a.txt", gdir);
    snprintf(dsub, sizeof(dsub), "%s\\sub", gdir);
    CreateDirectoryA(dsub, NULL);
    FILE *fp = fopen(fa, "wb"); if (fp) { fputs("b", fp); fclose(fp); }
    fp = fopen(fb, "wb"); if (fp) { fputs("a", fp); fclose(fp); }

    char gcmd[512];
    snprintf(gcmd, sizeof(gcmd), "echo %s/*(.on)", gdir);
    ok = run_line_capture(shell, gcmd, out, sizeof(out), &rc);
    const char *pa = strstr(out, "a.txt");
    const char *pb = strstr(out, "b.txt");
    const char *ps = strstr(out, "sub");
    DeleteFileA(fa);
    DeleteFileA(fb);
    RemoveDirectoryA(dsub);
    RemoveDirectoryA(gdir);
    if (!ok || rc != 0 || !pa || !pb || ps != NULL || !(pa < pb)) {
        snprintf(err, err_sz, "zsh glob qualifiers *(.on) failed (rc=%d, out='%s')", rc, out);
        return false;
    }
    return true;
}

static bool test_posix_compat_enhancements(Shell *shell, char *err, size_t err_sz) {
    /* 1. UAX #29 grapheme cluster width: ZWJ family emoji = 2 cols, combining e+acute = 1 col */
    const char *zwj_family = "\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7";
    int zw = utf8_display_width(zwj_family, (int)strlen(zwj_family), 0);
    if (zw != 2) {
        snprintf(err, err_sz, "ZWJ emoji width expected 2, got %d", zw);
        return false;
    }
    const char *comb = "e\xCC\x81";
    int cw = utf8_display_width(comb, (int)strlen(comb), 0);
    if (cw != 1) {
        snprintf(err, err_sz, "combining mark width expected 1, got %d", cw);
        return false;
    }

    /* 2. Virtual devices /dev/zero & /dev/urandom */
    char out[256] = {0};
    int rc = 0;
    if (!run_line_capture(shell, "wc -c < /dev/zero", out, sizeof(out), &rc) ||
        rc != 0 || atoi(out) != 4096) {
        snprintf(err, err_sz, "/dev/zero read failed: rc=%d out='%s'", rc, out);
        return false;
    }
    if (!run_line_capture(shell, "wc -c < /dev/urandom", out, sizeof(out), &rc) ||
        rc != 0 || atoi(out) != 4096) {
        snprintf(err, err_sz, "/dev/urandom read failed: rc=%d out='%s'", rc, out);
        return false;
    }

    /* 3. Process substitution <(cmd) */
    if (!run_line_capture(shell, "cat <(echo procsub-ok)", out, sizeof(out), &rc) ||
        rc != 0 || strstr(out, "procsub-ok") == NULL) {
        snprintf(err, err_sz, "process substitution failed: rc=%d out='%s'", rc, out);
        return false;
    }

    /* 4. Shebang (#!) execution & test -x */
    char tdir[MAX_PATH], shebang_file[MAX_PATH], plain_file[MAX_PATH];
    if (GetTempPathA(sizeof(tdir), tdir) > 0 &&
        GetTempFileNameA(tdir, "nzs", 0, shebang_file) > 0 &&
        GetTempFileNameA(tdir, "nzp", 0, plain_file) > 0) {
        FILE *sf = fopen(shebang_file, "wb");
        if (sf) {
            fprintf(sf, "#!/bin/sh\necho shebang-ok\n");
            fclose(sf);
        }
        FILE *pf = fopen(plain_file, "wb");
        if (pf) {
            fprintf(pf, "plain text\n");
            fclose(pf);
        }

        char cmd[512];
        snprintf(cmd, sizeof(cmd), "test -x \"%s\" && test ! -x \"%s\"", shebang_file, plain_file);
        rc = shell->vptr->execute_line(shell, cmd);
        if (rc != 0) {
            DeleteFileA(shebang_file);
            DeleteFileA(plain_file);
            snprintf(err, err_sz, "test -x shebang vs plain failed: rc=%d", rc);
            return false;
        }

        snprintf(cmd, sizeof(cmd), "\"%s\"", shebang_file);
        bool ok = run_line_capture(shell, cmd, out, sizeof(out), &rc);
        DeleteFileA(shebang_file);
        DeleteFileA(plain_file);
        if (!ok || rc != 0 || strstr(out, "shebang-ok") == NULL) {
            snprintf(err, err_sz, "shebang execution failed: rc=%d out='%s'", rc, out);
            return false;
        }
    }

    /* 5. UTF-8 BOM + env -S multi-arg shebang */
    char bom_file[MAX_PATH], envs_file[MAX_PATH];
    if (GetTempPathA(sizeof(tdir), tdir) > 0 &&
        GetTempFileNameA(tdir, "nzb", 0, bom_file) > 0 &&
        GetTempFileNameA(tdir, "nze", 0, envs_file) > 0) {
        FILE *bf = fopen(bom_file, "wb");
        if (bf) {
            fprintf(bf, "\xEF\xBB\xBF#!/bin/sh\necho bom-shebang-ok\n");
            fclose(bf);
        }
        FILE *ef = fopen(envs_file, "wb");
        if (ef) {
            fprintf(ef, "#!/usr/bin/env -S sh --posix\necho env-s-ok\n");
            fclose(ef);
        }

        char cmd[512];
        snprintf(cmd, sizeof(cmd), "test -x \"%s\"", bom_file);
        rc = shell->vptr->execute_line(shell, cmd);
        if (rc != 0) {
            DeleteFileA(bom_file);
            DeleteFileA(envs_file);
            snprintf(err, err_sz, "test -x UTF-8 BOM shebang failed: rc=%d", rc);
            return false;
        }

        snprintf(cmd, sizeof(cmd), "\"%s\"", bom_file);
        bool ok1 = run_line_capture(shell, cmd, out, sizeof(out), &rc);
        DeleteFileA(bom_file);
        if (!ok1 || rc != 0 || strstr(out, "bom-shebang-ok") == NULL) {
            DeleteFileA(envs_file);
            snprintf(err, err_sz, "UTF-8 BOM shebang execution failed: rc=%d out='%s'", rc, out);
            return false;
        }

        snprintf(cmd, sizeof(cmd), "\"%s\"", envs_file);
        bool ok2 = run_line_capture(shell, cmd, out, sizeof(out), &rc);
        DeleteFileA(envs_file);
        if (!ok2 || rc != 0 || strstr(out, "env-s-ok") == NULL) {
            snprintf(err, err_sz, "env -S shebang execution failed: rc=%d out='%s'", rc, out);
            return false;
        }
    }

    if (shell_continuation_needed("echo hello | cat", 16) != NULL ||
        shell_continuation_needed("echo a && echo b", 16) != NULL) {
        snprintf(err, err_sz, "shell_continuation_needed failed on pipe/and operator");
        return false;
    }
    return true;
}

static bool test_azure_integration(Shell *shell, char *err, size_t err_sz) {
    char tdir[MAX_PATH], az_dir[MAX_PATH], prof_path[MAX_PATH];
    if (!GetTempPathA(sizeof(tdir), tdir) ||
        !GetTempFileNameA(tdir, "nza", 0, az_dir)) {
        snprintf(err, err_sz, "failed to create temp path");
        return false;
    }
    DeleteFileA(az_dir);
    if (!CreateDirectoryA(az_dir, NULL)) {
        snprintf(err, err_sz, "failed to create temp azure config dir");
        return false;
    }
    snprintf(prof_path, sizeof(prof_path), "%s\\azureProfile.json", az_dir);
    FILE *fp = fopen(prof_path, "wb");
    if (!fp) {
        RemoveDirectoryA(az_dir);
        snprintf(err, err_sz, "failed to write azureProfile.json");
        return false;
    }
    /* Include UTF-8 BOM to verify BOM handling */
    const unsigned char bom[3] = { 0xEF, 0xBB, 0xBF };
    fwrite(bom, 1, 3, fp);
    fprintf(fp,
            "{\n"
            "  \"subscriptions\": [\n"
            "    {\n"
            "      \"id\": \"11111111-1111-1111-1111-111111111111\",\n"
            "      \"name\": \"dev-sub\",\n"
            "      \"tenantId\": \"aaaa-bbbb\",\n"
            "      \"user\": { \"name\": \"dev@example.com\" },\n"
            "      \"isDefault\": true\n"
            "    },\n"
            "    {\n"
            "      \"id\": \"22222222-2222-2222-2222-222222222222\",\n"
            "      \"name\": \"prod-sub\",\n"
            "      \"tenantId\": \"aaaa-bbbb\",\n"
            "      \"user\": { \"name\": \"ops@example.com\" },\n"
            "      \"isDefault\": false\n"
            "    }\n"
            "  ]\n"
            "}\n");
    fclose(fp);

    char prev_cfg[MAX_PATH] = {0};
    char prev_sub[128] = {0};
    DWORD had_cfg = GetEnvironmentVariableA("AZURE_CONFIG_DIR", prev_cfg, sizeof(prev_cfg));
    DWORD had_sub = GetEnvironmentVariableA("AZURE_SUBSCRIPTION_ID", prev_sub, sizeof(prev_sub));

    SetEnvironmentVariableA("AZURE_CONFIG_DIR", az_dir);
    SetEnvironmentVariableA("AZURE_SUBSCRIPTION_ID", NULL);

    char badge[128] = {0};
    bool ok = get_azure_badge(badge, sizeof(badge)) && strcmp(badge, "az:dev-sub") == 0;
    if (ok) {
        char out[512] = {0};
        int rc = 0;
        if (!run_line_capture(shell, "azsub", out, sizeof(out), &rc) || rc != 0 ||
            !strstr(out, "dev-sub") || !strstr(out, "prod-sub")) {
            snprintf(err, err_sz, "azsub list failed: rc=%d out='%s'", rc, out);
            ok = false;
        } else if (!run_line_capture(shell, "azsub prod-sub", out, sizeof(out), &rc) || rc != 0) {
            snprintf(err, err_sz, "azsub switch failed: rc=%d", rc);
            ok = false;
        } else {
            SetEnvironmentVariableA("AZURE_SUBSCRIPTION_ID", NULL);
            if (!get_azure_badge(badge, sizeof(badge)) || strcmp(badge, "az:prod-sub") != 0) {
                snprintf(err, err_sz, "switched badge expected az:prod-sub, got '%s'", badge);
                ok = false;
            }
        }
    } else {
        snprintf(err, err_sz, "initial badge expected az:dev-sub, got '%s'", badge);
    }

    if (ok) {
        bool found_az = false;
        for (int i = 0; i < shell->compdef_count; i++) {
            if (_stricmp(shell->compdefs[i].cmd, "az") == 0) {
                found_az = true;
                break;
            }
        }
        if (!found_az) {
            snprintf(err, err_sz, "az default compdef was not registered");
            ok = false;
        }
    }

    SetEnvironmentVariableA("AZURE_CONFIG_DIR", had_cfg ? prev_cfg : NULL);
    SetEnvironmentVariableA("AZURE_SUBSCRIPTION_ID", had_sub ? prev_sub : NULL);
    DeleteFileA(prof_path);
    RemoveDirectoryA(az_dir);
    return ok;
}

static bool test_omz_theme_zparseopts_datetime_and_procsub(Shell *shell, char *err, size_t err_sz) {
    /* 1. OMZ prompt escapes (%F{...}, %B/%b, %(?.t.f), prompt_subst) */
    char prev_prompt[256] = {0};
    DWORD had_prompt = GetEnvironmentVariableA("PROMPT", prev_prompt, sizeof(prev_prompt));
    bool prev_subst = shell->opt_prompt_subst;

    SetEnvironmentVariableA("PROMPT", "%B%F{green}%(?.OK.ERR)%f%b");
    shell->last_exit_code = 0;
    char pbuf[512] = {0};
    shell_format_prompt(shell, pbuf, sizeof(pbuf));
    if (!strstr(pbuf, "\x1b[1m") || !strstr(pbuf, "\x1b[32m") || !strstr(pbuf, "OK") || !strstr(pbuf, "\x1b[22m")) {
        SetEnvironmentVariableA("PROMPT", had_prompt ? prev_prompt : NULL);
        snprintf(err, err_sz, "OMZ prompt escapes failed: '%s'", pbuf);
        return false;
    }

    shell->opt_prompt_subst = true;
    SetEnvironmentVariableA("PROMPT", "$(echo psub-ok)");
    shell_format_prompt(shell, pbuf, sizeof(pbuf));
    shell->opt_prompt_subst = prev_subst;
    SetEnvironmentVariableA("PROMPT", had_prompt ? prev_prompt : NULL);
    if (!strstr(pbuf, "psub-ok")) {
        snprintf(err, err_sz, "prompt_subst failed: '%s'", pbuf);
        return false;
    }

    /* 2. zparseopts -D -A opts */
    char out[256] = {0};
    int rc = 0;
    if (!run_line_capture(shell,
                          "fn_zp() { local -A opts; zparseopts -D -A opts h o:; echo \"$opts[-o]|$1\"; }; "
                          "fn_zp -o val1 pos1",
                          out, sizeof(out), &rc) ||
        rc != 0 || strstr(out, "val1|pos1") == NULL) {
        snprintf(err, err_sz, "zparseopts failed: rc=%d out='%s'", rc, out);
        return false;
    }

    /* 3. zsh/datetime: strftime & $EPOCHREALTIME */
    if (!run_line_capture(shell,
                          "zmodload zsh/datetime && strftime -s _yr '%Y' 1700000000 && echo \"$_yr|$EPOCHREALTIME\"",
                          out, sizeof(out), &rc) ||
        rc != 0 || strncmp(out, "2023|", 5) != 0) {
        snprintf(err, err_sz, "zsh/datetime failed: rc=%d out='%s'", rc, out);
        return false;
    }

    /* 4. Output process substitution >(cmd) */
    char tdir[MAX_PATH], pout[MAX_PATH];
    if (GetTempPathA(sizeof(tdir), tdir) > 0 && GetTempFileNameA(tdir, "nzo", 0, pout) > 0) {
        char cmd[512];
        snprintf(cmd, sizeof(cmd), "echo procsub-out > >(cat > \"%s\")", pout);
        rc = shell->vptr->execute_line(shell, cmd);
        FILE *pf = fopen(pout, "rb");
        char fbuf[128] = {0};
        if (pf) {
            size_t rd = fread(fbuf, 1, sizeof(fbuf) - 1, pf);
            fbuf[rd] = '\0';
            fclose(pf);
        }
        DeleteFileA(pout);
        if (rc != 0 || strstr(fbuf, "procsub-out") == NULL) {
            snprintf(err, err_sz, ">(cmd) process substitution failed: rc=%d out='%s'", rc, fbuf);
            return false;
        }
    }
    return true;
}

static bool test_omz_compsys_state_and_exotic_flags(Shell *shell, char *err, size_t err_sz) {
    /* 1. Cursor-aware _arguments state transition (returns 300) & exclusion prefix */
    shell->vptr->execute_line(shell, "words=(mycmd sub)");
    SetEnvironmentVariableA("CURRENT", "2");
    zsh_compadd_clear(shell);
    int rc = shell->vptr->execute_line(shell, "_arguments -C '(-b)-a[alpha]' '1:cmd:->subcmd'");
    char st_buf[64] = {0};
    GetEnvironmentVariableA("state", st_buf, sizeof(st_buf));
    if (rc != 300 || strcmp(st_buf, "subcmd") != 0 || shell->compadd_count < 1 ||
        strcmp(shell->compadd_items[0].word, "-a") != 0) {
        snprintf(err, err_sz, "_arguments state machine failed: rc=%d state='%s' cnt=%d",
                 rc, st_buf, shell->compadd_count);
        return false;
    }

    /* 2. _describe with escaped colon */
    zsh_compadd_clear(shell);
    shell->vptr->execute_line(shell, "darr=('foo\\:bar:mydesc')");
    rc = shell->vptr->execute_line(shell, "_describe -t cmds 'commands' darr");
    if (rc != 0 || shell->compadd_count != 1 || strcmp(shell->compadd_items[0].word, "foo:bar") != 0 ||
        !shell->compadd_items[0].desc || strcmp(shell->compadd_items[0].desc, "mydesc") != 0) {
        snprintf(err, err_sz, "_describe escaped colon failed: rc=%d cnt=%d", rc, shell->compadd_count);
        return false;
    }
    zsh_compadd_clear(shell);

    /* 3. Exotic parameter flags: (M)#, (s:, :), (j:--:), (O), (u), setopt compat */
    SetEnvironmentVariableA("PVAL", "prefix_rest");
    SetEnvironmentVariableA("CSV", "a, b, c");
    SetEnvironmentVariableA("WORDS", "b a b c");
    char out[256] = {0};
    shell_expand_variables(shell, "${(M)PVAL#pre*_}|${(s:, :)CSV}|${(j:--:)${(O)${(u)WORDS}}}", out, sizeof(out));
    if (strcmp(out, "prefix_|a b c|c--b--a") != 0) {
        snprintf(err, err_sz, "exotic parameter flags mismatch: '%s'", out);
        return false;
    }
    rc = shell->vptr->execute_line(shell, "setopt glob_dots null_glob sh_word_split");
    if (rc != 0) {
        snprintf(err, err_sz, "setopt OMZ compat failed: rc=%d", rc);
        return false;
    }

    /* 4. compstate[unambiguous]/[exact], legacy compctl, and niche zmodload modules */
    zsh_compadd_clear(shell);
    SetEnvironmentVariableA("PREFIX", "alpha");
    shell->vptr->execute_line(shell, "compadd alpha alphabeta");
    const char *unamb = shell_assoc_get(shell, "compstate", "unambiguous");
    const char *exact = shell_assoc_get(shell, "compstate", "exact");
    if (!unamb || strcmp(unamb, "alpha") != 0 || !exact || strcmp(exact, "accept") != 0) {
        snprintf(err, err_sz, "compstate unambiguous/exact failed: unamb='%s' exact='%s'",
                 unamb ? unamb : "(null)", exact ? exact : "(null)");
        return false;
    }
    zsh_compadd_clear(shell);

    shell->vptr->execute_line(shell, "ctlarr=(start stop); compctl -k ctlarr myctl");
    bool found_ctl = false;
    for (int i = 0; i < shell->compdef_count; i++) {
        if (strcmp(shell->compdefs[i].cmd, "myctl") == 0 &&
            strcmp(shell->compdefs[i].words, "start stop") == 0) {
            found_ctl = true;
            break;
        }
    }
    if (!found_ctl) {
        snprintf(err, err_sz, "compctl -k failed to register myctl");
        return false;
    }

    if (shell->vptr->execute_line(shell, "zmodload zsh/system") != 0 ||
        shell->vptr->execute_line(shell, "zmodload -e zsh/computil") != 0 ||
        shell->vptr->execute_line(shell, "zmodload -e zsh/nonexistent_mod") == 0) {
        snprintf(err, err_sz, "zmodload virtual/query failed");
        return false;
    }
    const char *spid = shell_assoc_get(shell, "sysparams", "pid");
    if (!spid || !*spid) {
        snprintf(err, err_sz, "zsh/system sysparams[pid] missing");
        return false;
    }
    return true;
}

static bool test_omz_zle_compsys_v2(Shell *shell, char *err, size_t err_sz) {
    char out[1024] = {0};
    int rc = 0;

    /* 1. Compsys -> ZLE Tab wiring & _arguments exclusion */
    if (!run_line_capture(shell, "_mycmp() { _arguments '(-a)-a[alpha]' '(-a)-b[beta]' '-c[gamma]'; }\ncompdef _mycmp mycmd", out, sizeof(out), &rc) || rc != 0) {
        snprintf(err, err_sz, "compdef setup failed");
        return false;
    }
    int c1 = zsh_compsys_complete(shell, "mycmd ", 6, "");
    if (c1 < 3) {
        snprintf(err, err_sz, "expected >=3 compsys candidates, got %d", c1);
        return false;
    }
    int c2 = zsh_compsys_complete(shell, "mycmd -a ", 9, "");
    bool has_b = false, has_c = false;
    for (int i = 0; i < shell->compadd_count; i++) {
        if (shell->compadd_items[i].word && strcmp(shell->compadd_items[i].word, "-b") == 0) has_b = true;
        if (shell->compadd_items[i].word && strcmp(shell->compadd_items[i].word, "-c") == 0) has_c = true;
    }
    if (c2 < 1 || has_b || !has_c) {
        snprintf(err, err_sz, "expected -c kept and -b excluded when -a present (c2=%d, has_b=%d, has_c=%d)", c2, (int)has_b, (int)has_c);
        return false;
    }

    /* 2. Builtin zle widget dispatch + POSTDISPLAY + LBUFFER/RBUFFER sync */
    if (!run_line_capture(shell, "_myw() { zle end-of-line; zle -M hint_ok; }\nzle -N myw _myw", out, sizeof(out), &rc) || rc != 0) {
        snprintf(err, err_sz, "zle widget setup failed");
        return false;
    }
    char zbuf[128] = "hello";
    int zcur = 1;
    int zlen = 5;
    if (!zsh_zle_invoke_widget(shell, "myw", zbuf, &zcur, &zlen, sizeof(zbuf)) || zcur != 5) {
        snprintf(err, err_sz, "zle end-of-line did not move cursor to 5 (got %d)", zcur);
        return false;
    }
    char pd[64] = {0};
    if (GetEnvironmentVariableA("POSTDISPLAY", pd, sizeof(pd)) == 0 || strcmp(pd, "hint_ok") != 0) {
        snprintf(err, err_sz, "POSTDISPLAY mismatch: '%s'", pd);
        return false;
    }
    SetEnvironmentVariableA("POSTDISPLAY", NULL);

    /* 3. Array filtering (:#, :|, :*), (I:2:), (#i), and ^pat */
    if (!run_line_capture(shell,
            "a=(foo.c bar.tmp baz.c); b=(bar.tmp); "
            "echo \"${a:#*.tmp}|${(M)a:#*.c}|${a:|b}|${a:*b}\"",
            out, sizeof(out), &rc) || rc != 0 ||
        strstr(out, "foo.c baz.c|foo.c baz.c|foo.c baz.c|bar.tmp") == NULL) {
        snprintf(err, err_sz, "array filter expansion failed: '%s'", out);
        return false;
    }
    if (!run_line_capture(shell,
            "s=x1x2x3; echo \"${(I:2:)s/x/Y}\"; "
            "if [[ FooBar == (#i)foo* ]] && [[ abc.txt == ^*.log ]]; then echo GLOB_OK; fi",
            out, sizeof(out), &rc) || rc != 0 ||
        strstr(out, "x1Y2x3") == NULL || strstr(out, "GLOB_OK") == NULL) {
        snprintf(err, err_sz, "(I:2:) / (#i) / ^pat failed: '%s'", out);
        return false;
    }
    return true;
}

static bool test_strbuf_and_long_paths(Shell *shell, char *err, size_t err_sz) {
    (void)shell;
    StrBuf sb;
    strbuf_init(&sb, 16);
    for (int i = 0; i < 600; i++) {
        if (!strbuf_append(&sb, "0123456789abcdef0123456789abcdef")) {
            strbuf_free(&sb);
            snprintf(err, err_sz, "strbuf_append failed at i=%d", i);
            return false;
        }
    }
    if (sb.oom || sb.len != 19200 || strlen(sb.data) != 19200) {
        size_t got = sb.len;
        strbuf_free(&sb);
        snprintf(err, err_sz, "StrBuf growth mismatch: len=%zu", got);
        return false;
    }
    strbuf_free(&sb);

    char long_in[320];
    strcpy(long_in, "/c/");
    for (int i = 0; i < 29; i++) strcat(long_in, "subdir123/");
    wchar_t wide_out[512] = {0};
    if (!path_to_win32_long_w(long_in, wide_out, 512) || wcsncmp(wide_out, L"\\\\?\\C:\\", 7) != 0) {
        snprintf(err, err_sz, "path_to_win32_long_w did not produce \\\\?\\C:\\ prefix");
        return false;
    }
    return true;
}

static bool test_adaptive_light_dark_prompt(Shell *shell, char *err, size_t err_sz) {
    char saved_theme[64] = {0};
    bool has_saved = false;
    const char *cur_theme = getenv("NTZSH_THEME");
    if (cur_theme && cur_theme[0]) {
        snprintf(saved_theme, sizeof(saved_theme), "%s", cur_theme);
        has_saved = true;
    }
    bool prev_light = shell->prompt_light_bg;

    _putenv_s("NTZSH_THEME", "light");
    if (!shell_detect_light_background()) {
        _putenv_s("NTZSH_THEME", has_saved ? saved_theme : "");
        shell->prompt_light_bg = prev_light;
        shell_apply_adaptive_palette(shell, true);
        snprintf(err, err_sz, "NTZSH_THEME=light did not select light mode");
        return false;
    }
    shell->prompt_light_bg = true;
    shell_apply_adaptive_palette(shell, true);

    char prompt_buf[512] = {0};
    shell_format_prompt_str(shell, "%n", prompt_buf, sizeof(prompt_buf));
    if (strstr(prompt_buf, "\x1b[38;2;24;90;180m") == NULL) {
        _putenv_s("NTZSH_THEME", has_saved ? saved_theme : "");
        shell->prompt_light_bg = prev_light;
        shell_apply_adaptive_palette(shell, true);
        snprintf(err, err_sz, "light prompt palette missing expected user RGB: '%s'", prompt_buf);
        return false;
    }

    _putenv_s("NTZSH_THEME", "dark");
    if (shell_detect_light_background()) {
        _putenv_s("NTZSH_THEME", has_saved ? saved_theme : "");
        shell->prompt_light_bg = prev_light;
        shell_apply_adaptive_palette(shell, true);
        snprintf(err, err_sz, "NTZSH_THEME=dark did not select dark mode");
        return false;
    }
    shell->prompt_light_bg = false;
    shell_apply_adaptive_palette(shell, true);
    memset(prompt_buf, 0, sizeof(prompt_buf));
    shell_format_prompt_str(shell, "%n", prompt_buf, sizeof(prompt_buf));
    if (strstr(prompt_buf, "\x1b[38;2;24;90;180m") != NULL) {
        _putenv_s("NTZSH_THEME", has_saved ? saved_theme : "");
        shell->prompt_light_bg = prev_light;
        shell_apply_adaptive_palette(shell, true);
        snprintf(err, err_sz, "dark prompt palette still emitted light user RGB: '%s'", prompt_buf);
        return false;
    }

    _putenv_s("NTZSH_THEME", has_saved ? saved_theme : "");
    shell->prompt_light_bg = prev_light;
    shell_apply_adaptive_palette(shell, true);
    return true;
}

static bool test_posix_compliance_fixes(Shell *shell, char *err, size_t err_sz) {
    char out[512];
    int rc = -1;
    bool ok;

    /* 1. Builtins: :, set --, shift, "$@", command, type in posix mode */
    ok = run_line_capture(shell,
                          "emulate -L sh; : ignored; "
                          "set -- 'a b' c d; shift; "
                          "for x in \"$@\"; do printf '[%s]' \"$x\"; done; "
                          "command echo ' ok'",
                          out, sizeof(out), &rc);
    if (!ok || rc != 0 || strcmp(out, "[c][d] ok\n") != 0) {
        snprintf(err, err_sz, "POSIX builtins/: /set --/shift/\"$@\" failed (rc=%d, out='%s')", rc, out);
        return false;
    }

    /* 2. Quoting, backticks, $(...) newline & subshell isolation, uncolonized ${var-word}, IFS */
    ok = run_line_capture(shell,
                          "emulate -L sh; X=42; ISO=orig; EMPTY=''; IFS=:; VAL='p:q r'; "
                          "A=\"it's $X\"; B=`echo bt`; C=$(ISO=mut; printf '1\\n2'); "
                          "printf '%s|%s|%s|%s|%s|%s' \"$A\" \"$B\" \"$C\" \"$ISO\" \"${EMPTY-fb}\" \"${EMPTY:-fb}\"",
                          out, sizeof(out), &rc);
    if (!ok || rc != 0 || (strcmp(out, "it's 42|bt|1\n2|orig||fb") != 0 && strcmp(out, "it's 42|bt|1\r\n2|orig||fb") != 0)) {
        snprintf(err, err_sz, "POSIX expand/quoting/subshell failed (rc=%d, out='%s')", rc, out);
        return false;
    }

    /* 3. IFS word splitting, unexported var isolation & ! negation */
    ok = run_line_capture(shell,
                          "emulate -L sh; IFS=:; S='one:two three'; "
                          "for w in $S; do printf '<%s>' \"$w\"; done; "
                          "if ! false; then printf '|neg'; fi",
                          out, sizeof(out), &rc);
    if (!ok || rc != 0 || strcmp(out, "<one><two three>|neg") != 0) {
        snprintf(err, err_sz, "POSIX IFS/negation failed (rc=%d, out='%s')", rc, out);
        return false;
    }

    /* 4. Readonly enforcement & umask */
    ok = run_line_capture(shell,
                          "readonly RO_TEST=locked; "
                          "RO_TEST=changed 2>/dev/null; printf '%d|%s' $? \"$RO_TEST\"; "
                          "umask 027; umask; umask 022",
                          out, sizeof(out), &rc);
    if (!ok || strcmp(out, "1|locked0027\n") != 0) {
        snprintf(err, err_sz, "POSIX readonly/umask failed (rc=%d, out='%s')", rc, out);
        return false;
    }

    /* 5. Custom fd redirection (3>file, >&3) and noclobber (>|) */
    char tdir[MAX_PATH], tfile[MAX_PATH];
    if (!GetTempPathA(sizeof(tdir), tdir) || !GetTempFileNameA(tdir, "nzx", 0, tfile)) {
        snprintf(err, err_sz, "GetTempFileNameA failed");
        return false;
    }
    char cmd[1024];
    snprintf(cmd, sizeof(cmd),
             "set -C; echo first >| \"%s\"; echo second > \"%s\" 2>/dev/null; "
             "printf 'nc=%%d|' $?; "
             "echo fd3 3>| \"%s\" >&3 3>&-; cat \"%s\"",
             tfile, tfile, tfile, tfile);
    ok = run_line_capture(shell, cmd, out, sizeof(out), &rc);
    shell->opt_noclobber = false;
    DeleteFileA(tfile);
    if (!ok || strcmp(out, "nc=1|fd3\n") != 0) {
        snprintf(err, err_sz, "POSIX fd3/noclobber failed (rc=%d, out='%s')", rc, out);
        return false;
    }

    /* 6. trap USR1 + kill -USR1 $$, newgrp, ~user tilde, fc -l/-s, and ${var:?msg} abort */
    ok = run_line_capture(shell,
                          "trap 'printf got_usr1' USR1; kill -USR1 $$; trap - USR1; "
                          "newgrp -l; printf '|ng=%d' $?; "
                          "LC_ALL=C; export LC_ALL; "
                          "printf '|%s' \"$(${UNSET_X:?boom} 2>/dev/null; echo after)\"",
                          out, sizeof(out), &rc);
    if (!ok || strcmp(out, "got_usr1|ng=0|") != 0) {
        snprintf(err, err_sz, "POSIX trap/newgrp/?-abort failed (rc=%d, out='%s')", rc, out);
        return false;
    }

    if (shell->history_mgr) {
        shell->history_mgr->vptr->add(shell->history_mgr, "echo fc_alpha");
        ok = run_line_capture(shell, "fc -l -2; fc -s alpha=beta echo", out, sizeof(out), &rc);
        if (!ok || strstr(out, "echo fc_alpha") == NULL || strstr(out, "fc_beta") == NULL) {
            snprintf(err, err_sz, "POSIX fc -l/-s failed (rc=%d, out='%s')", rc, out);
            return false;
        }
    }

    /* 7. Automatic ERR trap, subshell EXIT trap isolation, 126 on directory exec */
    ok = run_line_capture(shell,
                          "emulate -L sh; "
                          "trap 'printf \"err_hit|\"' ERR; false; ! false; trap - ERR; "
                          "trap 'printf parent_exit' EXIT; (trap 'printf sub_exit' EXIT; :); "
                          "trap - EXIT; "
                          "./src 2>/dev/null; printf '|d=%d' $?",
                          out, sizeof(out), &rc);
    if (!ok || strcmp(out, "err_hit|sub_exit|d=126") != 0) {
        snprintf(err, err_sz, "POSIX ERR/subshell-EXIT/126 failed (rc=%d, out='%s')", rc, out);
        return false;
    }

    /* 8. Ordered redirections (2>&1 >file), unquoted vs quoted heredoc, AST_PIPELINE pipefail */
    char tdir2[MAX_PATH], tfile2[MAX_PATH];
    if (!GetTempPathA(sizeof(tdir2), tdir2) || !GetTempFileNameA(tdir2, "nzr", 0, tfile2)) {
        snprintf(err, err_sz, "GetTempFileNameA failed");
        return false;
    }
    char cmd8[1024];
    snprintf(cmd8, sizeof(cmd8),
             "emulate -L sh\nset -o pipefail\n"
             "sh_err() { echo out_msg; echo err_msg >&2; }\n"
             "sh_err 2>&1 > \"%s\"\nprintf '|f='\ncat \"%s\"\n"
             "if true; then false; fi | true\nprintf '|pf=%%d' $?",
             tfile2, tfile2);
    ok = run_line_capture(shell, cmd8, out, sizeof(out), &rc);
    shell->opt_pipefail = false;
    DeleteFileA(tfile2);
    if (!ok || (strcmp(out, "err_msg\n|f=out_msg\n|pf=1") != 0 && strcmp(out, "err_msg\r\n|f=out_msg\r\n|pf=1") != 0)) {
        snprintf(err, err_sz, "POSIX ordered-redir/pipefail failed (rc=%d, out='%s')", rc, out);
        return false;
    }

    const char *hd_script =
        "HDV=expanded\n"
        "cat << EOF\n"
        "$HDV\n"
        "EOF\n"
        "cat << 'EOF'\n"
        "$HDV\n"
        "EOF\n";
    ok = run_line_capture(shell, hd_script, out, sizeof(out), &rc);
    if (!ok || rc != 0 || (strcmp(out, "expanded\n$HDV\n") != 0 && strcmp(out, "expanded\r\n$HDV\r\n") != 0)) {
        snprintf(err, err_sz, "POSIX heredoc expand failed (rc=%d, out='%s')", rc, out);
        return false;
    }

    /* 9. POSIX Core Utilities: cp, mv, rm, date, expr, pathchk, getconf, dd */
    char udir[MAX_PATH], uf1[MAX_PATH], uf2[MAX_PATH], uf3[MAX_PATH];
    if (!GetTempPathA(sizeof(udir), udir) || !GetTempFileNameA(udir, "nzu", 0, uf1)) {
        snprintf(err, err_sz, "GetTempFileNameA failed");
        return false;
    }
    snprintf(uf2, sizeof(uf2), "%s.cp", uf1);
    snprintf(uf3, sizeof(uf3), "%s.mv", uf1);
    char cmd9[2048];
    snprintf(cmd9, sizeof(cmd9),
             "echo hello_u > \"%s\"; cp \"%s\" \"%s\"; mv \"%s\" \"%s\"; cat \"%s\"; rm -f \"%s\" \"%s\"; "
             "expr 6 '*' 7; expr 'abcdef' : 'ab\\(cd\\)'; "
             "date -u +%%Y >/dev/null && getconf _POSIX_VERSION; "
             "pathchk -p /good/path_1; printf 'pc=%%d' $?",
             uf1, uf1, uf2, uf2, uf3, uf3, uf1, uf3);
    ok = run_line_capture(shell, cmd9, out, sizeof(out), &rc);
    DeleteFileA(uf1); DeleteFileA(uf2); DeleteFileA(uf3);
    if (!ok || rc != 0 || strstr(out, "hello_u") == NULL || strstr(out, "42") == NULL ||
        strstr(out, "cd") == NULL || strstr(out, "200809") == NULL || strstr(out, "pc=0") == NULL) {
        snprintf(err, err_sz, "POSIX core utilities failed (rc=%d, out='%s')", rc, out);
        return false;
    }

    return true;
}

static bool test_doas_cli_and_fail_closed(Shell *shell, char *err, size_t err_sz) {
    char out[1024] = {0};
    int rc = -1;

    char *wargv[] = { "which", "doas", NULL };
    if (!run_cmd_capture(cmd_which, shell, 2, wargv, out, sizeof(out), &rc) ||
        rc != 0 || strstr(out, "doas") == NULL) {
        snprintf(err, err_sz, "which doas failed: '%s'", out);
        return false;
    }

    char *hargv[] = { "doas", "--help", NULL };
    if (!run_cmd_capture(cmd_doas, shell, 2, hargv, out, sizeof(out), &rc) ||
        rc != 0 || strstr(out, "usage: doas") == NULL) {
        snprintf(err, err_sz, "doas --help failed (rc=%d): '%s'", rc, out);
        return false;
    }

    char *eargv[] = { "doas", NULL };
    if (!run_cmd_capture(cmd_doas, shell, 1, eargv, out, sizeof(out), &rc) || rc == 0) {
        snprintf(err, err_sz, "doas with no args should fail closed");
        return false;
    }

    char *uargv[] = { "doas", "-u", NULL };
    if (!run_cmd_capture(cmd_doas, shell, 2, uargv, out, sizeof(out), &rc) || rc == 0) {
        snprintf(err, err_sz, "doas -u without username should fail closed");
        return false;
    }

    char *badargv[] = { "doas", "-Z", "true", NULL };
    if (!run_cmd_capture(cmd_doas, shell, 3, badargv, out, sizeof(out), &rc) || rc == 0) {
        snprintf(err, err_sz, "doas -Z should fail closed");
        return false;
    }

    if (doas_run_worker("") == 0) {
        snprintf(err, err_sz, "doas_run_worker with empty pipe prefix should fail closed");
        return false;
    }

    if (doas_ipc_self_test() != 0) {
        snprintf(err, err_sz, "doas_ipc_self_test failed IPC worker roundtrip");
        return false;
    }

    return true;
}

/* ========================================================================= */
/*                          3. SUITE DEFINITION                              */
/* ========================================================================= */

static const TestCase g_tests[] = {
    /* Math & Expressions */
    { "Arithmetic & Math Engine", "Operator precedence & arithmetic", test_math_arithmetic },
    { "Arithmetic & Math Engine", "Bitwise operations & bit shifts", test_math_bitwise },
    { "Arithmetic & Math Engine", "Math functions (sqrt, abs, ternary)", test_math_functions },
    { "Arithmetic & Math Engine", "Logical operators short-circuit RHS evaluation", test_math_short_circuit },

    /* Path & Filesystem */
    { "Path & Filesystem Abstractions", "Path normalization & UNIX/Win32 conversion", test_path_conversions },

    /* Regular Expressions */
    { "POSIX Regular Expressions", "Extended regex compilation & execution", test_bsd_regex },
    { "POSIX Regular Expressions", "Case-insensitive regex matching (REG_ICASE)", test_bsd_regex_case },
    { "POSIX Regular Expressions", "Reject trailing ERE syntax", test_bsd_regex_rejects_trailing_syntax },

    /* Cryptographic Hashes */
    { "Cryptographic Digests & Hashes", "MD5 cryptographic digest calculation", test_crypto_md5 },
    { "Cryptographic Digests & Hashes", "SHA256 cryptographic digest calculation", test_crypto_sha256 },
    { "Cryptographic Digests & Hashes", "POSIX CRC32 / cksum computation", test_crypto_cksum },

    /* JSON Processing */
    { "JSON Processing (jq)", "Object field key extraction (.key)", test_jq_object },
    { "JSON Processing (jq)", "Array element lookup (.[i])", test_jq_array },
    { "JSON Processing (jq)", "Nested structure traversal (.a.b)", test_jq_nested },
    { "JSON Processing (jq)", "Unicode escapes and object key emission", test_jq_unicode_and_escaped_keys },

    /* BSD Text & Stream Processing */
    { "BSD Stream & Text Utilities", "grep regex filtering & inverted match (-v)", test_grep },
    { "BSD Stream & Text Utilities", "sed pattern replacement (s/old/new/)", test_sed },
    { "BSD Stream & Text Utilities", "sed preserves an unterminated final line", test_sed_preserves_final_newline },
    { "BSD Stream & Text Utilities", "awk column selection & formatting", test_awk },
    { "BSD Stream & Text Utilities", "cut delimiter field slicing (-d, -f)", test_cut },
    { "BSD Stream & Text Utilities", "tr character set translation", test_tr },
    { "BSD Stream & Text Utilities", "sort & uniq deduplication (-u)", test_sort_uniq },
    { "BSD Stream & Text Utilities", "hexdump canonical byte dump (-C)", test_hexdump },
    { "BSD Stream & Text Utilities", "base64 encoding / decoding filter", test_base64 },

    /* Process & System Monitoring */
    { "Process & Resource Monitoring", "ps process snapshot enumeration", test_ps },
    { "Process & Resource Monitoring", "free physical and swap memory metrics", test_free },
    { "Process & Resource Monitoring", "uptime system time and load average", test_uptime },
    { "Process & Resource Monitoring", "vmstat paging and processor statistics", test_vmstat },
    { "Process & Resource Monitoring", "top batch execution & header parsing (-b -n 1)", test_top_utility },

    /* Security */
    { "Security Invariants", "signify signing and verification fail closed", test_signify_fails_closed },
    { "Security Invariants", "Shell metacharacters remain argument data", test_shell_argument_quoting },
    { "Security Invariants", "Quoted compound syntax remains literal", test_quoted_compound_text_stays_literal },
    { "Security Invariants", "Large here-documents use nonblocking storage", test_large_heredoc_redirection },

    /* Shell State & Environment */
    { "Shell State, Environment & Syntax", "Environment variable export & unset", test_shell_variables },
    { "Shell State, Environment & Syntax", "Arithmetic expansion ($(( ... )))", test_shell_arith_expansion },
    { "Shell State, Environment & Syntax", "Alias creation and resolution", test_shell_alias },
    { "Shell State, Environment & Syntax", "Signal table enumeration (kill -l)", test_kill_l },
    { "Shell State, Environment & Syntax", "uname system platform identification", test_uname },
    { "Shell State, Environment & Syntax", "which / whereis builtin resolution", test_which },
    { "Shell State, Environment & Syntax", "uuidgen RFC 4122 GUID generation", test_uuidgen },
    { "Shell State, Environment & Syntax", "Shell command execution pipeline", test_pipeline_execution },
    { "Shell State, Environment & Syntax", "Batch CALL propagates label arguments", test_batch_call_arguments },
    { "Shell State, Environment & Syntax", "AST argv quoting and argument boundaries", test_ast_argv_boundaries },
    { "Shell State, Environment & Syntax", "Function-local scope and recursion refusal", test_function_scope_restore },
    { "Shell State, Environment & Syntax", "CRT redirections roll back after setup failure", test_redir_rollback },
    { "Cryptographic Digests & Hashes", "signify Ed25519 keygen, sign, verify & tamper", test_signify_ed25519_roundtrip },
    { "Shell State, Environment & Syntax", "AST elif and nested if/fi blocks", test_ast_elif_and_nested_if },
    { "Shell State, Environment & Syntax", "Batch IF (...) block GOTO unwinding", test_batch_if_block_and_goto },
    { "Shell State, Environment & Syntax", "Associative arrays and Zsh (U)/(L) flags", test_assoc_arrays_and_zsh_flags },
    { "Shell State, Environment & Syntax", "Namerefs, virtual zmodload & glob *(N)", test_nameref_zmodload_and_globs },
    { "Shell State, Environment & Syntax", "Batch caret continuation & FOR /F tokens", test_batch_caret_and_for_tokens },
    { "Shell State, Environment & Syntax", "OMZ 1-based arrays, (j) flag & [[ =~ ]]", test_omz_arrays_and_param_flags },
    { "Shell State, Environment & Syntax", "OMZ fpath/autoload -Uz & always blocks", test_omz_fpath_autoload_and_always },
    { "Shell State, Environment & Syntax", "OMZ zstyle, compadd & zle -N widgets", test_omz_zstyle_compadd_zle_and_hooks },
    { "Shell State, Environment & Syntax", "OMZ emulate -L, print, /dev/null & short-for", test_omz_emulate_print_shortfor_devnull },
    { "Shell State, Environment & Syntax", "OMZ nested $(), printf -v, zstat & /dev/tty", test_omz_cmdsub_printf_zstat_compaudit },
    { "Shell State, Environment & Syntax", "OMZ $(<file), ${(e)var}, coproc & zpty", test_omz_slurp_eval_coproc_zpty },
    { "Shell State, Environment & Syntax", "AST recursive-descent nesting & quoted keywords", test_ast_recursive_descent_nesting_and_quoting },
    { "Shell State, Environment & Syntax", "OMZ compound redir/pipe, (Q)/(kv) & zsh/parameter", test_omz_compound_redir_pipe_flags_and_params },
    { "Shell State, Environment & Syntax", "Compsys compset/_tags/_wanted & OMZ bootstrap", test_compsys_compset_and_omz_bootstrap },
    { "Shell State, Environment & Syntax", "Nested heredoc, [(i)/(r)], /proc & ssh-agent", test_nested_heredoc_subscript_params_and_win_posix_emu },
    { "Shell State, Environment & Syntax", "Zsh nested ${${}}/(on) & Bash ^^/!var/shopt/mapfile", test_zsh_bash_gap_fixes },
    { "Shell State, Environment & Syntax", "POSIX shebang, /dev/*, <(cmd), test -x & UAX #29", test_posix_compat_enhancements },
    { "Shell State, Environment & Syntax", "Azure prompt badge, azsub switcher & az compdef", test_azure_integration },
    { "Shell State, Environment & Syntax", "OMZ %F/%B/%(?) escapes, zparseopts, strftime & >()", test_omz_theme_zparseopts_datetime_and_procsub },
    { "Shell State, Environment & Syntax", "Compsys state machine & exotic parameter flags", test_omz_compsys_state_and_exotic_flags },
    { "Shell State, Environment & Syntax", "Compsys->ZLE Tab, builtin zle & array/glob v2", test_omz_zle_compsys_v2 },
    { "Shell State, Environment & Syntax", "Growable StrBuf & Win32 \\\\?\\ long-path support", test_strbuf_and_long_paths },
    { "Shell State, Environment & Syntax", "Adaptive light/dark prompt theme & palette", test_adaptive_light_dark_prompt },
    { "Shell State, Environment & Syntax", "POSIX builtins, expansions, IFS, redir & ! negation", test_posix_compliance_fixes },
    { "Security Invariants", "doas builtin resolution, CLI & fail-closed checks", test_doas_cli_and_fail_closed },

    { NULL, NULL, NULL }
};

/* ========================================================================= */
/*                          4. TEST RUNNER ENTRY                             */
/* ========================================================================= */

int run_self_tests(Shell *shell) {
    printf("\x1b[1;37m======================================================================\x1b[0m\n");
    printf("  \x1b[1;36mntzsh %s Internal Regression & Self-Test Suite\x1b[0m\n", NTZSH_VERSION);
    printf("  Architecture: x86_64 | Windows Subsystem | Zero-Dependency Runtime\n");
    printf("\x1b[1;37m======================================================================\x1b[0m\n\n");
    fflush(stdout);

    LARGE_INTEGER freq, total_start, total_end;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&total_start);

    const char *last_category = NULL;
    int passed = 0;
    int failed = 0;
    int total = 0;

    for (int i = 0; g_tests[i].name != NULL; i++) {
        const TestCase *tc = &g_tests[i];
        total++;

        if (last_category == NULL || strcmp(last_category, tc->category) != 0) {
            if (last_category != NULL) printf("\n");
            printf("\x1b[1;34m[%s]\x1b[0m\n", tc->category);
            last_category = tc->category;
        }

        LARGE_INTEGER t_start, t_end;
        QueryPerformanceCounter(&t_start);

        char err_msg[512] = {0};
        bool ok = tc->run_fn(shell, err_msg, sizeof(err_msg));

        QueryPerformanceCounter(&t_end);
        double elapsed_ms = (double)(t_end.QuadPart - t_start.QuadPart) * 1000.0 / (double)freq.QuadPart;

        if (ok) {
            passed++;
            printf("  \x1b[1;32m[PASS]\x1b[0m %-46s \x1b[90m(%6.2f ms)\x1b[0m\n", tc->name, elapsed_ms);
        } else {
            failed++;
            printf("  \x1b[1;31m[FAIL]\x1b[0m %-46s \x1b[90m(%6.2f ms)\x1b[0m\n", tc->name, elapsed_ms);
            printf("    \x1b[31m--> Error: %s\x1b[0m\n", err_msg[0] ? err_msg : "assertion failed");
        }
        fflush(stdout);
    }

    QueryPerformanceCounter(&total_end);
    double total_sec = (double)(total_end.QuadPart - total_start.QuadPart) / (double)freq.QuadPart;

    printf("\n\x1b[1;37m======================================================================\x1b[0m\n");
    printf("  Results: \x1b[1;32m%d Passed\x1b[0m, \x1b[1;%sm%d Failed\x1b[0m, %d Total  (Time: %.3f sec)\n",
           passed, (failed > 0) ? "31" : "32", failed, total, total_sec);

    if (failed == 0) {
        printf("  \x1b[1;32mSTATUS: ALL SELF-TESTS PASSED (NO REGRESSIONS DETECTED)\x1b[0m\n");
    } else {
        printf("  \x1b[1;31mSTATUS: %d REGRESSION(S) DETECTED\x1b[0m\n", failed);
    }
    printf("\x1b[1;37m======================================================================\x1b[0m\n");
    fflush(stdout);

    return (failed == 0) ? 0 : 1;
}
