/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "bsd_builtins.h"
#include "../core/shell.h"

#include <windows.h>
#include <shellapi.h>
#include <aclapi.h>
#include <io.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

#define DOAS_FLAG_NO_STDIN   0x01u
#define DOAS_FLAG_SHELL      0x02u
#define DOAS_FLAG_PTY        0x04u

#ifndef PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE
#define PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE 0x00020016
#endif
#ifndef ENABLE_VIRTUAL_TERMINAL_INPUT
#define ENABLE_VIRTUAL_TERMINAL_INPUT 0x0200
#endif

typedef HANDLE doas_hpcon_t;
typedef HRESULT (WINAPI *pfnCreatePseudoConsole)(COORD, HANDLE, HANDLE, DWORD, doas_hpcon_t *);
typedef void (WINAPI *pfnClosePseudoConsole)(doas_hpcon_t);

/* ========================================================================= */
/*                         HELPERS & PIPE UTILITIES                          */
/* ========================================================================= */

static bool doas_is_elevated(void) {
    HANDLE hToken = NULL;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hToken)) {
        return false;
    }
    TOKEN_ELEVATION elev;
    DWORD cb = sizeof(elev);
    BOOL ok = GetTokenInformation(hToken, TokenElevation, &elev, sizeof(elev), &cb);
    CloseHandle(hToken);
    return ok && elev.TokenIsElevated != 0;
}

static bool doas_pipe_read_sync(HANDLE hPipe, void *buf, DWORD len, DWORD *out_read) {
    OVERLAPPED ol;
    memset(&ol, 0, sizeof(ol));
    ol.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (!ol.hEvent) return false;

    DWORD nread = 0;
    BOOL ok = ReadFile(hPipe, buf, len, &nread, &ol);
    if (!ok) {
        DWORD err = GetLastError();
        if (err == ERROR_IO_PENDING) {
            ok = GetOverlappedResult(hPipe, &ol, &nread, TRUE);
        }
    }
    CloseHandle(ol.hEvent);
    if (out_read) *out_read = nread;
    return ok && nread > 0;
}

static bool doas_pipe_write_sync(HANDLE hPipe, const void *buf, DWORD len) {
    const uint8_t *p = (const uint8_t *)buf;
    DWORD remaining = len;
    while (remaining > 0) {
        OVERLAPPED ol;
        memset(&ol, 0, sizeof(ol));
        ol.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
        if (!ol.hEvent) return false;

        DWORD nwritten = 0;
        BOOL ok = WriteFile(hPipe, p, remaining, &nwritten, &ol);
        if (!ok) {
            DWORD err = GetLastError();
            if (err == ERROR_IO_PENDING) {
                ok = GetOverlappedResult(hPipe, &ol, &nwritten, TRUE);
            }
        }
        CloseHandle(ol.hEvent);
        if (!ok || nwritten == 0) return false;
        p += nwritten;
        remaining -= nwritten;
    }
    return true;
}

static bool doas_connect_pipe(HANDLE hPipe, HANDLE hWorkerProc) {
    OVERLAPPED ol;
    memset(&ol, 0, sizeof(ol));
    ol.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (!ol.hEvent) return false;

    BOOL ok = ConnectNamedPipe(hPipe, &ol);
    if (!ok) {
        DWORD err = GetLastError();
        if (err == ERROR_PIPE_CONNECTED) {
            CloseHandle(ol.hEvent);
            return true;
        }
        if (err != ERROR_IO_PENDING) {
            CloseHandle(ol.hEvent);
            return false;
        }
        HANDLE waits[2] = { ol.hEvent, hWorkerProc };
        DWORD wr = WaitForMultipleObjects(hWorkerProc ? 2 : 1, waits, FALSE, 30000);
        if (wr != WAIT_OBJECT_0) {
            CancelIoEx(hPipe, &ol);
            CloseHandle(ol.hEvent);
            return false;
        }
        DWORD dummy = 0;
        ok = GetOverlappedResult(hPipe, &ol, &dummy, FALSE);
    }
    CloseHandle(ol.hEvent);
    return ok != FALSE;
}

static HANDLE doas_create_user_pipe(const char *name, DWORD open_mode,
                                    SECURITY_ATTRIBUTES *sa) {
    return CreateNamedPipeA(
        name,
        open_mode | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
        1,
        65536,
        65536,
        0,
        sa
    );
}

/* Build a DACL granting access only to the current user SID. */
static bool doas_build_user_sa(SECURITY_ATTRIBUTES *sa, PSECURITY_DESCRIPTOR *out_sd,
                               PACL *out_acl, PSID *out_sid) {
    *out_sd = NULL;
    *out_acl = NULL;
    *out_sid = NULL;

    HANDLE hToken = NULL;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hToken)) return false;

    DWORD len = 0;
    GetTokenInformation(hToken, TokenUser, NULL, 0, &len);
    TOKEN_USER *tu = (TOKEN_USER *)malloc(len);
    if (!tu || !GetTokenInformation(hToken, TokenUser, tu, len, &len)) {
        free(tu);
        CloseHandle(hToken);
        return false;
    }
    CloseHandle(hToken);

    DWORD sid_len = GetLengthSid(tu->User.Sid);
    PSID sid_copy = malloc(sid_len);
    if (!sid_copy || !CopySid(sid_len, sid_copy, tu->User.Sid)) {
        free(sid_copy);
        free(tu);
        return false;
    }
    free(tu);

    EXPLICIT_ACCESSA ea;
    memset(&ea, 0, sizeof(ea));
    ea.grfAccessPermissions = GENERIC_ALL;
    ea.grfAccessMode = SET_ACCESS;
    ea.grfInheritance = NO_INHERITANCE;
    ea.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    ea.Trustee.TrusteeType = TRUSTEE_IS_USER;
    ea.Trustee.ptstrName = (LPSTR)sid_copy;

    PACL pacl = NULL;
    if (SetEntriesInAclA(1, &ea, NULL, &pacl) != ERROR_SUCCESS) {
        free(sid_copy);
        return false;
    }

    PSECURITY_DESCRIPTOR psd = (PSECURITY_DESCRIPTOR)LocalAlloc(LPTR, SECURITY_DESCRIPTOR_MIN_LENGTH);
    if (!psd ||
        !InitializeSecurityDescriptor(psd, SECURITY_DESCRIPTOR_REVISION) ||
        !SetSecurityDescriptorDacl(psd, TRUE, pacl, FALSE)) {
        if (psd) LocalFree(psd);
        LocalFree(pacl);
        free(sid_copy);
        return false;
    }

    sa->nLength = sizeof(*sa);
    sa->lpSecurityDescriptor = psd;
    sa->bInheritHandle = FALSE;

    *out_sd = psd;
    *out_acl = pacl;
    *out_sid = sid_copy;
    return true;
}

static void doas_free_user_sa(PSECURITY_DESCRIPTOR sd, PACL acl, PSID sid) {
    if (sd) LocalFree(sd);
    if (acl) LocalFree(acl);
    if (sid) free(sid);
}

/* ========================================================================= */
/*                           PIPE RELAY THREADS                              */
/* ========================================================================= */

typedef struct {
    HANDLE hPipe;
    int fd;
} DoasOutRelayCtx;

static DWORD WINAPI doas_out_relay_thread(LPVOID param) {
    DoasOutRelayCtx *ctx = (DoasOutRelayCtx *)param;
    char buf[8192];
    DWORD nread = 0;
    while (doas_pipe_read_sync(ctx->hPipe, buf, sizeof(buf), &nread)) {
        size_t off = 0;
        while (off < (size_t)nread) {
            int w = _write(ctx->fd, buf + off, (unsigned int)(nread - off));
            if (w <= 0) break;
            off += (size_t)w;
        }
    }
    return 0;
}

typedef struct {
    HANDLE hPipeIn;
    HANDLE hStdin;
    HANDLE hStopEvent;
    bool is_console;
} DoasInRelayCtx;

static DWORD WINAPI doas_in_relay_thread(LPVOID param) {
    DoasInRelayCtx *ctx = (DoasInRelayCtx *)param;
    char buf[4096];
    DWORD nread = 0;

    if (!ctx->is_console) {
        while (WaitForSingleObject(ctx->hStopEvent, 0) != WAIT_OBJECT_0 &&
               ReadFile(ctx->hStdin, buf, sizeof(buf), &nread, NULL) && nread > 0) {
            if (!doas_pipe_write_sync(ctx->hPipeIn, buf, nread)) break;
        }
        return 0;
    }

    for (;;) {
        HANDLE waits[2] = { ctx->hStopEvent, ctx->hStdin };
        DWORD wr = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
        if (wr != WAIT_OBJECT_0 + 1) break;

        DWORD cm = 0;
        if (!GetConsoleMode(ctx->hStdin, &cm)) break;

        if (cm & ENABLE_LINE_INPUT) {
            INPUT_RECORD ir[64];
            DWORD nev = 0;
            if (!PeekConsoleInputA(ctx->hStdin, ir, 64, &nev) || nev == 0) {
                if (WaitForSingleObject(ctx->hStopEvent, 10) == WAIT_OBJECT_0) break;
                continue;
            }
            bool ready = false;
            bool has_key = false;
            for (DWORD i = 0; i < nev; i++) {
                if (ir[i].EventType == KEY_EVENT) {
                    has_key = true;
                    if (ir[i].Event.KeyEvent.bKeyDown &&
                        (ir[i].Event.KeyEvent.wVirtualKeyCode == VK_RETURN ||
                         ir[i].Event.KeyEvent.uChar.AsciiChar == 26)) {
                        ready = true;
                        break;
                    }
                }
            }
            if (!ready) {
                if (!has_key) {
                    /* Drain non-key console events (focus/mouse/resize) so wait resets. */
                    INPUT_RECORD discard[64];
                    DWORD ndisc = 0;
                    ReadConsoleInputA(ctx->hStdin, discard, nev, &ndisc);
                } else if (WaitForSingleObject(ctx->hStopEvent, 25) == WAIT_OBJECT_0) {
                    break;
                }
                continue;
            }
        }

        if (!ReadFile(ctx->hStdin, buf, sizeof(buf), &nread, NULL) || nread == 0) break;
        if (!doas_pipe_write_sync(ctx->hPipeIn, buf, nread)) break;
    }
    return 0;
}

/* ========================================================================= */
/*                        ELEVATED WORKER ENTRYPOINT                         */
/* ========================================================================= */

static HANDLE doas_open_client_pipe(const char *name, DWORD access, DWORD flags_attrs) {
    for (int attempt = 0; attempt < 50; attempt++) {
        HANDLE h = CreateFileA(name, access, 0, NULL, OPEN_EXISTING,
                               flags_attrs, NULL);
        if (h != INVALID_HANDLE_VALUE) return h;
        if (GetLastError() == ERROR_PIPE_BUSY) {
            WaitNamedPipeA(name, 200);
        } else {
            Sleep(20);
        }
    }
    return INVALID_HANDLE_VALUE;
}

static bool doas_read_exact_sync(HANDLE h, void *buf, DWORD len) {
    uint8_t *p = (uint8_t *)buf;
    DWORD rem = len;
    while (rem > 0) {
        DWORD n = 0;
        if (!doas_pipe_read_sync(h, p, rem, &n)) return false;
        p += n;
        rem -= n;
    }
    return true;
}

/* Bind a pipe (or NUL) handle onto a Win32 std handle + CRT fd. */
static void doas_bind_std_fd(DWORD std_id, int crt_fd, HANDLE hPipe, bool is_input) {
    /* Create a synchronous duplicate handle so CRT _read/_write works cleanly. */
    HANDLE hSync = INVALID_HANDLE_VALUE;
    if (hPipe != INVALID_HANDLE_VALUE) {
        DuplicateHandle(GetCurrentProcess(), hPipe, GetCurrentProcess(), &hSync,
                        0, TRUE, DUPLICATE_SAME_ACCESS);
    }
    if (hSync == INVALID_HANDLE_VALUE && is_input) {
        SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
        hSync = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    }
    if (hSync == INVALID_HANDLE_VALUE) return;

    int flags = is_input ? (_O_RDONLY | _O_BINARY) : (_O_WRONLY | _O_BINARY);
    int tmp_fd = _open_osfhandle((intptr_t)hSync, flags);
    if (tmp_fd >= 0) {
        _dup2(tmp_fd, crt_fd);
        _close(tmp_fd);
        HANDLE hBound = (HANDLE)_get_osfhandle(crt_fd);
        if (hBound != INVALID_HANDLE_VALUE) {
            SetStdHandle(std_id, hBound);
        }
    } else {
        CloseHandle(hSync);
    }
}

/* Append a single argument using Win32 CommandLineToArgvW / CRT quoting rules. */
static bool doas_append_win32_arg(char *dest, size_t dest_size, size_t *length, const char *arg) {
    if (!dest || !length || !arg || *length >= dest_size) return false;
    size_t pos = *length;
    if (pos + 2 >= dest_size) return false;
    dest[pos++] = '"';
    for (const char *p = arg; *p; ) {
        size_t bs = 0;
        while (*p == '\\') { bs++; p++; }
        if (*p == '\0') {
            /* Double trailing backslashes before closing quote */
            if (pos + bs * 2 >= dest_size) return false;
            for (size_t i = 0; i < bs * 2; i++) dest[pos++] = '\\';
            break;
        } else if (*p == '"') {
            /* Double backslashes + escape the quote */
            if (pos + bs * 2 + 2 >= dest_size) return false;
            for (size_t i = 0; i < bs * 2 + 1; i++) dest[pos++] = '\\';
            dest[pos++] = '"';
            p++;
        } else {
            if (pos + bs + 1 >= dest_size) return false;
            for (size_t i = 0; i < bs; i++) dest[pos++] = '\\';
            dest[pos++] = *p++;
        }
    }
    if (pos + 2 > dest_size) return false;
    dest[pos++] = '"';
    dest[pos] = '\0';
    *length = pos;
    return true;
}

typedef struct {
    HANDLE hSrc;
    HANDLE hDst;
} DoasPipeCopyCtx;

static DWORD WINAPI doas_pipe_copy_thread(LPVOID param) {
    DoasPipeCopyCtx *ctx = (DoasPipeCopyCtx *)param;
    char buf[8192];
    DWORD nread = 0;
    while (ReadFile(ctx->hSrc, buf, sizeof(buf), &nread, NULL) && nread > 0) {
        DWORD off = 0;
        while (off < nread) {
            DWORD nw = 0;
            if (!WriteFile(ctx->hDst, buf + off, nread - off, &nw, NULL) || nw == 0) {
                return 0;
            }
            off += nw;
        }
    }
    return 0;
}

static bool doas_run_worker_pty(const char *cwd, const char *cmd,
                                uint16_t cols, uint16_t rows,
                                HANDLE hPipeIn, HANDLE hPipeOut,
                                int32_t *out_exit_code) {
    HMODULE hK32 = GetModuleHandleA("kernel32.dll");
    if (!hK32) return false;
    pfnCreatePseudoConsole fnCreatePC =
        (pfnCreatePseudoConsole)GetProcAddress(hK32, "CreatePseudoConsole");
    pfnClosePseudoConsole fnClosePC =
        (pfnClosePseudoConsole)GetProcAddress(hK32, "ClosePseudoConsole");
    if (!fnCreatePC || !fnClosePC) return false;

    HANDLE hPtyInRead = NULL, hPtyInWrite = NULL;
    HANDLE hPtyOutRead = NULL, hPtyOutWrite = NULL;
    if (!CreatePipe(&hPtyInRead, &hPtyInWrite, NULL, 0) ||
        !CreatePipe(&hPtyOutRead, &hPtyOutWrite, NULL, 0)) {
        if (hPtyInRead) CloseHandle(hPtyInRead);
        if (hPtyInWrite) CloseHandle(hPtyInWrite);
        if (hPtyOutRead) CloseHandle(hPtyOutRead);
        if (hPtyOutWrite) CloseHandle(hPtyOutWrite);
        return false;
    }

    COORD size;
    size.X = (SHORT)(cols > 0 ? cols : 80);
    size.Y = (SHORT)(rows > 0 ? rows : 25);
    doas_hpcon_t hPC = NULL;
    HRESULT hr = fnCreatePC(size, hPtyInRead, hPtyOutWrite, 0, &hPC);
    CloseHandle(hPtyInRead);
    CloseHandle(hPtyOutWrite);
    if (FAILED(hr) || !hPC) {
        CloseHandle(hPtyInWrite);
        CloseHandle(hPtyOutRead);
        return false;
    }

    SIZE_T attr_size = 0;
    InitializeProcThreadAttributeList(NULL, 1, 0, &attr_size);
    LPPROC_THREAD_ATTRIBUTE_LIST attr_list = (LPPROC_THREAD_ATTRIBUTE_LIST)malloc(attr_size);
    if (!attr_list ||
        !InitializeProcThreadAttributeList(attr_list, 1, 0, &attr_size) ||
        !UpdateProcThreadAttribute(attr_list, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,
                                   hPC, sizeof(hPC), NULL, NULL)) {
        if (attr_list) {
            DeleteProcThreadAttributeList(attr_list);
            free(attr_list);
        }
        fnClosePC(hPC);
        CloseHandle(hPtyInWrite);
        CloseHandle(hPtyOutRead);
        return false;
    }

    char self_exe[MAX_PATH] = {0};
    if (GetModuleFileNameA(NULL, self_exe, sizeof(self_exe)) == 0) {
        strcpy(self_exe, "zsh.exe");
    }

    char child_cmd[NTZSH_MAX_INPUT + MAX_PATH + 32];
    snprintf(child_cmd, sizeof(child_cmd), "\"%s\" -f -c ", self_exe);
    size_t clen = strlen(child_cmd);
    doas_append_win32_arg(child_cmd, sizeof(child_cmd), &clen, cmd);

    STARTUPINFOEXA siEx;
    memset(&siEx, 0, sizeof(siEx));
    siEx.StartupInfo.cb = sizeof(siEx);
    siEx.lpAttributeList = attr_list;

    PROCESS_INFORMATION pi;
    memset(&pi, 0, sizeof(pi));

    BOOL spawned = CreateProcessA(
        NULL,
        child_cmd,
        NULL,
        NULL,
        FALSE,
        EXTENDED_STARTUPINFO_PRESENT,
        NULL,
        cwd[0] ? cwd : NULL,
        &siEx.StartupInfo,
        &pi
    );

    DeleteProcThreadAttributeList(attr_list);
    free(attr_list);

    if (!spawned) {
        fnClosePC(hPC);
        CloseHandle(hPtyInWrite);
        CloseHandle(hPtyOutRead);
        return false;
    }

    DoasPipeCopyCtx out_ctx = { hPtyOutRead, hPipeOut };
    DoasPipeCopyCtx in_ctx  = { hPipeIn, hPtyInWrite };
    HANDLE hOutThread = CreateThread(NULL, 0, doas_pipe_copy_thread, &out_ctx, 0, NULL);
    HANDLE hInThread  = (hPipeIn != INVALID_HANDLE_VALUE)
                        ? CreateThread(NULL, 0, doas_pipe_copy_thread, &in_ctx, 0, NULL)
                        : NULL;

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD ec = 1;
    GetExitCodeProcess(pi.hProcess, &ec);
    *out_exit_code = (int32_t)ec;

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    /* Closing the PseudoConsole closes hPtyOutRead's writer, flushing output. */
    fnClosePC(hPC);
    if (hOutThread) {
        WaitForSingleObject(hOutThread, 5000);
        CloseHandle(hOutThread);
    }
    CloseHandle(hPtyOutRead);

    CloseHandle(hPtyInWrite);
    if (hInThread) {
        CancelSynchronousIo(hInThread);
        WaitForSingleObject(hInThread, 500);
        CloseHandle(hInThread);
    }
    return true;
}

int doas_run_worker(const char *pipe_prefix) {
    if (!pipe_prefix || !*pipe_prefix) return 1;

    char p_cfg[256], p_out[256], p_err[256], p_ctl[256], p_in[256];
    snprintf(p_cfg, sizeof(p_cfg), "%s-cfg", pipe_prefix);
    snprintf(p_out, sizeof(p_out), "%s-out", pipe_prefix);
    snprintf(p_err, sizeof(p_err), "%s-err", pipe_prefix);
    snprintf(p_ctl, sizeof(p_ctl), "%s-ctl", pipe_prefix);
    snprintf(p_in,  sizeof(p_in),  "%s-in",  pipe_prefix);

    HANDLE hCfg = doas_open_client_pipe(p_cfg, GENERIC_READ, FILE_FLAG_OVERLAPPED);
    if (hCfg == INVALID_HANDLE_VALUE) return 1;

    uint32_t flags = 0, cwd_len = 0, cmd_len = 0;
    uint16_t pty_cols = 80, pty_rows = 25;
    if (!doas_read_exact_sync(hCfg, &flags, sizeof(flags)) ||
        !doas_read_exact_sync(hCfg, &pty_cols, sizeof(pty_cols)) ||
        !doas_read_exact_sync(hCfg, &pty_rows, sizeof(pty_rows)) ||
        !doas_read_exact_sync(hCfg, &cwd_len, sizeof(cwd_len)) ||
        cwd_len > 32768) {
        CloseHandle(hCfg);
        return 1;
    }

    char *cwd = (char *)malloc(cwd_len + 1);
    if (!cwd) { CloseHandle(hCfg); return 1; }
    if (cwd_len > 0 && !doas_read_exact_sync(hCfg, cwd, cwd_len)) {
        free(cwd); CloseHandle(hCfg); return 1;
    }
    cwd[cwd_len] = '\0';

    if (!doas_read_exact_sync(hCfg, &cmd_len, sizeof(cmd_len)) || cmd_len > 65536) {
        free(cwd); CloseHandle(hCfg); return 1;
    }
    char *cmd = (char *)malloc(cmd_len + 1);
    if (!cmd) { free(cwd); CloseHandle(hCfg); return 1; }
    if (cmd_len > 0 && !doas_read_exact_sync(hCfg, cmd, cmd_len)) {
        free(cmd); free(cwd); CloseHandle(hCfg); return 1;
    }
    cmd[cmd_len] = '\0';
    CloseHandle(hCfg);

    HANDLE hOut = doas_open_client_pipe(p_out, GENERIC_WRITE, 0);
    HANDLE hErr = doas_open_client_pipe(p_err, GENERIC_WRITE, 0);
    HANDLE hCtl = doas_open_client_pipe(p_ctl, GENERIC_WRITE, FILE_FLAG_OVERLAPPED);
    HANDLE hIn  = INVALID_HANDLE_VALUE;
    if (!(flags & DOAS_FLAG_NO_STDIN)) {
        hIn = doas_open_client_pipe(p_in, GENERIC_READ, 0);
    }

    int32_t exit_code = 1;
    bool ran_pty = false;
    if ((flags & DOAS_FLAG_PTY) && hOut != INVALID_HANDLE_VALUE && cmd[0]) {
        ran_pty = doas_run_worker_pty(cwd, cmd, pty_cols, pty_rows, hIn, hOut, &exit_code);
    }

    if (!ran_pty) {
        doas_bind_std_fd(STD_INPUT_HANDLE,  0, hIn,  true);
        doas_bind_std_fd(STD_OUTPUT_HANDLE, 1, hOut, false);
        doas_bind_std_fd(STD_ERROR_HANDLE,  2, hErr, false);

        if (hIn  != INVALID_HANDLE_VALUE) CloseHandle(hIn);
        if (hOut != INVALID_HANDLE_VALUE) CloseHandle(hOut);
        if (hErr != INVALID_HANDLE_VALUE) CloseHandle(hErr);

        setvbuf(stdout, NULL, _IONBF, 0);
        setvbuf(stderr, NULL, _IONBF, 0);
        SetConsoleOutputCP(CP_UTF8);

        if (cwd[0]) SetCurrentDirectoryA(cwd);

        Shell *shell = Shell_Create();
        if (shell) {
            shell->vptr->init(shell);
            if (cmd[0]) {
                exit_code = shell->vptr->execute_line(shell, cmd);
            } else {
                exit_code = 0;
            }
            fflush(stdout);
            fflush(stderr);
            shell->vptr->destroy(shell);
        }
    } else {
        if (hIn  != INVALID_HANDLE_VALUE) CloseHandle(hIn);
        if (hOut != INVALID_HANDLE_VALUE) CloseHandle(hOut);
        if (hErr != INVALID_HANDLE_VALUE) CloseHandle(hErr);
    }

    if (hCtl != INVALID_HANDLE_VALUE) {
        doas_pipe_write_sync(hCtl, &exit_code, sizeof(exit_code));
        FlushFileBuffers(hCtl);
        CloseHandle(hCtl);
    }

    free(cmd);
    free(cwd);
    return (int)exit_code;
}

/* ========================================================================= */
/*                        USER-SWITCH (-u) EXECUTION                         */
/* ========================================================================= */

static bool doas_read_password(const char *user, char *out, size_t out_sz) {
    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
    DWORD old_mode = 0;
    bool is_con = (hIn != INVALID_HANDLE_VALUE && GetConsoleMode(hIn, &old_mode));

    fprintf(stderr, "doas (%s) password: ", user);
    fflush(stderr);

    if (is_con) {
        SetConsoleMode(hIn, old_mode & ~(DWORD)ENABLE_ECHO_INPUT);
    }

    size_t len = 0;
    int ch;
    while ((ch = fgetc(stdin)) != EOF && ch != '\n' && ch != '\r') {
        if (len + 1 < out_sz) {
            out[len++] = (char)ch;
        }
    }
    out[len] = '\0';

    if (is_con) {
        SetConsoleMode(hIn, old_mode);
        fprintf(stderr, "\n");
        fflush(stderr);
    }
    return len > 0 || ch != EOF;
}

static int doas_run_as_user(const char *target_user, const char *cmdline, bool no_stdin) {
    char pass[256] = {0};
    if (!doas_read_password(target_user, pass, sizeof(pass))) {
        SecureZeroMemory(pass, sizeof(pass));
        fprintf(stderr, "doas: authentication cancelled\n");
        return 1;
    }

    /* Split optional DOMAIN\user */
    const char *slash = strchr(target_user, '\\');
    char domain_buf[128] = {0};
    const char *user_part = target_user;
    const char *dom_part = NULL;
    if (slash) {
        size_t dlen = (size_t)(slash - target_user);
        if (dlen >= sizeof(domain_buf)) dlen = sizeof(domain_buf) - 1;
        memcpy(domain_buf, target_user, dlen);
        domain_buf[dlen] = '\0';
        dom_part = domain_buf;
        user_part = slash + 1;
    }

    char self_exe[MAX_PATH] = {0};
    if (GetModuleFileNameA(NULL, self_exe, sizeof(self_exe)) == 0) {
        strcpy(self_exe, "zsh.exe");
    }

    char full_cmd[NTZSH_MAX_INPUT + MAX_PATH + 32];
    snprintf(full_cmd, sizeof(full_cmd), "\"%s\" -f -c ", self_exe);
    size_t flen = strlen(full_cmd);
    doas_append_win32_arg(full_cmd, sizeof(full_cmd), &flen, cmdline);

    wchar_t wuser[256] = {0}, wdom[128] = {0}, wpass[256] = {0};
    wchar_t wcmd[NTZSH_MAX_INPUT + MAX_PATH + 32] = {0}, wcwd[MAX_PATH] = {0};
    MultiByteToWideChar(CP_UTF8, 0, user_part, -1, wuser, 256);
    if (dom_part) MultiByteToWideChar(CP_UTF8, 0, dom_part, -1, wdom, 128);
    MultiByteToWideChar(CP_UTF8, 0, pass, -1, wpass, 256);
    MultiByteToWideChar(CP_UTF8, 0, full_cmd, -1, wcmd, (int)(sizeof(wcmd) / sizeof(wchar_t)));
    GetCurrentDirectoryW(MAX_PATH, wcwd);
    SecureZeroMemory(pass, sizeof(pass));

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    memset(&pi, 0, sizeof(pi));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;

    HANDLE hSelf = GetCurrentProcess();
    HANDLE hInDup = INVALID_HANDLE_VALUE, hOutDup = INVALID_HANDLE_VALUE, hErrDup = INVALID_HANDLE_VALUE;

    if (no_stdin) {
        SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
        hInDup = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    } else {
        DuplicateHandle(hSelf, (HANDLE)_get_osfhandle(_fileno(stdin)), hSelf, &hInDup,
                        0, TRUE, DUPLICATE_SAME_ACCESS);
    }
    DuplicateHandle(hSelf, (HANDLE)_get_osfhandle(_fileno(stdout)), hSelf, &hOutDup,
                    0, TRUE, DUPLICATE_SAME_ACCESS);
    DuplicateHandle(hSelf, (HANDLE)_get_osfhandle(_fileno(stderr)), hSelf, &hErrDup,
                    0, TRUE, DUPLICATE_SAME_ACCESS);

    si.hStdInput  = hInDup;
    si.hStdOutput = hOutDup;
    si.hStdError  = hErrDup;

    BOOL ok = CreateProcessWithLogonW(
        wuser,
        dom_part ? wdom : NULL,
        wpass,
        LOGON_WITH_PROFILE,
        NULL,
        wcmd,
        CREATE_UNICODE_ENVIRONMENT,
        NULL,
        wcwd,
        &si,
        &pi
    );
    SecureZeroMemory(wpass, sizeof(wpass));

    if (hInDup  != INVALID_HANDLE_VALUE) CloseHandle(hInDup);
    if (hOutDup != INVALID_HANDLE_VALUE) CloseHandle(hOutDup);
    if (hErrDup != INVALID_HANDLE_VALUE) CloseHandle(hErrDup);

    if (!ok) {
        DWORD err = GetLastError();
        fprintf(stderr, "doas: CreateProcessWithLogonW failed (error %lu)\n", (unsigned long)err);
        return 1;
    }

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exit_code = 1;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return (int)exit_code;
}

/* ========================================================================= */
/*                           CMD_DOAS BUILTIN                                */
/* ========================================================================= */

static void doas_print_usage(void) {
    printf("usage: doas [-n] [-N] [-s] [-u user] [command [args ...]]\n"
           "Execute a command as Administrator (UAC) or another user.\n\n"
           "Options:\n"
           "  -n         Non-interactive; close stdin in the elevated command\n"
           "  -N         Launch elevated command in a new console window\n"
           "  -s         Run an elevated interactive shell (or command via shell)\n"
           "  -u user    Run command as specified user (prompts for password)\n"
           "  -h         Display this help message\n");
}

static int doas_run_ipc(const char *self_exe, const char *cwd, const char *cmdline,
                        bool opt_no_stdin, bool opt_shell, bool use_uac);

int cmd_doas(Shell *self, int argc, char **argv) {
    bool opt_no_stdin = false;
    bool opt_new_win = false;
    bool opt_shell = false;
    const char *opt_user = NULL;

    int idx = 1;
    while (idx < argc) {
        const char *arg = argv[idx];
        if (strcmp(arg, "--") == 0) {
            idx++;
            break;
        }
        if (arg[0] != '-' || arg[1] == '\0') {
            break;
        }
        if (strcmp(arg, "--help") == 0 || strcmp(arg, "-h") == 0) {
            doas_print_usage();
            return 0;
        }
        if (strcmp(arg, "-u") == 0) {
            if (idx + 1 >= argc) {
                fprintf(stderr, "doas: option -u requires a username\n");
                return 1;
            }
            opt_user = argv[++idx];
            idx++;
            continue;
        }
        bool unknown = false;
        for (const char *p = arg + 1; *p; p++) {
            if (*p == 'n') opt_no_stdin = true;
            else if (*p == 'N') opt_new_win = true;
            else if (*p == 's') opt_shell = true;
            else if (*p == 'h') { doas_print_usage(); return 0; }
            else {
                fprintf(stderr, "doas: unknown option '-%c'\n", *p);
                unknown = true;
                break;
            }
        }
        if (unknown) return 1;
        idx++;
    }

    if (idx >= argc && !opt_shell) {
        doas_print_usage();
        return 1;
    }

    char cmdline[NTZSH_MAX_INPUT] = {0};
    if (idx < argc) {
        size_t clen = 0;
        for (int i = idx; i < argc; i++) {
            if (!bsd_append_shell_arg(cmdline, sizeof(cmdline), &clen, argv[i], i > idx)) {
                fprintf(stderr, "doas: command line too long\n");
                return 1;
            }
        }
    }

    /* User switch (-u <user>) */
    if (opt_user) {
        if (!cmdline[0]) {
            fprintf(stderr, "doas: -u requires a command\n");
            return 1;
        }
        return doas_run_as_user(opt_user, cmdline, opt_no_stdin);
    }

    /* Already-elevated fast path (unless -N explicitly requests a new window) */
    if (doas_is_elevated() && !opt_new_win) {
        if (opt_shell && !cmdline[0]) {
            char self_exe[MAX_PATH] = {0};
            if (GetModuleFileNameA(NULL, self_exe, sizeof(self_exe)) == 0) {
                strcpy(self_exe, "zsh.exe");
            }
            return self->vptr->execute_line(self, self_exe);
        }
        int saved_stdin = -1;
        if (opt_no_stdin) {
            saved_stdin = _dup(_fileno(stdin));
            int nul_fd = _open("NUL", _O_RDONLY | _O_BINARY);
            if (nul_fd >= 0) {
                _dup2(nul_fd, _fileno(stdin));
                _close(nul_fd);
            }
        }
        int rc = self->vptr->execute_line(self, cmdline);
        if (saved_stdin >= 0) {
            _dup2(saved_stdin, _fileno(stdin));
            _close(saved_stdin);
        }
        return rc;
    }

    char self_exe[MAX_PATH] = {0};
    if (GetModuleFileNameA(NULL, self_exe, sizeof(self_exe)) == 0) {
        strcpy(self_exe, "zsh.exe");
    }

    char cwd[MAX_PATH] = {0};
    if (GetCurrentDirectoryA(sizeof(cwd), cwd) == 0) {
        strcpy(cwd, ".");
    }

    /* New window mode (-N, or -s with no command) */
    if (opt_new_win || (opt_shell && !cmdline[0])) {
        char params[NTZSH_MAX_INPUT + 32] = {0};
        if (cmdline[0]) {
            size_t plen = 0;
            snprintf(params, sizeof(params), "-c ");
            plen = strlen(params);
            doas_append_win32_arg(params, sizeof(params), &plen, cmdline);
        }
        SHELLEXECUTEINFOA sei;
        memset(&sei, 0, sizeof(sei));
        sei.cbSize = sizeof(sei);
        sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
        sei.lpVerb = "runas";
        sei.lpFile = self_exe;
        sei.lpParameters = params[0] ? params : NULL;
        sei.lpDirectory = cwd;
        sei.nShow = SW_SHOWNORMAL;

        if (!ShellExecuteExA(&sei)) {
            DWORD err = GetLastError();
            fprintf(stderr, "doas: elevation failed%s (error %lu)\n",
                    err == ERROR_CANCELLED ? " (cancelled by user)" : "",
                    (unsigned long)err);
            return 1;
        }
        DWORD exit_code = 0;
        if (sei.hProcess) {
            WaitForSingleObject(sei.hProcess, INFINITE);
            GetExitCodeProcess(sei.hProcess, &exit_code);
            CloseHandle(sei.hProcess);
        }
        return (int)exit_code;
    }

    return doas_run_ipc(self_exe, cwd, cmdline, opt_no_stdin, opt_shell, true);
}

static int doas_run_ipc(const char *self_exe, const char *cwd, const char *cmdline,
                        bool opt_no_stdin, bool opt_shell, bool use_uac) {
    /* Inline execution via user-ACL named pipes + hidden worker */
    static volatile LONG g_doas_seq = 0;
    LONG seq = InterlockedIncrement(&g_doas_seq);
    char pipe_prefix[128];
    snprintf(pipe_prefix, sizeof(pipe_prefix),
             "\\\\.\\pipe\\ntzsh-doas-%lu-%lu-%ld",
             (unsigned long)GetCurrentProcessId(),
             (unsigned long)GetTickCount(),
             seq);

    SECURITY_ATTRIBUTES sa;
    PSECURITY_DESCRIPTOR sd = NULL;
    PACL acl = NULL;
    PSID sid = NULL;
    if (!doas_build_user_sa(&sa, &sd, &acl, &sid)) {
        fprintf(stderr, "doas: failed to build pipe security descriptor\n");
        return 1;
    }

    char p_cfg[160], p_out[160], p_err[160], p_ctl[160], p_in[160];
    snprintf(p_cfg, sizeof(p_cfg), "%s-cfg", pipe_prefix);
    snprintf(p_out, sizeof(p_out), "%s-out", pipe_prefix);
    snprintf(p_err, sizeof(p_err), "%s-err", pipe_prefix);
    snprintf(p_ctl, sizeof(p_ctl), "%s-ctl", pipe_prefix);
    snprintf(p_in,  sizeof(p_in),  "%s-in",  pipe_prefix);

    HANDLE hPipeCfg = doas_create_user_pipe(p_cfg, PIPE_ACCESS_OUTBOUND, &sa);
    HANDLE hPipeOut = doas_create_user_pipe(p_out, PIPE_ACCESS_INBOUND, &sa);
    HANDLE hPipeErr = doas_create_user_pipe(p_err, PIPE_ACCESS_INBOUND, &sa);
    HANDLE hPipeCtl = doas_create_user_pipe(p_ctl, PIPE_ACCESS_INBOUND, &sa);
    HANDLE hPipeIn  = opt_no_stdin ? INVALID_HANDLE_VALUE
                                   : doas_create_user_pipe(p_in, PIPE_ACCESS_OUTBOUND, &sa);

    doas_free_user_sa(sd, acl, sid);

    if (hPipeCfg == INVALID_HANDLE_VALUE || hPipeOut == INVALID_HANDLE_VALUE ||
        hPipeErr == INVALID_HANDLE_VALUE || hPipeCtl == INVALID_HANDLE_VALUE ||
        (!opt_no_stdin && hPipeIn == INVALID_HANDLE_VALUE)) {
        fprintf(stderr, "doas: failed to create IPC pipes (error %lu)\n", (unsigned long)GetLastError());
        if (hPipeCfg != INVALID_HANDLE_VALUE) CloseHandle(hPipeCfg);
        if (hPipeOut != INVALID_HANDLE_VALUE) CloseHandle(hPipeOut);
        if (hPipeErr != INVALID_HANDLE_VALUE) CloseHandle(hPipeErr);
        if (hPipeCtl != INVALID_HANDLE_VALUE) CloseHandle(hPipeCtl);
        if (hPipeIn  != INVALID_HANDLE_VALUE) CloseHandle(hPipeIn);
        return 1;
    }

    HANDLE hWorkerProc = NULL;
    if (use_uac) {
        char worker_params[256];
        snprintf(worker_params, sizeof(worker_params), "--doas-worker %s", pipe_prefix);

        SHELLEXECUTEINFOA sei;
        memset(&sei, 0, sizeof(sei));
        sei.cbSize = sizeof(sei);
        sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
        sei.lpVerb = "runas";
        sei.lpFile = self_exe;
        sei.lpParameters = worker_params;
        sei.lpDirectory = cwd;
        sei.nShow = SW_HIDE;

        if (!ShellExecuteExA(&sei)) {
            DWORD err = GetLastError();
            fprintf(stderr, "doas: elevation failed%s (error %lu)\n",
                    err == ERROR_CANCELLED ? " (cancelled by user)" : "",
                    (unsigned long)err);
            CloseHandle(hPipeCfg);
            CloseHandle(hPipeOut);
            CloseHandle(hPipeErr);
            CloseHandle(hPipeCtl);
            if (hPipeIn != INVALID_HANDLE_VALUE) CloseHandle(hPipeIn);
            return 1;
        }
        hWorkerProc = sei.hProcess;
    } else {
        char worker_cmd[512];
        snprintf(worker_cmd, sizeof(worker_cmd), "\"%s\" --doas-worker %s", self_exe, pipe_prefix);
        STARTUPINFOA si;
        PROCESS_INFORMATION pi;
        memset(&si, 0, sizeof(si));
        memset(&pi, 0, sizeof(pi));
        si.cb = sizeof(si);
        if (!CreateProcessA(NULL, worker_cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW,
                            NULL, cwd, &si, &pi)) {
            fprintf(stderr, "doas: worker spawn failed (error %lu)\n", (unsigned long)GetLastError());
            CloseHandle(hPipeCfg);
            CloseHandle(hPipeOut);
            CloseHandle(hPipeErr);
            CloseHandle(hPipeCtl);
            if (hPipeIn != INVALID_HANDLE_VALUE) CloseHandle(hPipeIn);
            return 1;
        }
        CloseHandle(pi.hThread);
        hWorkerProc = pi.hProcess;
    }

    if (!doas_connect_pipe(hPipeCfg, hWorkerProc)) {
        fprintf(stderr, "doas: elevated worker failed to connect\n");
        CloseHandle(hPipeCfg);
        CloseHandle(hPipeOut);
        CloseHandle(hPipeErr);
        CloseHandle(hPipeCtl);
        if (hPipeIn != INVALID_HANDLE_VALUE) CloseHandle(hPipeIn);
        if (hWorkerProc) CloseHandle(hWorkerProc);
        return 1;
    }

    HANDLE hStdin = (HANDLE)_get_osfhandle(_fileno(stdin));
    DWORD con_mode = 0;
    bool stdin_is_con = (hStdin != INVALID_HANDLE_VALUE && GetConsoleMode(hStdin, &con_mode) != 0);
    bool use_pty = (!opt_no_stdin && stdin_is_con &&
                    _isatty(_fileno(stdout)) && _isatty(_fileno(stderr)));

    uint16_t pty_cols = 80, pty_rows = 25;
    if (use_pty) {
        CONSOLE_SCREEN_BUFFER_INFO csbi;
        HANDLE hConOut = GetStdHandle(STD_OUTPUT_HANDLE);
        if (hConOut != INVALID_HANDLE_VALUE && GetConsoleScreenBufferInfo(hConOut, &csbi)) {
            pty_cols = (uint16_t)(csbi.srWindow.Right - csbi.srWindow.Left + 1);
            pty_rows = (uint16_t)(csbi.srWindow.Bottom - csbi.srWindow.Top + 1);
        }
    }

    uint32_t wflags = (opt_no_stdin ? DOAS_FLAG_NO_STDIN : 0u) |
                      (opt_shell ? DOAS_FLAG_SHELL : 0u) |
                      (use_pty ? DOAS_FLAG_PTY : 0u);
    uint32_t cwd_len = (uint32_t)strlen(cwd);
    uint32_t cmd_len = (uint32_t)strlen(cmdline);

    bool cfg_ok = doas_pipe_write_sync(hPipeCfg, &wflags, sizeof(wflags)) &&
                  doas_pipe_write_sync(hPipeCfg, &pty_cols, sizeof(pty_cols)) &&
                  doas_pipe_write_sync(hPipeCfg, &pty_rows, sizeof(pty_rows)) &&
                  doas_pipe_write_sync(hPipeCfg, &cwd_len, sizeof(cwd_len)) &&
                  (cwd_len == 0 || doas_pipe_write_sync(hPipeCfg, cwd, cwd_len)) &&
                  doas_pipe_write_sync(hPipeCfg, &cmd_len, sizeof(cmd_len)) &&
                  (cmd_len == 0 || doas_pipe_write_sync(hPipeCfg, cmdline, cmd_len));
    CloseHandle(hPipeCfg);

    if (!cfg_ok ||
        !doas_connect_pipe(hPipeOut, hWorkerProc) ||
        !doas_connect_pipe(hPipeErr, hWorkerProc) ||
        !doas_connect_pipe(hPipeCtl, hWorkerProc) ||
        (!opt_no_stdin && !doas_connect_pipe(hPipeIn, hWorkerProc))) {
        fprintf(stderr, "doas: IPC handshake with elevated worker failed\n");
        CloseHandle(hPipeOut);
        CloseHandle(hPipeErr);
        CloseHandle(hPipeCtl);
        if (hPipeIn != INVALID_HANDLE_VALUE) CloseHandle(hPipeIn);
        if (hWorkerProc) CloseHandle(hWorkerProc);
        return 1;
    }

    if (use_pty) {
        DWORD raw_mode = (con_mode & ~(DWORD)(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT)) |
                         ENABLE_VIRTUAL_TERMINAL_INPUT;
        SetConsoleMode(hStdin, raw_mode);
    }

    DoasOutRelayCtx out_ctx = { hPipeOut, _fileno(stdout) };
    DoasOutRelayCtx err_ctx = { hPipeErr, _fileno(stderr) };
    HANDLE hOutThread = CreateThread(NULL, 0, doas_out_relay_thread, &out_ctx, 0, NULL);
    HANDLE hErrThread = CreateThread(NULL, 0, doas_out_relay_thread, &err_ctx, 0, NULL);

    HANDLE hStopInEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    DoasInRelayCtx in_ctx = { hPipeIn, hStdin, hStopInEvent, stdin_is_con };
    HANDLE hInThread = NULL;
    if (!opt_no_stdin && hStdin != INVALID_HANDLE_VALUE && hStopInEvent != NULL) {
        hInThread = CreateThread(NULL, 0, doas_in_relay_thread, &in_ctx, 0, NULL);
    }

    int32_t exit_code = 1;
    DWORD ctl_read = 0;
    if (!doas_pipe_read_sync(hPipeCtl, &exit_code, sizeof(exit_code), &ctl_read) ||
        ctl_read != sizeof(exit_code)) {
        exit_code = 1;
    }

    if (hOutThread) {
        WaitForSingleObject(hOutThread, 5000);
        CloseHandle(hOutThread);
    }
    if (hErrThread) {
        WaitForSingleObject(hErrThread, 5000);
        CloseHandle(hErrThread);
    }
    if (hInThread) {
        if (hStopInEvent) SetEvent(hStopInEvent);
        if (!stdin_is_con) CancelSynchronousIo(hInThread);
        WaitForSingleObject(hInThread, 2000);
        CloseHandle(hInThread);
    }
    if (use_pty) {
        SetConsoleMode(hStdin, con_mode);
    }
    if (hStopInEvent) CloseHandle(hStopInEvent);

    CloseHandle(hPipeOut);
    CloseHandle(hPipeErr);
    CloseHandle(hPipeCtl);
    if (hPipeIn != INVALID_HANDLE_VALUE) CloseHandle(hPipeIn);

    if (hWorkerProc) {
        WaitForSingleObject(hWorkerProc, 5000);
        CloseHandle(hWorkerProc);
    }

    return (int)exit_code;
}

int doas_ipc_self_test(void) {
    char self_exe[MAX_PATH] = {0};
    if (GetModuleFileNameA(NULL, self_exe, sizeof(self_exe)) == 0) {
        return 1;
    }
    char cwd[MAX_PATH] = {0};
    if (GetCurrentDirectoryA(sizeof(cwd), cwd) == 0) {
        strcpy(cwd, ".");
    }
    return doas_run_ipc(self_exe, cwd, "echo doas-ipc-ok", true, false, false);
}
