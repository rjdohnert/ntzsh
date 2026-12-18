/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#ifndef NTZSH_REDIR_H
#define NTZSH_REDIR_H

#include <windows.h>
#include <stdbool.h>
#include <stddef.h>

#define NTZSH_MAX_PATH 260
#define NTZSH_MAX_INPUT 16384

typedef enum {
    FD_REDIR_OPEN,
    FD_REDIR_DUP,
    FD_REDIR_CLOSE
} FdRedirKind;

typedef struct FdRedir {
    int target_fd;
    FdRedirKind kind;
    int src_fd;
    bool is_read;
    bool is_write;
    bool append;
    bool clobber;
    char file[NTZSH_MAX_PATH];
} FdRedir;

typedef struct RedirInfo {
    char stdin_file[NTZSH_MAX_PATH];
    char stdout_file[NTZSH_MAX_PATH];
    char stderr_file[NTZSH_MAX_PATH];
    bool stdout_append;
    bool stderr_append;
    bool stderr_to_stdout;
    bool stdout_to_stderr;
    bool has_stdin;
    bool has_stdout;
    bool has_stderr;
    bool has_heredoc;
    bool heredoc_quoted;
    bool noclobber;
    bool clobber_stdout;
    bool has_ordered_fds;
    FdRedir extra_fds[32];
    int extra_fd_count;
    char *heredoc_content;
    size_t heredoc_len;
    size_t heredoc_cap;
} RedirInfo;

/* Dynamic pending heredoc helpers */
void redir_set_pending_heredoc(const char *content);
void redir_set_pending_heredoc_quoted(bool quoted);
bool redir_get_pending_heredoc_quoted(void);
void redir_append_pending_heredoc(const char *line, bool add_newline);
void redir_clear_pending_heredoc(void);
void redir_info_free(RedirInfo *info);

typedef struct RedirContext {
    int saved_stdin;
    int saved_stdout;
    int saved_stderr;
    int saved_extra_fds[32];
    int saved_extra_targets[32];
    int saved_extra_count;
    bool is_active;
} RedirContext;

typedef struct RedirHandles {
    HANDLE h_in;
    HANDLE h_out;
    HANDLE h_err;
    bool should_close_in;
    bool should_close_out;
    bool should_close_err;
} RedirHandles;

/* Preprocess a command line slice to ensure redirection operators have space boundaries */
void redir_preprocess(const char *in, char *out, size_t max_len);

/* Extract redirection tokens from argv, modifying argc and argv in-place */
bool redir_extract(int *argc_ptr, char **argv, RedirInfo *info);

/* Apply redirection for builtins / functions using CRT file descriptors */
bool redir_apply_crt(const RedirInfo *info, RedirContext *ctx);

/* Restore original CRT file descriptors */
void redir_restore_crt(RedirContext *ctx);

/* Setup Win32 handles for CreateProcessA */
bool redir_setup_handles(const RedirInfo *info, RedirHandles *hdls);

/* Cleanup Win32 handles after CreateProcessA */
void redir_cleanup_handles(RedirHandles *hdls);

#endif /* NTZSH_REDIR_H */
