/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "bsd_builtins.h"
#include "bsd_regex.h"
#include "../core/shell.h"
#include "../path/path_utils.h"

#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdbool.h>
#include <conio.h>
#include <io.h>
#include <time.h>

/* ========================================================================= */
/*                                1. PS                                      */
/* ========================================================================= */

int cmd_ps(Shell *self, int argc, char **argv) {
    (void)self;
    bool all_users = false; /* a */
    bool user_fmt = false;  /* u */
    bool extended = false;  /* x */
    bool standard_ef = false; /* -ef */

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-ef") == 0 || strcmp(arg, "-e") == 0) standard_ef = true;
        else if (arg[0] == '-') {
            for (const char *c = arg + 1; *c; c++) {
                if (*c == 'a') all_users = true;
                else if (*c == 'u') user_fmt = true;
                else if (*c == 'x') extended = true;
                else if (*c == 'e') standard_ef = true;
            }
        } else {
            /* BSD style without leading dash e.g. "aux", "ax" */
            for (const char *c = arg; *c; c++) {
                if (*c == 'a') all_users = true;
                else if (*c == 'u') user_fmt = true;
                else if (*c == 'x') extended = true;
            }
        }
    }

    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnap == INVALID_HANDLE_VALUE) {
        fprintf(stderr, "ps: failed to create process snapshot\n");
        return 1;
    }

    if (user_fmt || all_users || extended || standard_ef) {
        printf("%-8s %6s %4s %4s %8s %8s %-6s %-4s %-8s %s\n",
               "USER", "PID", "%CPU", "%MEM", "VSZ", "RSS", "TTY", "STAT", "TIME", "COMMAND");
    } else {
        printf("%6s %-6s %-8s %s\n", "PID", "TTY", "TIME", "CMD");
    }

    PROCESSENTRY32 pe;
    pe.dwSize = sizeof(pe);

    if (Process32First(hSnap, &pe)) {
        do {
            if (pe.th32ProcessID == 0) continue;

            HANDLE hProc = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pe.th32ProcessID);
            unsigned long long vsz = 0;
            unsigned long long rss = 0;
            char time_str[16] = "0:00.00";

            if (hProc) {
                PROCESS_MEMORY_COUNTERS_EX pmc;
                memset(&pmc, 0, sizeof(pmc));
                pmc.cb = sizeof(pmc);
                if (GetProcessMemoryInfo(hProc, (PROCESS_MEMORY_COUNTERS *)&pmc, sizeof(pmc))) {
                    rss = pmc.WorkingSetSize / 1024ULL;
                    vsz = pmc.PrivateUsage / 1024ULL;
                }

                FILETIME ftCreate, ftExit, ftKernel, ftUser;
                if (GetProcessTimes(hProc, &ftCreate, &ftExit, &ftKernel, &ftUser)) {
                    ULARGE_INTEGER ku, uu;
                    ku.LowPart = ftKernel.dwLowDateTime; ku.HighPart = ftKernel.dwHighDateTime;
                    uu.LowPart = ftUser.dwLowDateTime; uu.HighPart = ftUser.dwHighDateTime;
                    unsigned long long total_us = (ku.QuadPart + uu.QuadPart) / 10ULL;
                    unsigned long long sec = total_us / 1000000ULL;
                    unsigned long long min = sec / 60ULL;
                    sec %= 60ULL;
                    snprintf(time_str, sizeof(time_str), "%llu:%02llu", min, sec);
                }
                CloseHandle(hProc);
            }

            if (user_fmt || all_users || extended || standard_ef) {
                printf("%-8s %6lu %4.1f %4.1f %8llu %8llu %-6s %-4s %-8s %s\n",
                       "user", pe.th32ProcessID, 0.0, 0.1, vsz, rss, "con", "R", time_str, pe.szExeFile);
            } else {
                printf("%6lu %-6s %-8s %s\n", pe.th32ProcessID, "con", time_str, pe.szExeFile);
            }
        } while (Process32Next(hSnap, &pe));
    }

    CloseHandle(hSnap);
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                                2. KILL                                    */
/* ========================================================================= */

static const struct {
    int num;
    const char *name;
} g_bsd_signals[] = {
    { 1, "HUP" },
    { 2, "INT" },
    { 3, "QUIT" },
    { 9, "KILL" },
    { 10, "USR1" },
    { 12, "USR2" },
    { 14, "ALRM" },
    { 15, "TERM" },
    { 17, "STOP" },
    { 19, "CONT" },
    { 20, "CHLD" },
    { 0, NULL }
};

int cmd_kill(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) {
        fprintf(stderr, "usage: kill [-s sigspec | -sigspec] pid ...\n");
        fprintf(stderr, "       kill -l [exit_status]\n");
        return 1;
    }

    int sig = 15; /* SIGTERM default */
    int idx = 1;

    if (strcmp(argv[idx], "-l") == 0) {
        if (argc == 2) {
            for (int i = 0; g_bsd_signals[i].name; i++) {
                printf("%2d) SIG%-6s%s", g_bsd_signals[i].num, g_bsd_signals[i].name,
                       (i % 4 == 3 || !g_bsd_signals[i + 1].name) ? "\n" : " ");
            }
            return 0;
        } else {
            int val = atoi(argv[2]);
            if (val > 128) val -= 128;
            for (int i = 0; g_bsd_signals[i].name; i++) {
                if (g_bsd_signals[i].num == val) {
                    printf("%s\n", g_bsd_signals[i].name);
                    return 0;
                }
            }
            printf("%d\n", val);
            return 0;
        }
    }

    if (strcmp(argv[idx], "-s") == 0 && idx + 1 < argc) {
        idx++;
        const char *sname = argv[idx++];
        if (isdigit((unsigned char)sname[0])) {
            char *endp = NULL;
            long val = strtol(sname, &endp, 10);
            if (*endp != '\0' || val < 0 || val > 64) {
                fprintf(stderr, "kill: unknown signal: %s\n", sname);
                return 1;
            }
            sig = (int)val;
        } else {
            if (_strnicmp(sname, "SIG", 3) == 0) sname += 3;
            bool found = false;
            for (int i = 0; g_bsd_signals[i].name; i++) {
                if (_stricmp(sname, g_bsd_signals[i].name) == 0) { sig = g_bsd_signals[i].num; found = true; break; }
            }
            if (!found) {
                fprintf(stderr, "kill: unknown signal: %s\n", sname);
                return 1;
            }
        }
    } else if (argv[idx][0] == '-' && argv[idx][1] != '\0') {
        const char *sname = argv[idx++] + 1;
        if (isdigit((unsigned char)sname[0])) {
            char *endp = NULL;
            long val = strtol(sname, &endp, 10);
            if (*endp != '\0' || val < 0 || val > 64) {
                fprintf(stderr, "kill: unknown signal: %s\n", sname);
                return 1;
            }
            sig = (int)val;
        } else {
            if (_strnicmp(sname, "SIG", 3) == 0) sname += 3;
            bool found = false;
            for (int i = 0; g_bsd_signals[i].name; i++) {
                if (_stricmp(sname, g_bsd_signals[i].name) == 0) { sig = g_bsd_signals[i].num; found = true; break; }
            }
            if (!found) {
                fprintf(stderr, "kill: unknown signal: %s\n", sname);
                return 1;
            }
        }
    }

    int ret = 0;
    for (int i = idx; i < argc; i++) {
        DWORD pid = (DWORD)strtoul(argv[i], NULL, 10);
        if (pid == 0) {
            fprintf(stderr, "kill: illegal process id: %s\n", argv[i]);
            ret = 1;
            continue;
        }

        if (sig == 0) {
            HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (!hProc) {
                fprintf(stderr, "kill: (%lu) - No such process\n", pid);
                ret = 1;
                continue;
            }
            DWORD exit_code = 0;
            BOOL ok = GetExitCodeProcess(hProc, &exit_code);
            CloseHandle(hProc);
            if (!ok || exit_code != STILL_ACTIVE) {
                fprintf(stderr, "kill: (%lu) - No such process\n", pid);
                ret = 1;
            }
            continue;
        } else if (sig == 17) {
            /* SIGSTOP: suspend process */
            HANDLE hProc = OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, pid);
            if (!hProc) {
                fprintf(stderr, "kill: (%lu) - No such process\n", pid);
                ret = 1;
                continue;
            }
            typedef LONG (NTAPI *pfnNtSuspendProcess)(HANDLE ProcessHandle);
            HMODULE hNtdll = GetModuleHandleA("ntdll.dll");
            pfnNtSuspendProcess pNtSuspend = hNtdll ? (pfnNtSuspendProcess)GetProcAddress(hNtdll, "NtSuspendProcess") : NULL;
            if (pNtSuspend) {
                pNtSuspend(hProc);
            }
            CloseHandle(hProc);
            continue;
        } else if (self && pid == GetCurrentProcessId() && sig != 9 && sig != 17 && sig != 19) {
            const char *trap_cmd = NULL;
            if (sig == 1) trap_cmd = self->trap_hup;
            else if (sig == 2) trap_cmd = self->trap_int;
            else if (sig == 3) trap_cmd = self->trap_quit;
            else if (sig == 10) trap_cmd = self->trap_usr1;
            else if (sig == 12) trap_cmd = self->trap_usr2;
            else if (sig == 14) trap_cmd = self->trap_alrm;
            else if (sig == 15) trap_cmd = self->trap_term;
            else if (sig == 20) trap_cmd = self->trap_chld;
            if (trap_cmd) {
                char *copy = _strdup(trap_cmd);
                if (copy) {
                    self->vptr->execute_line(self, copy);
                    free(copy);
                }
                continue;
            }
            if (sig == 10 || sig == 12 || sig == 14 || sig == 20) continue;
        } else if (sig == 19) {
            /* SIGCONT: resume process */
            HANDLE hProc = OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, pid);
            if (!hProc) {
                fprintf(stderr, "kill: (%lu) - No such process\n", pid);
                ret = 1;
                continue;
            }
            typedef LONG (NTAPI *pfnNtResumeProcess)(HANDLE ProcessHandle);
            HMODULE hNtdll = GetModuleHandleA("ntdll.dll");
            pfnNtResumeProcess pNtResume = hNtdll ? (pfnNtResumeProcess)GetProcAddress(hNtdll, "NtResumeProcess") : NULL;
            if (pNtResume) {
                pNtResume(hProc);
            }
            CloseHandle(hProc);
            continue;
        }

        HANDLE hProc = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
        if (!hProc) {
            fprintf(stderr, "kill: (%lu) - No such process\n", pid);
            ret = 1;
            continue;
        }

        if (!TerminateProcess(hProc, (UINT)sig)) {
            fprintf(stderr, "kill: (%lu) - Operation not permitted\n", pid);
            ret = 1;
        }
        CloseHandle(hProc);
    }

    return ret;
}

/* ========================================================================= */
/*                         3. KILLALL & PKILL                                */
/* ========================================================================= */

int cmd_killall(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) {
        fprintf(stderr, "usage: killall [-v] [-i] [-sig] process_name ...\n");
        return 1;
    }

    bool verbose = false;
    bool case_sensitive = false;
    int sig = 15;
    char *targets[64];
    int target_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-v") == 0) verbose = true;
        else if (strcmp(arg, "-I") == 0) case_sensitive = true;
        else if (arg[0] == '-' && isdigit((unsigned char)arg[1])) sig = atoi(arg + 1);
        else if (arg[0] != '-') {
            if (target_count < 64) targets[target_count++] = (char *)arg;
        }
    }

    if (target_count == 0) return 1;

    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnap == INVALID_HANDLE_VALUE) return 1;

    PROCESSENTRY32 pe;
    pe.dwSize = sizeof(pe);
    int killed_count = 0;

    if (Process32First(hSnap, &pe)) {
        do {
            if (pe.th32ProcessID <= 4) continue;
            for (int t = 0; t < target_count; t++) {
                bool match = false;
                if (case_sensitive) match = (strcmp(pe.szExeFile, targets[t]) == 0);
                else {
                    match = (_stricmp(pe.szExeFile, targets[t]) == 0);
                    if (!match) {
                        char with_exe[MAX_PATH];
                        snprintf(with_exe, sizeof(with_exe), "%s.exe", targets[t]);
                        match = (_stricmp(pe.szExeFile, with_exe) == 0);
                    }
                }

                if (match) {
                    HANDLE hProc = OpenProcess(PROCESS_TERMINATE, FALSE, pe.th32ProcessID);
                    if (hProc) {
                        if (TerminateProcess(hProc, (UINT)sig)) {
                            killed_count++;
                            if (verbose) printf("killed %s (pid %lu)\n", pe.szExeFile, pe.th32ProcessID);
                        }
                        CloseHandle(hProc);
                    }
                }
            }
        } while (Process32Next(hSnap, &pe));
    }

    CloseHandle(hSnap);
    return (killed_count > 0) ? 0 : 1;
}

typedef struct {
    DWORD pid;
    char name[MAX_PATH];
    char cmdline[MAX_PATH * 2];
    ULARGE_INTEGER create_time;
} ProcMatchEntry;

static void bsd_get_proc_info(DWORD pid, const char *exe_file, ProcMatchEntry *entry) {
    entry->pid = pid;
    strncpy(entry->name, exe_file, sizeof(entry->name) - 1);
    entry->name[sizeof(entry->name) - 1] = '\0';
    strncpy(entry->cmdline, exe_file, sizeof(entry->cmdline) - 1);
    entry->cmdline[sizeof(entry->cmdline) - 1] = '\0';
    entry->create_time.QuadPart = 0;

    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (hProc) {
        FILETIME ftCreate, ftExit, ftKernel, ftUser;
        if (GetProcessTimes(hProc, &ftCreate, &ftExit, &ftKernel, &ftUser)) {
            entry->create_time.LowPart = ftCreate.dwLowDateTime;
            entry->create_time.HighPart = ftCreate.dwHighDateTime;
        }
        char full_path[MAX_PATH];
        DWORD sz = sizeof(full_path);
        if (QueryFullProcessImageNameA(hProc, 0, full_path, &sz)) {
            strncpy(entry->cmdline, full_path, sizeof(entry->cmdline) - 1);
            entry->cmdline[sizeof(entry->cmdline) - 1] = '\0';
        }
        CloseHandle(hProc);
    }
}

static bool bsd_proc_match(const ProcMatchEntry *entry, const char *pattern, regex_t *preg,
                           bool match_full, bool exact, bool ignore_case, bool invert) {
    const char *target = match_full ? entry->cmdline : entry->name;
    bool hit = false;

    if (exact) {
        if (!match_full) {
            if (ignore_case) {
                hit = (_stricmp(entry->name, pattern) == 0);
                if (!hit) {
                    char with_exe[MAX_PATH];
                    snprintf(with_exe, sizeof(with_exe), "%s.exe", pattern);
                    hit = (_stricmp(entry->name, with_exe) == 0);
                }
            } else {
                hit = (strcmp(entry->name, pattern) == 0);
                if (!hit) {
                    char with_exe[MAX_PATH];
                    snprintf(with_exe, sizeof(with_exe), "%s.exe", pattern);
                    hit = (strcmp(entry->name, with_exe) == 0);
                }
            }
        } else {
            if (ignore_case) hit = (_stricmp(target, pattern) == 0);
            else hit = (strcmp(target, pattern) == 0);
        }
    } else if (preg) {
        regmatch_t pm;
        int res = bsd_regexec(preg, target, 1, &pm, 0);
        hit = (res == 0);
    } else {
        if (ignore_case) {
            char t_copy[1024], p_copy[256];
            strncpy(t_copy, target, sizeof(t_copy) - 1);
            strncpy(p_copy, pattern, sizeof(p_copy) - 1);
            t_copy[sizeof(t_copy) - 1] = '\0';
            p_copy[sizeof(p_copy) - 1] = '\0';
            for (char *p = t_copy; *p; p++) *p = (char)tolower((unsigned char)*p);
            for (char *p = p_copy; *p; p++) *p = (char)tolower((unsigned char)*p);
            hit = (strstr(t_copy, p_copy) != NULL);
        } else {
            hit = (strstr(target, pattern) != NULL);
        }
    }

    if (invert) hit = !hit;
    return hit;
}

int cmd_pkill(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) {
        fprintf(stderr, "usage: pkill [-signal] [-f] [-i] [-n] [-o] [-v] [-x] [-c] pattern ...\n");
        return 2;
    }

    int sig = 15; /* SIGTERM default */
    bool match_full = false;
    bool ignore_case = true; /* default case-insensitive on Windows */
    bool newest = false;
    bool oldest = false;
    bool invert = false;
    bool exact = false;
    bool count_only = false;
    bool verbose = false;
    const char *pattern = NULL;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-f") == 0) match_full = true;
        else if (strcmp(arg, "-i") == 0) ignore_case = true;
        else if (strcmp(arg, "-I") == 0) ignore_case = false;
        else if (strcmp(arg, "-n") == 0) { newest = true; oldest = false; }
        else if (strcmp(arg, "-o") == 0) { oldest = true; newest = false; }
        else if (strcmp(arg, "-v") == 0) invert = true;
        else if (strcmp(arg, "-x") == 0) exact = true;
        else if (strcmp(arg, "-c") == 0) count_only = true;
        else if (strcmp(arg, "-echo") == 0 || strcmp(arg, "-l") == 0 || strcmp(arg, "-V") == 0) verbose = true;
        else if (strcmp(arg, "-s") == 0 && i + 1 < argc) {
            i++;
            if (isdigit((unsigned char)argv[i][0])) sig = atoi(argv[i]);
            else {
                for (int s = 0; g_bsd_signals[s].name; s++) {
                    if (_stricmp(argv[i], g_bsd_signals[s].name) == 0) { sig = g_bsd_signals[s].num; break; }
                }
            }
        } else if (arg[0] == '-' && isdigit((unsigned char)arg[1])) {
            sig = atoi(arg + 1);
        } else if (arg[0] == '-' && arg[1] != '\0') {
            const char *sname = arg + 1;
            bool found_sig = false;
            for (int s = 0; g_bsd_signals[s].name; s++) {
                if (_stricmp(sname, g_bsd_signals[s].name) == 0) {
                    sig = g_bsd_signals[s].num;
                    found_sig = true;
                    break;
                }
            }
            if (!found_sig) {
                for (const char *c = arg + 1; *c; c++) {
                    if (*c == 'f') match_full = true;
                    else if (*c == 'i') ignore_case = true;
                    else if (*c == 'I') ignore_case = false;
                    else if (*c == 'n') { newest = true; oldest = false; }
                    else if (*c == 'o') { oldest = true; newest = false; }
                    else if (*c == 'v') invert = true;
                    else if (*c == 'x') exact = true;
                    else if (*c == 'c') count_only = true;
                }
            }
        } else {
            pattern = arg;
        }
    }

    if (!pattern) {
        fprintf(stderr, "pkill: no matching criteria specified\n");
        return 2;
    }

    regex_t reg;
    regex_t *preg = NULL;
    int cflags = REG_EXTENDED;
    if (ignore_case) cflags |= REG_ICASE;
    if (!exact && bsd_regcomp(&reg, pattern, cflags) == 0) {
        preg = &reg;
    }

    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnap == INVALID_HANDLE_VALUE) {
        if (preg) bsd_regfree(preg);
        return 1;
    }

    PROCESSENTRY32 pe;
    pe.dwSize = sizeof(pe);
    DWORD my_pid = GetCurrentProcessId();

    ProcMatchEntry *matches = (ProcMatchEntry *)malloc(2048 * sizeof(ProcMatchEntry));
    int match_count = 0;

    if (matches && Process32First(hSnap, &pe)) {
        do {
            if (pe.th32ProcessID <= 4 || pe.th32ProcessID == my_pid) continue;
            ProcMatchEntry entry;
            bsd_get_proc_info(pe.th32ProcessID, pe.szExeFile, &entry);
            if (bsd_proc_match(&entry, pattern, preg, match_full, exact, ignore_case, invert)) {
                if (match_count < 2048) {
                    matches[match_count++] = entry;
                }
            }
        } while (Process32Next(hSnap, &pe));
    }
    CloseHandle(hSnap);
    if (preg) bsd_regfree(preg);

    if (match_count == 0) {
        free(matches);
        if (count_only) printf("0\n");
        return 1;
    }

    /* Filter newest / oldest */
    int start_idx = 0;
    int end_idx = match_count;
    if (newest) {
        int best = 0;
        for (int i = 1; i < match_count; i++) {
            if (matches[i].create_time.QuadPart > matches[best].create_time.QuadPart) best = i;
        }
        matches[0] = matches[best];
        start_idx = 0;
        end_idx = 1;
    } else if (oldest) {
        int best = 0;
        for (int i = 1; i < match_count; i++) {
            if (matches[i].create_time.QuadPart > 0 &&
                (matches[best].create_time.QuadPart == 0 || matches[i].create_time.QuadPart < matches[best].create_time.QuadPart)) {
                best = i;
            }
        }
        matches[0] = matches[best];
        start_idx = 0;
        end_idx = 1;
    }

    int killed = 0;
    for (int i = start_idx; i < end_idx; i++) {
        DWORD pid = matches[i].pid;
        if (sig == 0) {
            HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (hProc) {
                DWORD exit_code = 0;
                if (GetExitCodeProcess(hProc, &exit_code) && exit_code == STILL_ACTIVE) {
                    killed++;
                }
                CloseHandle(hProc);
            }
            continue;
        } else if (sig == 17) {
            /* SIGSTOP */
            HANDLE hProc = OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, pid);
            if (hProc) {
                typedef LONG (NTAPI *pfnNtSuspendProcess)(HANDLE);
                HMODULE hNtdll = GetModuleHandleA("ntdll.dll");
                pfnNtSuspendProcess pfn = hNtdll ? (pfnNtSuspendProcess)GetProcAddress(hNtdll, "NtSuspendProcess") : NULL;
                if (pfn && pfn(hProc) >= 0) {
                    killed++;
                    if (verbose) printf("stopped %s (pid %lu)\n", matches[i].name, pid);
                }
                CloseHandle(hProc);
            }
        } else if (sig == 19) {
            /* SIGCONT */
            HANDLE hProc = OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, pid);
            if (hProc) {
                typedef LONG (NTAPI *pfnNtResumeProcess)(HANDLE);
                HMODULE hNtdll = GetModuleHandleA("ntdll.dll");
                pfnNtResumeProcess pfn = hNtdll ? (pfnNtResumeProcess)GetProcAddress(hNtdll, "NtResumeProcess") : NULL;
                if (pfn && pfn(hProc) >= 0) {
                    killed++;
                    if (verbose) printf("continued %s (pid %lu)\n", matches[i].name, pid);
                }
                CloseHandle(hProc);
            }
        } else {
            HANDLE hProc = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
            if (hProc) {
                if (TerminateProcess(hProc, (UINT)sig)) {
                    killed++;
                    if (verbose) printf("killed %s (pid %lu)\n", matches[i].name, pid);
                }
                CloseHandle(hProc);
            }
        }
    }

    free(matches);
    if (count_only) printf("%d\n", killed);
    fflush(stdout);
    return (killed > 0) ? 0 : 1;
}

/* ========================================================================= */
/*                                4. PGREP                                   */
/* ========================================================================= */

int cmd_pgrep(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) {
        fprintf(stderr, "usage: pgrep [-a] [-c] [-d delim] [-f] [-i] [-l] [-n] [-o] [-v] [-x] pattern\n");
        return 2;
    }

    bool count_only = false;
    bool list_names = false;
    bool list_full = false;
    bool match_full = false;
    bool ignore_case = true;
    bool newest = false;
    bool oldest = false;
    bool invert = false;
    bool exact = false;
    const char *delim = "\n";
    const char *pattern = NULL;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-c") == 0) count_only = true;
        else if (strcmp(arg, "-l") == 0) list_names = true;
        else if (strcmp(arg, "-a") == 0) { list_full = true; list_names = true; }
        else if (strcmp(arg, "-f") == 0) match_full = true;
        else if (strcmp(arg, "-i") == 0) ignore_case = true;
        else if (strcmp(arg, "-I") == 0) ignore_case = false;
        else if (strcmp(arg, "-n") == 0) { newest = true; oldest = false; }
        else if (strcmp(arg, "-o") == 0) { oldest = true; newest = false; }
        else if (strcmp(arg, "-v") == 0) invert = true;
        else if (strcmp(arg, "-x") == 0) exact = true;
        else if (strcmp(arg, "-d") == 0 && i + 1 < argc) { delim = argv[++i]; }
        else if (arg[0] == '-' && arg[1] != '\0') {
            for (const char *c = arg + 1; *c; c++) {
                if (*c == 'c') count_only = true;
                else if (*c == 'l') list_names = true;
                else if (*c == 'a') { list_full = true; list_names = true; }
                else if (*c == 'f') match_full = true;
                else if (*c == 'i') ignore_case = true;
                else if (*c == 'I') ignore_case = false;
                else if (*c == 'n') { newest = true; oldest = false; }
                else if (*c == 'o') { oldest = true; newest = false; }
                else if (*c == 'v') invert = true;
                else if (*c == 'x') exact = true;
            }
        } else {
            pattern = arg;
        }
    }

    if (!pattern) {
        fprintf(stderr, "pgrep: no matching criteria specified\n");
        return 2;
    }

    regex_t reg;
    regex_t *preg = NULL;
    int cflags = REG_EXTENDED;
    if (ignore_case) cflags |= REG_ICASE;
    if (!exact && bsd_regcomp(&reg, pattern, cflags) == 0) {
        preg = &reg;
    }

    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnap == INVALID_HANDLE_VALUE) {
        if (preg) bsd_regfree(preg);
        return 1;
    }

    PROCESSENTRY32 pe;
    pe.dwSize = sizeof(pe);

    ProcMatchEntry *matches = (ProcMatchEntry *)malloc(2048 * sizeof(ProcMatchEntry));
    int match_count = 0;

    if (matches && Process32First(hSnap, &pe)) {
        do {
            if (pe.th32ProcessID <= 4) continue;
            ProcMatchEntry entry;
            bsd_get_proc_info(pe.th32ProcessID, pe.szExeFile, &entry);
            if (bsd_proc_match(&entry, pattern, preg, match_full, exact, ignore_case, invert)) {
                if (match_count < 2048) {
                    matches[match_count++] = entry;
                }
            }
        } while (Process32Next(hSnap, &pe));
    }
    CloseHandle(hSnap);
    if (preg) bsd_regfree(preg);

    if (match_count == 0) {
        free(matches);
        if (count_only) printf("0\n");
        return 1;
    }

    int start_idx = 0;
    int end_idx = match_count;
    if (newest) {
        int best = 0;
        for (int i = 1; i < match_count; i++) {
            if (matches[i].create_time.QuadPart > matches[best].create_time.QuadPart) best = i;
        }
        matches[0] = matches[best];
        start_idx = 0;
        end_idx = 1;
    } else if (oldest) {
        int best = 0;
        for (int i = 1; i < match_count; i++) {
            if (matches[i].create_time.QuadPart > 0 &&
                (matches[best].create_time.QuadPart == 0 || matches[i].create_time.QuadPart < matches[best].create_time.QuadPart)) {
                best = i;
            }
        }
        matches[0] = matches[best];
        start_idx = 0;
        end_idx = 1;
    }

    if (count_only) {
        printf("%d\n", end_idx - start_idx);
    } else {
        for (int i = start_idx; i < end_idx; i++) {
            if (list_full) {
                printf("%lu %s", matches[i].pid, matches[i].cmdline);
            } else if (list_names) {
                printf("%lu %s", matches[i].pid, matches[i].name);
            } else {
                printf("%lu", matches[i].pid);
            }
            if (i < end_idx - 1) {
                printf("%s", delim);
            } else {
                printf("\n");
            }
        }
    }

    free(matches);
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                                5. TIME                                    */
/* ========================================================================= */

int cmd_time(Shell *self, int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: time [-p | -l] utility [argument ...]\n");
        return 1;
    }

    bool posix_fmt = false;
    int idx = 1;
    if (strcmp(argv[idx], "-p") == 0) { posix_fmt = true; idx++; }
    else if (strcmp(argv[idx], "-l") == 0) { idx++; }

    if (idx >= argc) return 0;

    char cmdline[NTZSH_MAX_INPUT] = {0};
    size_t clen = 0;
    for (int i = idx; i < argc; i++) {
        if (!bsd_append_shell_arg(cmdline, sizeof(cmdline), &clen, argv[i], i > idx)) break;
    }

    LARGE_INTEGER freq, t_start, t_end;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t_start);

    FILETIME ftKStart, ftUStart, ftDummy;
    GetProcessTimes(GetCurrentProcess(), &ftDummy, &ftDummy, &ftKStart, &ftUStart);

    int ret = self->vptr->execute_line(self, cmdline);

    QueryPerformanceCounter(&t_end);
    FILETIME ftKEnd, ftUEnd;
    GetProcessTimes(GetCurrentProcess(), &ftDummy, &ftDummy, &ftKEnd, &ftUEnd);

    double real_sec = (double)(t_end.QuadPart - t_start.QuadPart) / (double)freq.QuadPart;

    ULARGE_INTEGER ks, ke, us, ue;
    ks.LowPart = ftKStart.dwLowDateTime; ks.HighPart = ftKStart.dwHighDateTime;
    ke.LowPart = ftKEnd.dwLowDateTime; ke.HighPart = ftKEnd.dwHighDateTime;
    us.LowPart = ftUStart.dwLowDateTime; us.HighPart = ftUStart.dwHighDateTime;
    ue.LowPart = ftUEnd.dwLowDateTime; ue.HighPart = ftUEnd.dwHighDateTime;

    double sys_sec = (double)(ke.QuadPart - ks.QuadPart) / 10000000.0;
    double user_sec = (double)(ue.QuadPart - us.QuadPart) / 10000000.0;

    if (posix_fmt) {
        fprintf(stderr, "real %10.2f\nuser %10.2f\nsys  %10.2f\n", real_sec, user_sec, sys_sec);
    } else {
        fprintf(stderr, "\n        %7.2f real         %7.2f user         %7.2f sys\n", real_sec, user_sec, sys_sec);
    }

    return ret;
}

/* ========================================================================= */
/*                                6. TIMEOUT                                 */
/* ========================================================================= */

int cmd_timeout(Shell *self, int argc, char **argv) {
    /* Check Windows CMD / Batch style: timeout [/t] sec [/nobreak] */
    bool is_cmd_style = false;
    for (int i = 1; i < argc; i++) {
        if (_strnicmp(argv[i], "/T", 2) == 0 || _stricmp(argv[i], "/NOBREAK") == 0 || _stricmp(argv[i], "/?") == 0) {
            is_cmd_style = true;
            break;
        }
    }
    if (!is_cmd_style && argc == 2) {
        char *endptr = NULL;
        (void)strtod(argv[1], &endptr);
        if (endptr && (*endptr == '\0' || *endptr == 's' || *endptr == 'm' || *endptr == 'h')) {
            is_cmd_style = true;
        }
    }

    if (is_cmd_style) {
        int timeout_sec = -1;
        bool nobreak = false;
        for (int i = 1; i < argc; i++) {
            char *arg = argv[i];
            if (_strnicmp(arg, "/T:", 3) == 0) {
                timeout_sec = atoi(arg + 3);
            } else if (_stricmp(arg, "/T") == 0 && i + 1 < argc) {
                timeout_sec = atoi(argv[++i]);
            } else if (_stricmp(arg, "/NOBREAK") == 0) {
                nobreak = true;
            } else if (_stricmp(arg, "/?") == 0) {
                printf("TIMEOUT [/T] timeout [/NOBREAK]\n\n"
                       "Description:\n"
                       "    This utility accepts a timeout parameter to wait for the specified\n"
                       "    period of time (in seconds) or until any key is pressed.\n\n"
                       "Parameter List:\n"
                       "    /T        timeout       Specifies the number of seconds to wait (-1 to 99999).\n"
                       "    /NOBREAK                Ignore user keystrokes (wait specified time only).\n"
                       "    /?                      Displays this help message.\n");
                return 0;
            } else if (arg[0] != '/' && timeout_sec == -1) {
                char *endp = NULL;
                double val = strtod(arg, &endp);
                if (endp && (*endp == 'm' || *endp == 'M')) val *= 60.0;
                else if (endp && (*endp == 'h' || *endp == 'H')) val *= 3600.0;
                if (val > 99999.0) timeout_sec = 100000;
                else if (val < -1.0) timeout_sec = -2;
                else timeout_sec = (int)val;
            }
        }

        if (timeout_sec < -1 || timeout_sec > 99999) {
            fprintf(stderr, "ERROR: Invalid timeout value. Valid range is -1 to 99999.\n");
            return 1;
        }

        if (timeout_sec == 0) return 0;

        while (_kbhit()) (void)_getch();

        if (timeout_sec == -1) {
            printf("Waiting indefinitely, press CTRL+C to quit ...\n");
            fflush(stdout);
            while (1) {
                if (!nobreak && _kbhit()) {
                    (void)_getch();
                    break;
                }
                Sleep(100);
            }
            return 0;
        }

        for (int rem = timeout_sec; rem > 0; rem--) {
            if (nobreak) {
                printf("\rWaiting for %d seconds, press CTRL+C to quit ... ", rem);
            } else {
                printf("\rWaiting for %d seconds, press a key to continue ... ", rem);
            }
            fflush(stdout);

            DWORD start_tick = GetTickCount();
            while (GetTickCount() - start_tick < 1000) {
                if (!nobreak && _kbhit()) {
                    (void)_getch();
                    printf("\n");
                    fflush(stdout);
                    return 0;
                }
                Sleep(50);
            }
        }
        printf("\n");
        fflush(stdout);
        return 0;
    }

    if (argc < 3) {
        fprintf(stderr, "usage: timeout [--signal=sig] duration command [args...]\n");
        return 1;
    }

    int idx = 1;
    if (strcmp(argv[idx], "-s") == 0 || strcmp(argv[idx], "--signal") == 0) {
        idx += 2;
    } else if (strncmp(argv[idx], "-s", 2) == 0 || strncmp(argv[idx], "--signal=", 9) == 0) {
        idx++;
    }

    if (idx >= argc) return 1;

    double sec = strtod(argv[idx], NULL);
    size_t dlen = strlen(argv[idx]);
    if (dlen > 0) {
        char u = argv[idx][dlen - 1];
        if (u == 'm') sec *= 60.0;
        else if (u == 'h') sec *= 3600.0;
        else if (u == 'd') sec *= 86400.0;
    }
    idx++;

    if (idx >= argc) return 1;

    if (!(sec >= 0.0 && sec <= 1e18)) sec = (sec > 1e18) ? 1e18 : 0.0;
    double ms_d = sec * 1000.0;
    DWORD timeout_ms = (ms_d >= (double)(INFINITE - 1)) ? (INFINITE - 1) : (DWORD)ms_d;

    char cmdline[NTZSH_MAX_INPUT] = {0};
    size_t clen = 0;
    for (int i = idx; i < argc; i++) {
        if (!bsd_append_shell_arg(cmdline, sizeof(cmdline), &clen, argv[i], i > idx)) break;
    }

    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    memset(&pi, 0, sizeof(pi));

    if (!CreateProcessA(NULL, cmdline, NULL, NULL, TRUE, 0, NULL, self->cwd, &si, &pi)) {
        /* Run via shell built-in dispatch directly */
        return self->vptr->execute_line(self, cmdline);
    }

    DWORD wait_res = WaitForSingleObject(pi.hProcess, timeout_ms);
    if (wait_res == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 124);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        return 124;
    }

    DWORD exit_code = 0;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return (int)exit_code;
}

/* ========================================================================= */
/*                                8. TOP                                     */
/* ========================================================================= */

typedef struct TopProcEntry {
    DWORD pid;
    char name[MAX_PATH];
    char user[32];
    double cpu_pct;
    double mem_pct;
    unsigned long long vsz_kb;
    unsigned long long rss_kb;
    unsigned long long cpu_time_100ns;
    DWORD threads;
    char stat[4];
} TopProcEntry;

typedef struct PrevProcSample {
    DWORD pid;
    unsigned long long cpu_time_100ns;
} PrevProcSample;

typedef enum TopSortMode {
    TOP_SORT_CPU = 0,
    TOP_SORT_MEM,
    TOP_SORT_TIME,
    TOP_SORT_PID
} TopSortMode;

static inline unsigned long long top_filetime_to_ull(const FILETIME *ft) {
    ULARGE_INTEGER li;
    li.LowPart = ft->dwLowDateTime;
    li.HighPart = ft->dwHighDateTime;
    return li.QuadPart;
}

static int cmp_top_cpu_desc(const void *a, const void *b) {
    const TopProcEntry *pa = (const TopProcEntry *)a;
    const TopProcEntry *pb = (const TopProcEntry *)b;
    double diff = pb->cpu_pct - pa->cpu_pct;
    if (diff > 0.05) return 1;
    if (diff < -0.05) return -1;
    if (pb->cpu_time_100ns > pa->cpu_time_100ns) return 1;
    if (pb->cpu_time_100ns < pa->cpu_time_100ns) return -1;
    return (int)pa->pid - (int)pb->pid;
}

static int cmp_top_cpu_asc(const void *a, const void *b) {
    return -cmp_top_cpu_desc(a, b);
}

static int cmp_top_mem_desc(const void *a, const void *b) {
    const TopProcEntry *pa = (const TopProcEntry *)a;
    const TopProcEntry *pb = (const TopProcEntry *)b;
    if (pb->rss_kb > pa->rss_kb) return 1;
    if (pb->rss_kb < pa->rss_kb) return -1;
    return (int)pa->pid - (int)pb->pid;
}

static int cmp_top_mem_asc(const void *a, const void *b) {
    return -cmp_top_mem_desc(a, b);
}

static int cmp_top_time_desc(const void *a, const void *b) {
    const TopProcEntry *pa = (const TopProcEntry *)a;
    const TopProcEntry *pb = (const TopProcEntry *)b;
    if (pb->cpu_time_100ns > pa->cpu_time_100ns) return 1;
    if (pb->cpu_time_100ns < pa->cpu_time_100ns) return -1;
    return (int)pa->pid - (int)pb->pid;
}

static int cmp_top_time_asc(const void *a, const void *b) {
    return -cmp_top_time_desc(a, b);
}

static int cmp_top_pid_asc(const void *a, const void *b) {
    const TopProcEntry *pa = (const TopProcEntry *)a;
    const TopProcEntry *pb = (const TopProcEntry *)b;
    return (pa->pid > pb->pid) - (pa->pid < pb->pid);
}

static int cmp_top_pid_desc(const void *a, const void *b) {
    return -cmp_top_pid_asc(a, b);
}

static void top_get_user(HANDLE hProc, DWORD pid, char *out_user, size_t max_len) {
    if (pid <= 4) {
        strncpy(out_user, "SYSTEM", max_len - 1);
        out_user[max_len - 1] = '\0';
        return;
    }
    static char s_curr_user[64] = {0};
    if (!s_curr_user[0]) {
        DWORD ulen = sizeof(s_curr_user);
        if (!GetUserNameA(s_curr_user, &ulen)) strcpy(s_curr_user, "user");
    }
    if (!hProc) {
        strncpy(out_user, "SYSTEM", max_len - 1);
        out_user[max_len - 1] = '\0';
        return;
    }
    HANDLE hToken = NULL;
    if (OpenProcessToken(hProc, TOKEN_QUERY, &hToken)) {
        BYTE buf[512];
        DWORD len = 0;
        if (GetTokenInformation(hToken, TokenUser, buf, sizeof(buf), &len)) {
            PTOKEN_USER ptu = (PTOKEN_USER)buf;
            char name[64] = {0};
            DWORD nlen = sizeof(name);
            char dom[64] = {0};
            DWORD dlen = sizeof(dom);
            SID_NAME_USE use;
            if (LookupAccountSidA(NULL, ptu->User.Sid, name, &nlen, dom, &dlen, &use)) {
                strncpy(out_user, name, max_len - 1);
                out_user[max_len - 1] = '\0';
                CloseHandle(hToken);
                return;
            }
        }
        CloseHandle(hToken);
        strncpy(out_user, s_curr_user, max_len - 1);
        out_user[max_len - 1] = '\0';
        return;
    }
    strncpy(out_user, "SYSTEM", max_len - 1);
    out_user[max_len - 1] = '\0';
}

static void top_show_help_overlay(int rows, int cols) {
    (void)cols;
    printf("\x1b[H\x1b[2J");
    printf("\x1b[1;36mHelp for Interactive Commands - top\x1b[0m\n\n");
    printf("  \x1b[1;33mq\x1b[0m or \x1b[1;33mEsc\x1b[0m   Quit top\n");
    printf("  \x1b[1;33mP\x1b[0m          Sort processes by %%CPU usage (default)\n");
    printf("  \x1b[1;33mM\x1b[0m          Sort processes by %%MEM (Resident Set Size)\n");
    printf("  \x1b[1;33mT\x1b[0m          Sort processes by cumulative CPU time (TIME+)\n");
    printf("  \x1b[1;33mN\x1b[0m          Sort processes by PID\n");
    printf("  \x1b[1;33mR\x1b[0m          Toggle sort order (ascending / descending)\n");
    printf("  \x1b[1;33mk\x1b[0m          Terminate / kill a process by PID\n");
    printf("  \x1b[1;33ms\x1b[0m or \x1b[1;33md\x1b[0m     Change refresh delay interval\n");
    printf("  \x1b[1;33mSpace\x1b[0m      Force immediate screen refresh\n");
    printf("  \x1b[1;33mh\x1b[0m or \x1b[1;33m?\x1b[0m      Display this help screen\n\n");
    printf("\x1b[7m Press any key to return to top... \x1b[0m\n");
    fflush(stdout);
    (void)_getch();
}

int cmd_top(Shell *self, int argc, char **argv) {
    (void)self;
    double delay_sec = 2.0;
    int max_iterations = -1; /* infinite by default */
    bool batch_mode = false;
    DWORD filter_pid = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-b") == 0) {
            batch_mode = true;
        } else if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            printf("usage: top [-b] [-d delay] [-n iter] [-p pid] [-h]\n\n"
                   "Real-time system process and resource monitor.\n"
                   "  -b        Batch mode: sequential plain-text output (ideal for scripts/pipes)\n"
                   "  -d delay  Delay between screen updates in seconds (default: 2.0)\n"
                   "  -n iter   Number of iterations before automatically exiting\n"
                   "  -p pid    Monitor only the specified process ID\n"
                   "  -h        Display this help message and exit\n");
            return 0;
        } else if (strcmp(arg, "-d") == 0 && i + 1 < argc) {
            delay_sec = atof(argv[++i]);
            if (delay_sec < 0.1) delay_sec = 0.1;
        } else if (strcmp(arg, "-n") == 0 && i + 1 < argc) {
            max_iterations = atoi(argv[++i]);
            if (max_iterations < 1) max_iterations = 1;
        } else if (strcmp(arg, "-p") == 0 && i + 1 < argc) {
            filter_pid = (DWORD)strtoul(argv[++i], NULL, 10);
        } else if (arg[0] == '-') {
            for (int c = 1; arg[c]; c++) {
                if (arg[c] == 'b') batch_mode = true;
                else if (arg[c] == 'h') {
                    cmd_top(self, 2, (char*[]){"top", "-h"});
                    return 0;
                }
            }
        }
    }

    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    bool is_tty = (_isatty(_fileno(stdout)) != 0);
    if (!is_tty) batch_mode = true;

    DWORD orig_out_mode = 0;
    if (is_tty && !batch_mode) {
        GetConsoleMode(hOut, &orig_out_mode);
        SetConsoleMode(hOut, orig_out_mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING | ENABLE_PROCESSED_OUTPUT);
        /* Enter alternate screen buffer, hide cursor, clear screen */
        printf("\x1b[?1049h\x1b[H\x1b[2J\x1b[?25l");
        fflush(stdout);
    }

    SYSTEM_INFO sys_info;
    GetSystemInfo(&sys_info);
    DWORD num_cpus = sys_info.dwNumberOfProcessors;
    if (num_cpus < 1) num_cpus = 1;

    TopSortMode sort_mode = TOP_SORT_CPU;
    bool sort_desc = true;
    char status_msg[128] = {0};

    /* Baseline times for CPU calculation */
    FILETIME prev_ft_idle, prev_ft_kernel, prev_ft_user;
    GetSystemTimes(&prev_ft_idle, &prev_ft_kernel, &prev_ft_user);

    PrevProcSample *prev_samples = NULL;
    size_t prev_samples_count = 0;

    /* Pre-sample snapshot of process CPU times */
    HANDLE hSnapInit = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnapInit != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32 pe;
        pe.dwSize = sizeof(pe);
        size_t cap = 256;
        prev_samples = (PrevProcSample *)malloc(cap * sizeof(PrevProcSample));
        if (prev_samples && Process32First(hSnapInit, &pe)) {
            do {
                if (pe.th32ProcessID == 0) continue;
                HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
                unsigned long long ctime = 0;
                if (hProc) {
                    FILETIME ftC, ftE, ftK, ftU;
                    if (GetProcessTimes(hProc, &ftC, &ftE, &ftK, &ftU)) {
                        ctime = top_filetime_to_ull(&ftK) + top_filetime_to_ull(&ftU);
                    }
                    CloseHandle(hProc);
                }
                if (prev_samples_count >= cap) {
                    size_t new_cap = cap * 2;
                    PrevProcSample *n = (PrevProcSample *)realloc(prev_samples, new_cap * sizeof(PrevProcSample));
                    if (n) {
                        prev_samples = n;
                        cap = new_cap;
                    }
                }
                if (prev_samples_count < cap) {
                    prev_samples[prev_samples_count].pid = pe.th32ProcessID;
                    prev_samples[prev_samples_count].cpu_time_100ns = ctime;
                    prev_samples_count++;
                }
            } while (Process32Next(hSnapInit, &pe));
        }
        CloseHandle(hSnapInit);
    }

    /* Small 150ms sleep on first frame so CPU deltas are non-zero immediately */
    Sleep(150);

    int iteration = 0;
    int exit_code = 0;

    while (max_iterations < 0 || iteration < max_iterations) {
        iteration++;

        /* 1. System Times & CPU deltas */
        FILETIME curr_ft_idle, curr_ft_kernel, curr_ft_user;
        GetSystemTimes(&curr_ft_idle, &curr_ft_kernel, &curr_ft_user);

        unsigned long long idle_delta = top_filetime_to_ull(&curr_ft_idle) - top_filetime_to_ull(&prev_ft_idle);
        unsigned long long kernel_delta = top_filetime_to_ull(&curr_ft_kernel) - top_filetime_to_ull(&prev_ft_kernel);
        unsigned long long user_delta = top_filetime_to_ull(&curr_ft_user) - top_filetime_to_ull(&prev_ft_user);

        prev_ft_idle = curr_ft_idle;
        prev_ft_kernel = curr_ft_kernel;
        prev_ft_user = curr_ft_user;

        unsigned long long sys_delta = (kernel_delta > idle_delta) ? (kernel_delta - idle_delta) : 0;
        unsigned long long total_sys_delta = sys_delta + user_delta + idle_delta;

        double pct_user = total_sys_delta > 0 ? (100.0 * (double)user_delta / (double)total_sys_delta) : 0.0;
        double pct_sys  = total_sys_delta > 0 ? (100.0 * (double)sys_delta  / (double)total_sys_delta) : 0.0;
        double pct_idle = total_sys_delta > 0 ? (100.0 * (double)idle_delta / (double)total_sys_delta) : 100.0;

        /* 2. System Memory */
        MEMORYSTATUSEX ms;
        ms.dwLength = sizeof(ms);
        GlobalMemoryStatusEx(&ms);

        double total_phys_mb = (double)ms.ullTotalPhys / (1024.0 * 1024.0);
        double avail_phys_mb = (double)ms.ullAvailPhys / (1024.0 * 1024.0);
        double used_phys_mb  = total_phys_mb - avail_phys_mb;
        double total_page_mb = (double)ms.ullTotalPageFile / (1024.0 * 1024.0);
        double avail_page_mb = (double)ms.ullAvailPageFile / (1024.0 * 1024.0);
        double used_page_mb  = total_page_mb - avail_page_mb;

        /* 3. Enumerate Processes */
        HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        TopProcEntry *entries = NULL;
        size_t entries_count = 0;
        size_t entries_cap = 256;
        entries = (TopProcEntry *)malloc(entries_cap * sizeof(TopProcEntry));

        PrevProcSample *new_samples = (PrevProcSample *)malloc(entries_cap * sizeof(PrevProcSample));
        size_t new_samples_count = 0;

        DWORD running_count = 0;
        DWORD sleeping_count = 0;

        if (hSnap != INVALID_HANDLE_VALUE && entries) {
            PROCESSENTRY32 pe;
            pe.dwSize = sizeof(pe);

            if (Process32First(hSnap, &pe)) {
                do {
                    if (pe.th32ProcessID == 0) continue;
                    if (filter_pid != 0 && pe.th32ProcessID != filter_pid) continue;

                    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, pe.th32ProcessID);
                    if (!hProc) {
                        hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
                    }

                    unsigned long long cpu_time = 0;
                    if (hProc) {
                        FILETIME ftC, ftE, ftK, ftU;
                        if (GetProcessTimes(hProc, &ftC, &ftE, &ftK, &ftU)) {
                            cpu_time = top_filetime_to_ull(&ftK) + top_filetime_to_ull(&ftU);
                        }
                    }

                    /* Match with previous sample to compute delta */
                    unsigned long long prev_proc_time = 0;
                    bool has_prev = false;
                    if (prev_samples) {
                        for (size_t s = 0; s < prev_samples_count; s++) {
                            if (prev_samples[s].pid == pe.th32ProcessID) {
                                prev_proc_time = prev_samples[s].cpu_time_100ns;
                                has_prev = true;
                                break;
                            }
                        }
                    }

                    unsigned long long delta_proc = 0;
                    if (has_prev && cpu_time >= prev_proc_time) {
                        delta_proc = cpu_time - prev_proc_time;
                    }

                    double proc_cpu = 0.0;
                    if (total_sys_delta > 0 && delta_proc > 0) {
                        /* Standard top formula: process time / (total sys time / num cpus) * 100 */
                        proc_cpu = ((double)delta_proc / (double)total_sys_delta) * 100.0 * (double)num_cpus;
                    }

                    unsigned long long rss = 0;
                    unsigned long long vsz = 0;
                    if (hProc) {
                        PROCESS_MEMORY_COUNTERS_EX pmc;
                        if (GetProcessMemoryInfo(hProc, (PROCESS_MEMORY_COUNTERS *)&pmc, sizeof(pmc))) {
                            rss = pmc.WorkingSetSize / 1024ULL;
                            vsz = pmc.PrivateUsage / 1024ULL;
                        }
                    }

                    double proc_mem = (ms.ullTotalPhys > 0) ? (100.0 * (double)(rss * 1024ULL) / (double)ms.ullTotalPhys) : 0.0;

                    if (proc_cpu > 0.2) running_count++;
                    else sleeping_count++;

                    /* Record into entries */
                    if (entries_count >= entries_cap) {
                        size_t new_cap = entries_cap * 2;
                        TopProcEntry *ne = (TopProcEntry *)realloc(entries, new_cap * sizeof(TopProcEntry));
                        PrevProcSample *ns = ne ? (PrevProcSample *)realloc(new_samples, new_cap * sizeof(PrevProcSample)) : NULL;
                        if (ne && ns) {
                            entries = ne;
                            new_samples = ns;
                            entries_cap = new_cap;
                        } else {
                            if (ne) entries = ne;
                            if (ns) new_samples = ns;
                        }
                    }

                    if (entries_count < entries_cap) {
                        TopProcEntry *e = &entries[entries_count++];
                        e->pid = pe.th32ProcessID;
                        strncpy(e->name, pe.szExeFile, sizeof(e->name) - 1);
                        e->name[sizeof(e->name) - 1] = '\0';
                        top_get_user(hProc, pe.th32ProcessID, e->user, sizeof(e->user));
                        e->cpu_pct = proc_cpu;
                        e->mem_pct = proc_mem;
                        e->vsz_kb = vsz;
                        e->rss_kb = rss;
                        e->cpu_time_100ns = cpu_time;
                        e->threads = pe.cntThreads;
                        strcpy(e->stat, (proc_cpu > 0.2) ? "R" : "S");
                    }

                    if (new_samples && new_samples_count < entries_cap) {
                        new_samples[new_samples_count].pid = pe.th32ProcessID;
                        new_samples[new_samples_count].cpu_time_100ns = cpu_time;
                        new_samples_count++;
                    }

                    if (hProc) CloseHandle(hProc);
                } while (Process32Next(hSnap, &pe));
            }
            CloseHandle(hSnap);
        }

        /* Update prev_samples table */
        if (prev_samples) free(prev_samples);
        prev_samples = new_samples;
        prev_samples_count = new_samples_count;

        /* 4. Sort entries */
        if (entries && entries_count > 1) {
            switch (sort_mode) {
                case TOP_SORT_CPU:
                    qsort(entries, entries_count, sizeof(TopProcEntry), sort_desc ? cmp_top_cpu_desc : cmp_top_cpu_asc);
                    break;
                case TOP_SORT_MEM:
                    qsort(entries, entries_count, sizeof(TopProcEntry), sort_desc ? cmp_top_mem_desc : cmp_top_mem_asc);
                    break;
                case TOP_SORT_TIME:
                    qsort(entries, entries_count, sizeof(TopProcEntry), sort_desc ? cmp_top_time_desc : cmp_top_time_asc);
                    break;
                case TOP_SORT_PID:
                    qsort(entries, entries_count, sizeof(TopProcEntry), sort_desc ? cmp_top_pid_asc : cmp_top_pid_desc);
                    break;
            }
        }

        /* 5. Terminal Dimensions */
        int term_rows = 24;
        int term_cols = 80;
        if (is_tty) {
            CONSOLE_SCREEN_BUFFER_INFO csbi;
            if (GetConsoleScreenBufferInfo(hOut, &csbi)) {
                term_rows = csbi.srWindow.Bottom - csbi.srWindow.Top + 1;
                term_cols = csbi.srWindow.Right - csbi.srWindow.Left + 1;
            }
        }

        /* 6. Render Screen */
        time_t t_now = time(NULL);
        struct tm *tm_now = localtime(&t_now);
        char time_str[16] = {0};
        if (tm_now) strftime(time_str, sizeof(time_str), "%H:%M:%S", tm_now);

        ULONGLONG up_ms = GetTickCount64();
        unsigned long up_sec = (unsigned long)(up_ms / 1000ULL);
        unsigned long up_days = up_sec / 86400UL;
        unsigned long up_hours = (up_sec % 86400UL) / 3600UL;
        unsigned long up_mins = (up_sec % 3600UL) / 60UL;

        double load_est = (100.0 - pct_idle) / 100.0 * (double)num_cpus;

        int fixed_cols = 60;
        int cmd_width = term_cols - fixed_cols - 1;
        if (cmd_width < 8) cmd_width = 8;

        if (batch_mode) {
            /* Plain sequential output for pipes/scripts */
            if (up_days > 0) {
                printf("top - %s up %lu days, %2lu:%02lu,  1 user,  load average: %.2f, %.2f, %.2f\n",
                       time_str, up_days, up_hours, up_mins, load_est, load_est, load_est);
            } else {
                printf("top - %s up  %2lu:%02lu,  1 user,  load average: %.2f, %.2f, %.2f\n",
                       time_str, up_hours, up_mins, load_est, load_est, load_est);
            }
            printf("Tasks: %4u total, %3u running, %3u sleeping,   0 stopped\n",
                   (unsigned)entries_count, (unsigned)running_count, (unsigned)sleeping_count);
            printf("%%Cpu(s): %4.1f us, %4.1f sy,  0.0 ni, %4.1f id,  0.0 wa,  0.0 hi,  0.0 si\n",
                   pct_user, pct_sys, pct_idle);
            printf("MiB Mem : %8.1f total, %8.1f free, %8.1f used, %8.1f buff/cache\n",
                   total_phys_mb, avail_phys_mb, used_phys_mb, 0.0);
            printf("MiB Swap: %8.1f total, %8.1f free, %8.1f used. %8.1f avail Mem\n",
                   total_page_mb, avail_page_mb, used_page_mb, avail_phys_mb);
            printf("%6s %-8.8s %5s %5s %8s %8s %-4s %9s %s\n",
                   "PID", "USER", "%CPU", "%MEM", "VSZ(KB)", "RSS(KB)", "STAT", "TIME+", "COMMAND");

            int max_batch_rows = 30;
            for (int r = 0; r < max_batch_rows && (size_t)r < entries_count; r++) {
                TopProcEntry *e = &entries[r];
                unsigned long long total_cs = e->cpu_time_100ns / 100000ULL;
                unsigned long long total_s = total_cs / 100ULL;
                unsigned long min = (unsigned long)(total_s / 60ULL);
                unsigned long sec = (unsigned long)(total_s % 60ULL);
                unsigned long cs  = (unsigned long)(total_cs % 100ULL);
                char tstr[32];
                snprintf(tstr, sizeof(tstr), "%3lu:%02lu.%02lu", min, sec, cs);

                printf("%6lu %-8.8s %5.1f %5.1f %8llu %8llu %-4s %9s %s\n",
                       e->pid, e->user, e->cpu_pct, e->mem_pct, e->vsz_kb, e->rss_kb, e->stat, tstr, e->name);
            }
            fflush(stdout);
        } else {
            /* Interactive mode: single-buffer atomic write to eliminate flicker and scrolling */
            const size_t frame_cap = 65536;
            char *frame_buf = (char *)malloc(frame_cap);
            if (!frame_buf) {
                free(entries);
                goto cleanup_top;
            }
            int fpos = 0;

            #define TOP_APPEND(...) do { \
                if (fpos < (int)frame_cap - 1) { \
                    int _n = snprintf(frame_buf + fpos, frame_cap - (size_t)fpos, __VA_ARGS__); \
                    if (_n > 0) { \
                        if (_n < (int)frame_cap - fpos) fpos += _n; \
                        else fpos = (int)frame_cap - 1; \
                    } \
                } \
            } while (0)

            /* Line 1: Summary */
            if (up_days > 0) {
                TOP_APPEND("\x1b[1;1Htop - %s up %lu days, %2lu:%02lu,  1 user,  load average: %.2f, %.2f, %.2f\x1b[K",
                           time_str, up_days, up_hours, up_mins, load_est, load_est, load_est);
            } else {
                TOP_APPEND("\x1b[1;1Htop - %s up  %2lu:%02lu,  1 user,  load average: %.2f, %.2f, %.2f\x1b[K",
                           time_str, up_hours, up_mins, load_est, load_est, load_est);
            }

            /* Line 2: Tasks */
            TOP_APPEND("\x1b[2;1HTasks: %4u total, %3u running, %3u sleeping,   0 stopped\x1b[K",
                       (unsigned)entries_count, (unsigned)running_count, (unsigned)sleeping_count);

            /* Line 3: CPU States */
            TOP_APPEND("\x1b[3;1H%%Cpu(s): %4.1f us, %4.1f sy,  0.0 ni, %4.1f id,  0.0 wa,  0.0 hi,  0.0 si\x1b[K",
                       pct_user, pct_sys, pct_idle);

            /* Line 4: Memory */
            TOP_APPEND("\x1b[4;1HMiB Mem : %8.1f total, %8.1f free, %8.1f used, %8.1f buff/cache\x1b[K",
                       total_phys_mb, avail_phys_mb, used_phys_mb, 0.0);

            /* Line 5: Swap / Pagefile */
            TOP_APPEND("\x1b[5;1HMiB Swap: %8.1f total, %8.1f free, %8.1f used. %8.1f avail Mem\x1b[K",
                       total_page_mb, avail_page_mb, used_page_mb, avail_phys_mb);

            /* Line 6: Status / Interactive prompt */
            const char *sort_label = "CPU";
            if (sort_mode == TOP_SORT_MEM) sort_label = "MEM";
            else if (sort_mode == TOP_SORT_TIME) sort_label = "TIME+";
            else if (sort_mode == TOP_SORT_PID) sort_label = "PID";

            if (status_msg[0] != '\0') {
                TOP_APPEND("\x1b[6;1H\x1b[1;32m%s\x1b[0m\x1b[K", status_msg);
                status_msg[0] = '\0';
            } else {
                TOP_APPEND("\x1b[6;1H\x1b[90mSort: %s (%s) | Keys: q=Quit, P=CPU, M=Mem, T=Time, N=PID, k=Kill, s=Delay, h=Help\x1b[0m\x1b[K",
                           sort_label, sort_desc ? "desc" : "asc");
            }

            /* Line 7: Table Header */
            TOP_APPEND("\x1b[7;1H\x1b[7m%6s %-8.8s %5s %5s %8s %8s %-4s %9s %-.*s\x1b[0m\x1b[K",
                       "PID", "USER", "%CPU", "%MEM", "VSZ(KB)", "RSS(KB)", "STAT", "TIME+",
                       cmd_width, "COMMAND");

            /* Process Rows: rows 8 to term_rows */
            int max_display_rows = term_rows - 7;
            if (max_display_rows < 1) max_display_rows = 1;

            for (int r = 0; r < max_display_rows; r++) {
                int cur_row = 8 + r;
                if ((size_t)r < entries_count) {
                    TopProcEntry *e = &entries[r];
                    unsigned long long total_cs = e->cpu_time_100ns / 100000ULL;
                    unsigned long long total_s = total_cs / 100ULL;
                    unsigned long min = (unsigned long)(total_s / 60ULL);
                    unsigned long sec = (unsigned long)(total_s % 60ULL);
                    unsigned long cs  = (unsigned long)(total_cs % 100ULL);
                    char tstr[32];
                    snprintf(tstr, sizeof(tstr), "%3lu:%02lu.%02lu", min, sec, cs);

                    const char *color = "";
                    if (e->cpu_pct >= 50.0) color = "\x1b[1;31m";
                    else if (e->cpu_pct >= 15.0) color = "\x1b[1;33m";

                    TOP_APPEND("\x1b[%d;1H%s%6lu %-8.8s %5.1f %5.1f %8llu %8llu %-4s %9s %-.*s\x1b[0m\x1b[K",
                               cur_row, color, e->pid, e->user, e->cpu_pct, e->mem_pct,
                               e->vsz_kb, e->rss_kb, e->stat, tstr, cmd_width, e->name);
                } else {
                    /* Clear empty line */
                    TOP_APPEND("\x1b[%d;1H\x1b[K", cur_row);
                }
            }

            #undef TOP_APPEND

            /* Single atomic write of the entire frame to standard output */
            fwrite(frame_buf, 1, fpos, stdout);
            fflush(stdout);
            free(frame_buf);
        }

        if (entries) free(entries);

        if (max_iterations > 0 && iteration >= max_iterations) break;

        /* Sleep and poll for keyboard input in chunks */
        double clamped_delay = delay_sec;
        if (!(clamped_delay >= 0.0 && clamped_delay <= 86400.0)) clamped_delay = (clamped_delay < 0.0) ? 0.1 : 86400.0;
        int sleep_ms = (int)(clamped_delay * 1000.0);
        if (sleep_ms < 50) sleep_ms = 50;
        int chunk_ms = 50;
        int elapsed_ms = 0;
        bool refresh_now = false;

        while (elapsed_ms < sleep_ms) {
            if (_kbhit()) {
                int ch = _getch();
                if (ch == 0 || ch == 224) {
                    /* Special/extended key */
                    (void)_getch();
                    continue;
                }

                if (ch == 'q' || ch == 'Q' || ch == 3 || ch == 27) {
                    /* Quit */
                    goto cleanup_top;
                } else if (ch == 'P') {
                    sort_mode = TOP_SORT_CPU;
                    sort_desc = true;
                    refresh_now = true;
                    break;
                } else if (ch == 'M') {
                    sort_mode = TOP_SORT_MEM;
                    sort_desc = true;
                    refresh_now = true;
                    break;
                } else if (ch == 'T') {
                    sort_mode = TOP_SORT_TIME;
                    sort_desc = true;
                    refresh_now = true;
                    break;
                } else if (ch == 'N') {
                    sort_mode = TOP_SORT_PID;
                    sort_desc = false;
                    refresh_now = true;
                    break;
                } else if (ch == 'R' || ch == 'r') {
                    sort_desc = !sort_desc;
                    refresh_now = true;
                    break;
                } else if (ch == ' ') {
                    refresh_now = true;
                    break;
                } else if (ch == 'h' || ch == '?') {
                    top_show_help_overlay(term_rows, term_cols);
                    refresh_now = true;
                    break;
                } else if (ch == 's' || ch == 'd') {
                    /* Change delay */
                    printf("\x1b[%d;1H\x1b[7mChange delay from %.1fs to: \x1b[0m\x1b[K", term_rows, delay_sec);
                    fflush(stdout);
                    char buf[32] = {0};
                    int bidx = 0;
                    while (bidx < 30) {
                        int c2 = _getch();
                        if (c2 == '\r' || c2 == '\n') break;
                        if (c2 == 27) { buf[0] = '\0'; break; }
                        if (c2 == '\b') {
                            if (bidx > 0) { bidx--; printf("\b \b"); fflush(stdout); }
                        } else if (isdigit((unsigned char)c2) || c2 == '.') {
                            buf[bidx++] = (char)c2;
                            putchar(c2);
                            fflush(stdout);
                        }
                    }
                    if (buf[0] != '\0') {
                        double nd = atof(buf);
                        if (nd >= 0.1) {
                            delay_sec = nd;
                            snprintf(status_msg, sizeof(status_msg), "Delay set to %.1fs", delay_sec);
                        }
                    }
                    refresh_now = true;
                    break;
                } else if (ch == 'k') {
                    /* Kill process */
                    printf("\x1b[%d;1H\x1b[7mPID to signal/kill: \x1b[0m\x1b[K", term_rows);
                    fflush(stdout);
                    char pbuf[32] = {0};
                    int pidx = 0;
                    while (pidx < 30) {
                        int c2 = _getch();
                        if (c2 == '\r' || c2 == '\n') break;
                        if (c2 == 27) { pbuf[0] = '\0'; break; }
                        if (c2 == '\b') {
                            if (pidx > 0) { pidx--; printf("\b \b"); fflush(stdout); }
                        } else if (isdigit((unsigned char)c2)) {
                            pbuf[pidx++] = (char)c2;
                            putchar(c2);
                            fflush(stdout);
                        }
                    }
                    if (pbuf[0] != '\0') {
                        DWORD tpid = (DWORD)strtoul(pbuf, NULL, 10);
                        if (tpid > 0) {
                            HANDLE hK = OpenProcess(PROCESS_TERMINATE, FALSE, tpid);
                            if (hK) {
                                TerminateProcess(hK, 1);
                                CloseHandle(hK);
                                snprintf(status_msg, sizeof(status_msg), "Sent SIGKILL to PID %lu", tpid);
                            } else {
                                snprintf(status_msg, sizeof(status_msg), "Failed to terminate PID %lu (Access Denied)", tpid);
                            }
                        }
                    }
                    refresh_now = true;
                    break;
                }
            }

            Sleep(chunk_ms);
            elapsed_ms += chunk_ms;
        }

        if (refresh_now) continue;
    }

cleanup_top:
    if (prev_samples) free(prev_samples);

    if (is_tty && !batch_mode) {
        /* Restore cursor and switch back to normal screen buffer */
        printf("\x1b[?25h\x1b[?1049l");
        fflush(stdout);
        SetConsoleMode(hOut, orig_out_mode);
    }

    return exit_code;
}

