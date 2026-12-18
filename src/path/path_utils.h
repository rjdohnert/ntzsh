/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#ifndef NTZSH_PATH_UTILS_H
#define NTZSH_PATH_UTILS_H

#include <windows.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

/* Convert a path (UNIX style /c/..., c:/..., ~/, or mixed) to Win32 canonical path (C:\...) */
void path_to_win32(const char *in_path, char *out_path, size_t max_len);

/* Convert a Win32 path to UNIX style forward slash path (/c/...) */
void path_to_unix(const char *in_path, char *out_path, size_t max_len);

/* Normalize path (resolving relative . and .. components) */
void path_normalize(const char *in_path, char *out_path, size_t max_len);

/* Check if string uses forward slash */
bool path_has_unix_slash(const char *path);

/* Get config file path in %USERPROFILE% with local fallback */
void path_get_config(const char *filename, char *out_path, size_t max_len);

/* Atomically create a unique temporary file next to target_path. */
FILE *path_create_temp_file(const char *target_path, char *temp_path,
                            size_t temp_size, const char *mode);

/* Convert UTF-8 string to UTF-16 wide string (returns chars written including NUL, or 0 on error). */
int path_utf8_to_wide(const char *utf8, wchar_t *wide_out, size_t wide_cap);

/* Convert UTF-16 wide string to UTF-8 (returns bytes written including NUL, or 0 on error). */
int path_wide_to_utf8(const wchar_t *wide, char *utf8_out, size_t utf8_cap);

/* Convert UTF-8 path (UNIX or Win32) directly to wide Win32 path. */
bool path_to_win32_w(const char *in_path, wchar_t *wide_out, size_t wide_cap);

/* Convert UTF-8 path to wide Win32 path with automatic \\?\ long-path prefix when >= MAX_PATH. */
bool path_to_win32_long_w(const char *in_path, wchar_t *wide_out, size_t wide_cap);

#endif /* NTZSH_PATH_UTILS_H */
