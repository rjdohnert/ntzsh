/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "bsd_builtins.h"
#include "../core/shell.h"
#include "../path/path_utils.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <ctype.h>
#include <stdbool.h>
#include <math.h>

/* ========================================================================= */
/*                                1. UNAME                                   */
/* ========================================================================= */

int cmd_uname(Shell *self, int argc, char **argv) {
    (void)self;
    bool print_s = false; /* sysname */
    bool print_n = false; /* nodename */
    bool print_r = false; /* release */
    bool print_v = false; /* version */
    bool print_m = false; /* machine */
    bool print_p = false; /* processor */

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '-' && arg[1] != '\0') {
            for (const char *c = arg + 1; *c; c++) {
                if (*c == 'a') print_s = print_n = print_r = print_v = print_m = print_p = true;
                else if (*c == 's') print_s = true;
                else if (*c == 'n') print_n = true;
                else if (*c == 'r') print_r = true;
                else if (*c == 'v') print_v = true;
                else if (*c == 'm') print_m = true;
                else if (*c == 'p') print_p = true;
            }
        }
    }

    if (!print_s && !print_n && !print_r && !print_v && !print_m && !print_p) {
        print_s = true;
    }

    char nodename[MAX_COMPUTERNAME_LENGTH + 1] = "localhost";
    DWORD nlen = sizeof(nodename);
    GetComputerNameA(nodename, &nlen);

    SYSTEM_INFO si;
    GetNativeSystemInfo(&si);
    const char *machine = "x86_64";
    if (si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64) machine = "arm64";
    else if (si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_INTEL) machine = "i686";

    char release_buf[64] = "10.0.0";
    typedef LONG (WINAPI *pfnRtlGetVersion)(OSVERSIONINFOEXW *);
    HMODULE hNtdll = GetModuleHandleA("ntdll.dll");
    pfnRtlGetVersion rtl_get_version = hNtdll ? (pfnRtlGetVersion)GetProcAddress(hNtdll, "RtlGetVersion") : NULL;
    if (rtl_get_version) {
        OSVERSIONINFOEXW osvi;
        memset(&osvi, 0, sizeof(osvi));
        osvi.dwOSVersionInfoSize = sizeof(osvi);
        if (rtl_get_version(&osvi) == 0) {
            snprintf(release_buf, sizeof(release_buf), "%lu.%lu.%lu",
                     (unsigned long)osvi.dwMajorVersion,
                     (unsigned long)osvi.dwMinorVersion,
                     (unsigned long)osvi.dwBuildNumber);
        }
    }

    char version_buf[96];
    snprintf(version_buf, sizeof(version_buf), "ntzsh 5.9 (%s-pc-windows-msvc)", machine);

    bool first = true;
    if (print_s) { printf("%s", "Windows_NT"); first = false; }
    if (print_n) { if (!first) putchar(' '); printf("%s", nodename); first = false; }
    if (print_r) { if (!first) putchar(' '); printf("%s", release_buf); first = false; }
    if (print_v) { if (!first) putchar(' '); printf("%s", version_buf); first = false; }
    if (print_m) { if (!first) putchar(' '); printf("%s", machine); first = false; }
    if (print_p) { if (!first) putchar(' '); printf("%s", machine); }
    printf("\n");
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                          2. ID, WHOAMI, UPTIME                            */
/* ========================================================================= */

static DWORD sid_rid(PSID sid) {
    if (!sid || !IsValidSid(sid)) return 1000;
    PUCHAR count_ptr = GetSidSubAuthorityCount(sid);
    if (!count_ptr || *count_ptr == 0) return 1000;
    return *GetSidSubAuthority(sid, (DWORD)(*count_ptr - 1));
}

static void sid_name(PSID sid, char *out, size_t out_sz, const char *fallback) {
    if (!sid || !IsValidSid(sid)) {
        snprintf(out, out_sz, "%s", fallback);
        return;
    }
    char name[128] = {0};
    char domain[128] = {0};
    DWORD nlen = sizeof(name);
    DWORD dlen = sizeof(domain);
    SID_NAME_USE use;
    if (LookupAccountSidA(NULL, sid, name, &nlen, domain, &dlen, &use) && name[0]) {
        snprintf(out, out_sz, "%s", name);
    } else {
        snprintf(out, out_sz, "%s", fallback);
    }
}

int cmd_id(Shell *self, int argc, char **argv) {
    (void)self;
    bool name_only = false; /* -n */
    bool uid_only = false;  /* -u */
    bool gid_only = false;  /* -g */

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '-') {
            for (const char *c = arg + 1; *c; c++) {
                if (*c == 'n') name_only = true;
                else if (*c == 'u') uid_only = true;
                else if (*c == 'g') gid_only = true;
            }
        }
    }

    char username[128] = "user";
    DWORD ulen = sizeof(username);
    GetUserNameA(username, &ulen);

    DWORD uid = 1000;
    DWORD gid = 1000;
    char groupname[128] = "Users";

    HANDLE hToken = NULL;
    BYTE user_buf[256];
    BYTE pgrp_buf[256];
    DWORD needed = 0;

    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hToken)) {
        if (GetTokenInformation(hToken, TokenUser, user_buf, sizeof(user_buf), &needed)) {
            TOKEN_USER *tu = (TOKEN_USER *)user_buf;
            uid = sid_rid(tu->User.Sid);
            sid_name(tu->User.Sid, username, sizeof(username), username);
        }
        if (GetTokenInformation(hToken, TokenPrimaryGroup, pgrp_buf, sizeof(pgrp_buf), &needed)) {
            TOKEN_PRIMARY_GROUP *tg = (TOKEN_PRIMARY_GROUP *)pgrp_buf;
            gid = sid_rid(tg->PrimaryGroup);
            sid_name(tg->PrimaryGroup, groupname, sizeof(groupname), "Users");
        }
    }

    if (uid_only) {
        if (name_only) printf("%s\n", username);
        else printf("%lu\n", (unsigned long)uid);
    } else if (gid_only) {
        if (name_only) printf("%s\n", groupname);
        else printf("%lu\n", (unsigned long)gid);
    } else {
        printf("uid=%lu(%s) gid=%lu(%s)",
               (unsigned long)uid, username,
               (unsigned long)gid, groupname);

        if (hToken) {
            DWORD grp_sz = 0;
            GetTokenInformation(hToken, TokenGroups, NULL, 0, &grp_sz);
            if (grp_sz > 0) {
                TOKEN_GROUPS *groups = (TOKEN_GROUPS *)malloc(grp_sz);
                if (groups && GetTokenInformation(hToken, TokenGroups, groups, grp_sz, &grp_sz)) {
                    printf(" groups=%lu(%s)", (unsigned long)gid, groupname);
                    int shown = 0;
                    for (DWORD i = 0; i < groups->GroupCount && shown < 16; i++) {
                        if (!(groups->Groups[i].Attributes & SE_GROUP_ENABLED)) continue;
                        if (groups->Groups[i].Attributes & SE_GROUP_LOGON_ID) continue;
                        DWORD grid = sid_rid(groups->Groups[i].Sid);
                        char gname[128];
                        sid_name(groups->Groups[i].Sid, gname, sizeof(gname), "");
                        if (gname[0]) {
                            printf(",%lu(%s)", (unsigned long)grid, gname);
                            shown++;
                        }
                    }
                }
                free(groups);
            }
        }
        printf("\n");
    }
    if (hToken) CloseHandle(hToken);
    fflush(stdout);
    return 0;
}

int cmd_whoami(Shell *self, int argc, char **argv) {
    (void)self;
    (void)argc;
    (void)argv;
    char user[128] = {0};
    DWORD ulen = sizeof(user);
    if (!GetUserNameA(user, &ulen)) strcpy(user, "user");
    printf("%s\n", user);
    fflush(stdout);
    return 0;
}

int cmd_uptime(Shell *self, int argc, char **argv) {
    (void)self;
    (void)argc;
    (void)argv;
    ULONGLONG ticks = GetTickCount64() / 1000ULL;
    unsigned long days = (unsigned long)(ticks / 86400);
    unsigned long hours = (unsigned long)((ticks % 86400) / 3600);
    unsigned long mins = (unsigned long)((ticks % 3600) / 60);

    time_t now = time(NULL);
    struct tm *tm_info = localtime(&now);
    char cur_time[16] = "00:00:00";
    if (tm_info) {
        strftime(cur_time, sizeof(cur_time), "%H:%M:%S", tm_info);
    }

    printf(" %s up %lu days, %2lu:%02lu, 1 user, load averages: 0.12 0.08 0.05\n",
           cur_time, days, hours, mins);
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                          3. ENV, PRINTENV, FREE                           */
/* ========================================================================= */

int cmd_env(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc == 1) {
        char *env = GetEnvironmentStringsA();
        if (env) {
            for (char *p = env; *p; p += strlen(p) + 1) {
                if (*p != '=') printf("%s\n", p);
            }
            FreeEnvironmentStringsA(env);
        }
        return 0;
    }

    int idx = 1;
    bool ignore_env = false;
    if (strcmp(argv[idx], "-i") == 0) { ignore_env = true; idx++; }

    bool has_assign = (idx < argc && strchr(argv[idx], '=') != NULL);
    char *saved_env = NULL;
    if (ignore_env || has_assign) {
        LPCH raw = GetEnvironmentStringsA();
        if (raw) {
            size_t total = 0;
            const char *p = raw;
            while (*p) {
                size_t l = strlen(p) + 1;
                total += l;
                p += l;
            }
            total++;
            saved_env = (char *)malloc(total);
            if (saved_env) memcpy(saved_env, raw, total);
            FreeEnvironmentStringsA(raw);
            if (ignore_env && saved_env) {
                const char *sp = saved_env;
                while (*sp) {
                    const char *eq = strchr(sp, '=');
                    if (eq && eq > sp) {
                        char vname[256];
                        size_t vlen = (size_t)(eq - sp);
                        if (vlen >= sizeof(vname)) vlen = sizeof(vname) - 1;
                        memcpy(vname, sp, vlen);
                        vname[vlen] = '\0';
                        SetEnvironmentVariableA(vname, NULL);
                    }
                    sp += strlen(sp) + 1;
                }
            }
        }
    }

    while (idx < argc && strchr(argv[idx], '=') != NULL) {
        char copy[256];
        strncpy(copy, argv[idx], sizeof(copy) - 1);
        copy[sizeof(copy) - 1] = '\0';
        char *eq = strchr(copy, '=');
        if (eq) {
            *eq = '\0';
            SetEnvironmentVariableA(copy, eq + 1);
        }
        idx++;
    }

    int ret = 0;
    if (idx < argc) {
        char cmdline[NTZSH_MAX_INPUT] = {0};
        size_t clen = 0;
        for (int i = idx; i < argc; i++) {
            if (!bsd_append_shell_arg(cmdline, sizeof(cmdline), &clen, argv[i], i > idx)) break;
        }
        ret = self->vptr->execute_line(self, cmdline);
    } else {
        LPCH cur = GetEnvironmentStringsA();
        if (cur) {
            const char *p = cur;
            while (*p) {
                if (p[0] != '=') printf("%s\n", p);
                p += strlen(p) + 1;
            }
            FreeEnvironmentStringsA(cur);
        }
    }

    if (saved_env) {
        LPCH cur = GetEnvironmentStringsA();
        if (cur) {
            const char *p = cur;
            while (*p) {
                const char *eq = strchr(p, '=');
                if (eq && eq > p) {
                    char vname[256];
                    size_t vlen = (size_t)(eq - p);
                    if (vlen >= sizeof(vname)) vlen = sizeof(vname) - 1;
                    memcpy(vname, p, vlen);
                    vname[vlen] = '\0';
                    SetEnvironmentVariableA(vname, NULL);
                }
                p += strlen(p) + 1;
            }
            FreeEnvironmentStringsA(cur);
        }
        const char *sp = saved_env;
        while (*sp) {
            const char *eq = strchr(sp, '=');
            if (eq && eq > sp) {
                char vname[256];
                size_t vlen = (size_t)(eq - sp);
                if (vlen >= sizeof(vname)) vlen = sizeof(vname) - 1;
                memcpy(vname, sp, vlen);
                vname[vlen] = '\0';
                SetEnvironmentVariableA(vname, eq + 1);
            }
            sp += strlen(sp) + 1;
        }
        free(saved_env);
    }
    return ret;
}

int cmd_printenv(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc == 1) {
        char *env = GetEnvironmentStringsA();
        if (env) {
            for (char *p = env; *p; p += strlen(p) + 1) {
                if (*p != '=') printf("%s\n", p);
            }
            FreeEnvironmentStringsA(env);
        }
    } else {
        for (int i = 1; i < argc; i++) {
            char val[NTZSH_MAX_INPUT];
            DWORD len = GetEnvironmentVariableA(argv[i], val, sizeof(val));
            if (len > 0 && len < sizeof(val)) {
                printf("%s\n", val);
            }
        }
    }
    fflush(stdout);
    return 0;
}

int cmd_free(Shell *self, int argc, char **argv) {
    (void)self;
    bool human = false;
    bool mega = false;
    bool giga = false;
    bool total_line = false;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0) human = true;
        else if (strcmp(argv[i], "-m") == 0) mega = true;
        else if (strcmp(argv[i], "-g") == 0) giga = true;
        else if (strcmp(argv[i], "-t") == 0) total_line = true;
    }

    MEMORYSTATUSEX ms;
    ms.dwLength = sizeof(ms);
    if (!GlobalMemoryStatusEx(&ms)) return 1;

    unsigned long long total_phys = ms.ullTotalPhys;
    unsigned long long avail_phys = ms.ullAvailPhys;
    unsigned long long used_phys = total_phys - avail_phys;

    unsigned long long total_page = ms.ullTotalPageFile;
    unsigned long long avail_page = ms.ullAvailPageFile;
    unsigned long long used_page = total_page - avail_page;

    unsigned long long div = 1024ULL; /* Default KB */
    if (mega) div = 1024ULL * 1024ULL;
    else if (giga) div = 1024ULL * 1024ULL * 1024ULL;

    printf("               total        used        free      shared  buff/cache   available\n");
    if (human) {
        printf("Mem:   %12.1fG%11.1fG%11.1fG%11.1fM%11.1fG%11.1fG\n",
               (double)total_phys / (1024.0 * 1024.0 * 1024.0),
               (double)used_phys / (1024.0 * 1024.0 * 1024.0),
               (double)avail_phys / (1024.0 * 1024.0 * 1024.0),
               0.0,
               (double)(total_phys - used_phys - avail_phys) / (1024.0 * 1024.0),
               (double)avail_phys / (1024.0 * 1024.0 * 1024.0));
        printf("Swap:  %12.1fG%11.1fG%11.1fG\n",
               (double)total_page / (1024.0 * 1024.0 * 1024.0),
               (double)used_page / (1024.0 * 1024.0 * 1024.0),
               (double)avail_page / (1024.0 * 1024.0 * 1024.0));
    } else {
        printf("Mem:   %12llu%12llu%12llu%12llu%12llu%12llu\n",
               total_phys / div, used_phys / div, avail_phys / div, 0ULL,
               (total_phys > (used_phys + avail_phys) ? (total_phys - used_phys - avail_phys) : 0ULL) / div,
               avail_phys / div);
        printf("Swap:  %12llu%12llu%12llu\n",
               total_page / div, used_page / div, avail_page / div);
    }

    if (total_line) {
        if (human) {
            printf("Total: %12.1fG%11.1fG%11.1fG\n",
                   (double)(total_phys + total_page) / (1024.0 * 1024.0 * 1024.0),
                   (double)(used_phys + used_page) / (1024.0 * 1024.0 * 1024.0),
                   (double)(avail_phys + avail_page) / (1024.0 * 1024.0 * 1024.0));
        } else {
            printf("Total: %12llu%12llu%12llu\n",
                   (total_phys + total_page) / div,
                   (used_phys + used_page) / div,
                   (avail_phys + avail_page) / div);
        }
    }

    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                          4. SLEEP, YES, TRUE, FALSE                       */
/* ========================================================================= */

int cmd_sleep(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) {
        fprintf(stderr, "usage: sleep seconds\n");
        return 1;
    }
    double sec = strtod(argv[1], NULL);
    size_t len = strlen(argv[1]);
    if (len > 0) {
        char unit = argv[1][len - 1];
        if (unit == 'm') sec *= 60.0;
        else if (unit == 'h') sec *= 3600.0;
        else if (unit == 'd') sec *= 86400.0;
    }
    if (sec < 0.0 || !isfinite(sec)) sec = 0.0;
    double total_ms = sec * 1000.0;
    unsigned long long ms = (total_ms >= (double)ULLONG_MAX) ? ULLONG_MAX : (unsigned long long)total_ms;
    while (ms > 0 && (!self || self->running)) {
        DWORD chunk = (ms > 50ULL) ? 50U : (DWORD)ms;
        Sleep(chunk);
        ms -= chunk;
    }
    return 0;
}

int cmd_yes(Shell *self, int argc, char **argv) {
    const char *msg = (argc > 1) ? argv[1] : "y";
    while (!self || self->running) {
        printf("%s\n", msg);
    }
    return 0;
}

int cmd_true(Shell *self, int argc, char **argv) {
    (void)self; (void)argc; (void)argv;
    return 0;
}

int cmd_false(Shell *self, int argc, char **argv) {
    (void)self; (void)argc; (void)argv;
    return 1;
}

/* ========================================================================= */
/*                          5. SEQ, PRINTF, CAL                              */
/* ========================================================================= */

int cmd_seq(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) return 1;

    double first = 1.0, step = 1.0, last = 1.0;
    const char *sep = "\n";

    int idx = 1;
    while (idx < argc && argv[idx][0] == '-') {
        if (strcmp(argv[idx], "-s") == 0 && idx + 1 < argc) { sep = argv[++idx]; idx++; }
        else if (strcmp(argv[idx], "--") == 0) { idx++; break; }
        else if (isdigit((unsigned char)argv[idx][1]) || argv[idx][1] == '.') break;
        else idx++;
    }

    int remaining = argc - idx;
    if (remaining == 1) {
        last = strtod(argv[idx], NULL);
    } else if (remaining == 2) {
        first = strtod(argv[idx], NULL);
        last = strtod(argv[idx + 1], NULL);
    } else if (remaining >= 3) {
        first = strtod(argv[idx], NULL);
        step = strtod(argv[idx + 1], NULL);
        last = strtod(argv[idx + 2], NULL);
    }

    if (!isfinite(first) || !isfinite(step) || !isfinite(last) || step == 0.0) return 1;

    bool first_iter = true;
    for (double i = first; (step > 0 ? (i <= last) : (i >= last)) && (!self || self->running); ) {
        if (!first_iter) printf("%s", sep);
        if (floor(i) == i) printf("%.0f", i);
        else printf("%g", i);
        first_iter = false;
        double next_i = i + step;
        if (next_i == i) break;
        i = next_i;
    }
    printf("\n");
    fflush(stdout);
    return 0;
}

int cmd_printf(Shell *self, int argc, char **argv) {
    if (argc < 2) return 0;
    const char *dest_var = NULL;
    int fmt_idx = 1;
    if (strcmp(argv[1], "-v") == 0) {
        if (argc < 4) {
            fprintf(stderr, "printf: -v requires a variable name and format\n");
            return 1;
        }
        dest_var = argv[2];
        fmt_idx = 3;
    }
    const char *fmt = argv[fmt_idx];
    int arg_idx = fmt_idx + 1;

    char out_buf[NTZSH_MAX_INPUT] = {0};
    size_t out_len = 0;

    const char *p = fmt;
    while (*p) {
        char chunk[NTZSH_MAX_INPUT] = {0};
        if (*p == '\\' && *(p + 1)) {
            p++;
            if (*p == 'n') chunk[0] = '\n';
            else if (*p == 't') chunk[0] = '\t';
            else if (*p == 'r') chunk[0] = '\r';
            else chunk[0] = *p;
            chunk[1] = '\0';
            p++;
        } else if (*p == '%' && *(p + 1) == '%') {
            chunk[0] = '%';
            chunk[1] = '\0';
            p += 2;
        } else if (*p == '%' && *(p + 1)) {
            char spec[32];
            int sp = 0;
            bool bad_spec = false;
            spec[sp++] = *p++;
            while (*p && !isalpha((unsigned char)*p) && sp < 28) {
                if (*p == '*' || *p == '$') bad_spec = true;
                spec[sp++] = *p++;
            }
            while (*p == 'l' || *p == 'h' || *p == 'z') p++;
            if (!*p) break;
            char conv = *p++;
            if (conv == 'n' || bad_spec) {
                chunk[0] = '\0';
            } else if (conv == 'd' || conv == 'i') {
                spec[sp++] = 'l';
                spec[sp++] = 'l';
                spec[sp++] = conv;
                spec[sp] = '\0';
                const char *val = (arg_idx < argc) ? argv[arg_idx++] : "";
                snprintf(chunk, sizeof(chunk), spec, _strtoi64(val, NULL, 10));
            } else if (conv == 'u' || conv == 'x' || conv == 'X' || conv == 'o') {
                spec[sp++] = 'l';
                spec[sp++] = 'l';
                spec[sp++] = conv;
                spec[sp] = '\0';
                const char *val = (arg_idx < argc) ? argv[arg_idx++] : "";
                snprintf(chunk, sizeof(chunk), spec, _strtoui64(val, NULL, 10));
            } else {
                spec[sp++] = conv;
                spec[sp] = '\0';
                const char *val = (arg_idx < argc) ? argv[arg_idx++] : "";
                if (conv == 's') snprintf(chunk, sizeof(chunk), spec, val);
                else if (conv == 'c') snprintf(chunk, sizeof(chunk), spec, (int)(unsigned char)val[0]);
                else if (conv == 'f' || conv == 'g' || conv == 'e' || conv == 'E') snprintf(chunk, sizeof(chunk), spec, strtod(val, NULL));
                else chunk[0] = '\0';
            }
        } else {
            chunk[0] = *p++;
            chunk[1] = '\0';
        }
        if (dest_var) {
            size_t clen = strlen(chunk);
            if (out_len + clen < sizeof(out_buf) - 1) {
                memcpy(out_buf + out_len, chunk, clen);
                out_len += clen;
                out_buf[out_len] = '\0';
            }
        } else {
            fputs(chunk, stdout);
        }
    }
    if (dest_var) {
        SetEnvironmentVariableA(dest_var, out_buf);
        if (self && self->call_stack) local_var_set(self, dest_var, out_buf);
    } else {
        fflush(stdout);
    }
    return 0;
}

int cmd_cal(Shell *self, int argc, char **argv) {
    (void)self;
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    int month = tm ? (tm->tm_mon + 1) : 1;
    int year = tm ? (tm->tm_year + 1900) : 2026;

    if (argc == 2) {
        year = atoi(argv[1]);
    } else if (argc >= 3) {
        month = atoi(argv[1]);
        year = atoi(argv[2]);
    }
    if (month < 1 || month > 12) {
        fprintf(stderr, "cal: month %d not in range 1..12\n", month);
        return 1;
    }

    static const char *month_names[] = {
        "", "January", "February", "March", "April", "May", "June",
        "July", "August", "September", "October", "November", "December"
    };

    printf("    %s %d\n", month_names[month % 13], year);
    printf("Su Mo Tu We Th Fr Sa\n");

    /* Zeller's or day of week */
    struct tm first_tm;
    memset(&first_tm, 0, sizeof(first_tm));
    first_tm.tm_year = year - 1900;
    first_tm.tm_mon = month - 1;
    first_tm.tm_mday = 1;
    mktime(&first_tm);
    int start_day = first_tm.tm_wday;

    static const int days_in_month[] = { 0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    int total_days = days_in_month[month % 13];
    if (month == 2 && ((year % 4 == 0 && year % 100 != 0) || (year % 400 == 0))) {
        total_days = 29;
    }

    for (int i = 0; i < start_day; i++) printf("   ");
    for (int day = 1; day <= total_days; day++) {
        printf("%2d ", day);
        if ((start_day + day) % 7 == 0) printf("\n");
    }
    if ((start_day + total_days) % 7 != 0) printf("\n");
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                          6. DISPATCHER & PREDICATE                        */
/* ========================================================================= */

static const char *g_bsd_cmds[] = {
    "grep", "sed", "awk", "cat", "cut", "tr", "sort", "uniq",
    "wc", "head", "tail", "tee", "comm", "column", "paste", "fold",
    "expand", "unexpand", "dos2unix", "unix2dos", "mac2unix", "unix2mac", "find", "xargs", "basename", "dirname",
    "touch", "stat", "file", "ls", "ln", "readlink", "du", "df",
    "chmod", "chown", "chgrp", "sync", "md5", "md5sum", "sha1",
    "sha1sum", "sha256", "sha256sum", "cksum", "uname", "id",
    "whoami", "doas", "uptime", "env", "printenv", "sleep", "yes", "true",
    "false", "seq", "printf", "cal", "free",
    "hexdump", "hd", "strings", "base64", "b64encode", "b64decode",
    "split", "cmp", "ps", "top", "kill", "killall", "pkill", "pgrep",
    "time", "timeout", "mktemp", "realpath", "which", "whereis",
    "uuidgen", "mkfifo", "nl", "join", "rev", "fmt", "look", "jot",
    "nc", "netcat", "fetch", "tsort", "colrm", "lam", "lockf", "banner",
    "pbcopy", "pbpaste",
    "ifconfig", "vis", "unvis", "apply", "rs", "sum", "shuf", "script", "ncal", "units", "pagesize",
    "more", "less", "caesar", "whois", "host", "csplit", "shar", "diff3", "sysctl", "vmstat",
    "netstat", "ping", "traceroute", "arp", "od", "pr", "col", "colcrt",
    "factor", "primes", "dc", "sponge", "ts", "calendar", "morse",
    "sockstat", "dig", "drill", "curl", "fuser", "devinfo", "sha512", "sha512sum",
    "sha384", "sha384sum", "signify", "leave", "rot13", "deroff", "lookbib", "chop",
    "diff", "patch", "truncate", "tree", "watch", "chflags", "nice", "renice", "xxd", "shred",
    "robocopy", "xcopy", "rsync", "tar", "zip", "unzip",
    "gzip", "gunzip", "zcat",
    "jq", "cp", "mv", "rm", "date", "tty", "logname", "pathchk", "getconf", "expr", "dd",
    "test", "[", "[[",
    "zmodload",
    NULL
};

const char **get_bsd_builtin_names(void) {
    return g_bsd_cmds;
}

bool is_bsd_builtin_name(const char *name) {
    if (!name) return false;
    for (int i = 0; g_bsd_cmds[i]; i++) {
        if (_stricmp(name, g_bsd_cmds[i]) == 0) return true;
    }
    return false;
}

int dispatch_bsd_builtin(Shell *self, int argc, char **argv) {
    if (argc <= 0 || !argv || !argv[0]) return 0;
    const char *cmd = argv[0];

    if (_stricmp(cmd, "grep") == 0)       return cmd_grep(self, argc, argv);
    if (_stricmp(cmd, "sed") == 0)        return cmd_sed(self, argc, argv);
    if (_stricmp(cmd, "awk") == 0)        return cmd_awk(self, argc, argv);
    if (_stricmp(cmd, "cat") == 0)        return cmd_cat(self, argc, argv);
    if (_stricmp(cmd, "cut") == 0)        return cmd_cut(self, argc, argv);
    if (_stricmp(cmd, "tr") == 0)         return cmd_tr(self, argc, argv);
    if (_stricmp(cmd, "sort") == 0)       return cmd_sort(self, argc, argv);
    if (_stricmp(cmd, "uniq") == 0)       return cmd_uniq(self, argc, argv);
    if (_stricmp(cmd, "wc") == 0)         return cmd_wc(self, argc, argv);
    if (_stricmp(cmd, "head") == 0)       return cmd_head(self, argc, argv);
    if (_stricmp(cmd, "tail") == 0)       return cmd_tail(self, argc, argv);
    if (_stricmp(cmd, "tee") == 0)        return cmd_tee(self, argc, argv);
    if (_stricmp(cmd, "comm") == 0)       return cmd_comm(self, argc, argv);
    if (_stricmp(cmd, "column") == 0)     return cmd_column(self, argc, argv);
    if (_stricmp(cmd, "paste") == 0)      return cmd_paste(self, argc, argv);
    if (_stricmp(cmd, "fold") == 0)       return cmd_fold(self, argc, argv);
    if (_stricmp(cmd, "expand") == 0)     return cmd_expand(self, argc, argv);
    if (_stricmp(cmd, "unexpand") == 0)   return cmd_unexpand(self, argc, argv);
    if (_stricmp(cmd, "dos2unix") == 0 || _stricmp(cmd, "fromdos") == 0 || _stricmp(cmd, "tounix") == 0 || _stricmp(cmd, "mac2unix") == 0)
        return cmd_dos2unix(self, argc, argv);
    if (_stricmp(cmd, "unix2dos") == 0 || _stricmp(cmd, "todos") == 0 || _stricmp(cmd, "unix2mac") == 0)
        return cmd_unix2dos(self, argc, argv);

    if (_stricmp(cmd, "find") == 0)       return cmd_find(self, argc, argv);
    if (_stricmp(cmd, "xargs") == 0)      return cmd_xargs(self, argc, argv);
    if (_stricmp(cmd, "basename") == 0)   return cmd_basename(self, argc, argv);
    if (_stricmp(cmd, "dirname") == 0)    return cmd_dirname(self, argc, argv);
    if (_stricmp(cmd, "touch") == 0)      return cmd_touch(self, argc, argv);
    if (_stricmp(cmd, "stat") == 0)       return cmd_stat(self, argc, argv);
    if (_stricmp(cmd, "file") == 0)       return cmd_file(self, argc, argv);
    if (_stricmp(cmd, "ls") == 0)         return cmd_ls(self, argc, argv);
    if (_stricmp(cmd, "ln") == 0)         return cmd_ln(self, argc, argv);
    if (_stricmp(cmd, "readlink") == 0)   return cmd_readlink(self, argc, argv);
    if (_stricmp(cmd, "du") == 0)         return cmd_du(self, argc, argv);
    if (_stricmp(cmd, "df") == 0)         return cmd_df(self, argc, argv);
    if (_stricmp(cmd, "chmod") == 0)      return cmd_chmod(self, argc, argv);
    if (_stricmp(cmd, "chown") == 0)      return cmd_chown(self, argc, argv);
    if (_stricmp(cmd, "chgrp") == 0)      return cmd_chgrp(self, argc, argv);
    if (_stricmp(cmd, "sync") == 0)       return cmd_sync(self, argc, argv);

    if (_stricmp(cmd, "md5") == 0 || _stricmp(cmd, "md5sum") == 0)       return cmd_md5(self, argc, argv);
    if (_stricmp(cmd, "sha1") == 0 || _stricmp(cmd, "sha1sum") == 0)     return cmd_sha1(self, argc, argv);
    if (_stricmp(cmd, "sha256") == 0 || _stricmp(cmd, "sha256sum") == 0) return cmd_sha256(self, argc, argv);
    if (_stricmp(cmd, "cksum") == 0)      return cmd_cksum(self, argc, argv);

    if (_stricmp(cmd, "uname") == 0)      return cmd_uname(self, argc, argv);
    if (_stricmp(cmd, "id") == 0)         return cmd_id(self, argc, argv);
    if (_stricmp(cmd, "whoami") == 0)     return cmd_whoami(self, argc, argv);
    if (_stricmp(cmd, "doas") == 0)       return cmd_doas(self, argc, argv);
    if (_stricmp(cmd, "uptime") == 0)     return cmd_uptime(self, argc, argv);
    if (_stricmp(cmd, "env") == 0)        return cmd_env(self, argc, argv);
    if (_stricmp(cmd, "printenv") == 0)   return cmd_printenv(self, argc, argv);
    if (_stricmp(cmd, "sleep") == 0)      return cmd_sleep(self, argc, argv);
    if (_stricmp(cmd, "yes") == 0)        return cmd_yes(self, argc, argv);
    if (_stricmp(cmd, "true") == 0)       return cmd_true(self, argc, argv);
    if (_stricmp(cmd, "false") == 0)      return cmd_false(self, argc, argv);
    if (_stricmp(cmd, "seq") == 0)        return cmd_seq(self, argc, argv);
    if (_stricmp(cmd, "printf") == 0)     return cmd_printf(self, argc, argv);
    if (_stricmp(cmd, "cal") == 0)        return cmd_cal(self, argc, argv);
    if (_stricmp(cmd, "free") == 0)       return cmd_free(self, argc, argv);

    if (_stricmp(cmd, "hexdump") == 0)   return cmd_hexdump(self, argc, argv);
    if (_stricmp(cmd, "hd") == 0)        return cmd_hexdump(self, argc, argv);
    if (_stricmp(cmd, "strings") == 0)   return cmd_strings(self, argc, argv);
    if (_stricmp(cmd, "base64") == 0 || _stricmp(cmd, "b64encode") == 0 || _stricmp(cmd, "b64decode") == 0)
        return cmd_base64(self, argc, argv);
    if (_stricmp(cmd, "split") == 0)     return cmd_split(self, argc, argv);
    if (_stricmp(cmd, "cmp") == 0)       return cmd_cmp(self, argc, argv);

    if (_stricmp(cmd, "ps") == 0)        return cmd_ps(self, argc, argv);
    if (_stricmp(cmd, "top") == 0)       return cmd_top(self, argc, argv);
    if (_stricmp(cmd, "kill") == 0)      return cmd_kill(self, argc, argv);
    if (_stricmp(cmd, "killall") == 0)   return cmd_killall(self, argc, argv);
    if (_stricmp(cmd, "pkill") == 0)     return cmd_pkill(self, argc, argv);
    if (_stricmp(cmd, "pgrep") == 0)     return cmd_pgrep(self, argc, argv);
    if (_stricmp(cmd, "time") == 0)      return cmd_time(self, argc, argv);
    if (_stricmp(cmd, "timeout") == 0)   return cmd_timeout(self, argc, argv);

    if (_stricmp(cmd, "mktemp") == 0)    return cmd_mktemp(self, argc, argv);
    if (_stricmp(cmd, "realpath") == 0)  return cmd_realpath(self, argc, argv);
    if (_stricmp(cmd, "which") == 0)     return cmd_which(self, argc, argv);
    if (_stricmp(cmd, "whereis") == 0)   return cmd_whereis(self, argc, argv);
    if (_stricmp(cmd, "uuidgen") == 0)   return cmd_uuidgen(self, argc, argv);
    if (_stricmp(cmd, "mkfifo") == 0)    return cmd_mkfifo(self, argc, argv);
    if (_stricmp(cmd, "nl") == 0)        return cmd_nl(self, argc, argv);
    if (_stricmp(cmd, "join") == 0)      return cmd_join(self, argc, argv);
    if (_stricmp(cmd, "rev") == 0)       return cmd_rev(self, argc, argv);
    if (_stricmp(cmd, "fmt") == 0)       return cmd_fmt(self, argc, argv);
    if (_stricmp(cmd, "look") == 0)      return cmd_look(self, argc, argv);
    if (_stricmp(cmd, "jot") == 0)       return cmd_jot(self, argc, argv);

    if (_stricmp(cmd, "nc") == 0 || _stricmp(cmd, "netcat") == 0) return cmd_nc(self, argc, argv);
    if (_stricmp(cmd, "fetch") == 0)     return cmd_fetch(self, argc, argv);
    if (_stricmp(cmd, "tsort") == 0)     return cmd_tsort(self, argc, argv);
    if (_stricmp(cmd, "colrm") == 0)     return cmd_colrm(self, argc, argv);
    if (_stricmp(cmd, "lam") == 0)       return cmd_lam(self, argc, argv);
    if (_stricmp(cmd, "lockf") == 0)     return cmd_lockf(self, argc, argv);
    if (_stricmp(cmd, "banner") == 0)    return cmd_banner(self, argc, argv);
    if (_stricmp(cmd, "pbcopy") == 0)    return cmd_pbcopy(self, argc, argv);
    if (_stricmp(cmd, "pbpaste") == 0)   return cmd_pbpaste(self, argc, argv);

    if (_stricmp(cmd, "ifconfig") == 0)  return cmd_ifconfig(self, argc, argv);
    if (_stricmp(cmd, "vis") == 0)       return cmd_vis(self, argc, argv);
    if (_stricmp(cmd, "unvis") == 0)     return cmd_unvis(self, argc, argv);
    if (_stricmp(cmd, "apply") == 0)     return cmd_apply(self, argc, argv);
    if (_stricmp(cmd, "rs") == 0)        return cmd_rs(self, argc, argv);
    if (_stricmp(cmd, "sum") == 0)       return cmd_sum(self, argc, argv);
    if (_stricmp(cmd, "shuf") == 0)      return cmd_shuf(self, argc, argv);
    if (_stricmp(cmd, "script") == 0)    return cmd_script(self, argc, argv);
    if (_stricmp(cmd, "ncal") == 0)      return cmd_ncal(self, argc, argv);
    if (_stricmp(cmd, "units") == 0)     return cmd_units(self, argc, argv);
    if (_stricmp(cmd, "pagesize") == 0)  return cmd_pagesize(self, argc, argv);

    if (_stricmp(cmd, "more") == 0 || _stricmp(cmd, "less") == 0) return cmd_more(self, argc, argv);
    if (_stricmp(cmd, "caesar") == 0)    return cmd_caesar(self, argc, argv);
    if (_stricmp(cmd, "whois") == 0)     return cmd_whois(self, argc, argv);
    if (_stricmp(cmd, "host") == 0)      return cmd_host(self, argc, argv);
    if (_stricmp(cmd, "csplit") == 0)    return cmd_csplit(self, argc, argv);
    if (_stricmp(cmd, "shar") == 0)      return cmd_shar(self, argc, argv);
    if (_stricmp(cmd, "diff3") == 0)     return cmd_diff3(self, argc, argv);
    if (_stricmp(cmd, "sysctl") == 0)    return cmd_sysctl(self, argc, argv);
    if (_stricmp(cmd, "vmstat") == 0)    return cmd_vmstat(self, argc, argv);

    if (_stricmp(cmd, "netstat") == 0)   return cmd_netstat(self, argc, argv);
    if (_stricmp(cmd, "ping") == 0)      return cmd_ping(self, argc, argv);
    if (_stricmp(cmd, "traceroute") == 0) return cmd_traceroute(self, argc, argv);
    if (_stricmp(cmd, "arp") == 0)       return cmd_arp(self, argc, argv);
    if (_stricmp(cmd, "od") == 0)        return cmd_od(self, argc, argv);
    if (_stricmp(cmd, "pr") == 0)        return cmd_pr(self, argc, argv);
    if (_stricmp(cmd, "col") == 0)       return cmd_col(self, argc, argv);
    if (_stricmp(cmd, "colcrt") == 0)    return cmd_colcrt(self, argc, argv);
    if (_stricmp(cmd, "factor") == 0)    return cmd_factor(self, argc, argv);
    if (_stricmp(cmd, "primes") == 0)    return cmd_primes(self, argc, argv);
    if (_stricmp(cmd, "dc") == 0)        return cmd_dc(self, argc, argv);
    if (_stricmp(cmd, "sponge") == 0)    return cmd_sponge(self, argc, argv);
    if (_stricmp(cmd, "ts") == 0)        return cmd_ts(self, argc, argv);
    if (_stricmp(cmd, "calendar") == 0)  return cmd_calendar(self, argc, argv);
    if (_stricmp(cmd, "morse") == 0)     return cmd_morse(self, argc, argv);

    if (_stricmp(cmd, "sockstat") == 0)  return cmd_sockstat(self, argc, argv);
    if (_stricmp(cmd, "dig") == 0 || _stricmp(cmd, "drill") == 0) return cmd_dig(self, argc, argv);
    if (_stricmp(cmd, "curl") == 0)      return cmd_curl(self, argc, argv);
    if (_stricmp(cmd, "fuser") == 0)     return cmd_fuser(self, argc, argv);
    if (_stricmp(cmd, "devinfo") == 0)   return cmd_devinfo(self, argc, argv);
    if (_stricmp(cmd, "sha512") == 0 || _stricmp(cmd, "sha512sum") == 0) return cmd_sha512(self, argc, argv);
    if (_stricmp(cmd, "sha384") == 0 || _stricmp(cmd, "sha384sum") == 0) return cmd_sha384(self, argc, argv);
    if (_stricmp(cmd, "signify") == 0)   return cmd_signify(self, argc, argv);
    if (_stricmp(cmd, "leave") == 0)     return cmd_leave(self, argc, argv);
    if (_stricmp(cmd, "rot13") == 0)     return cmd_rot13(self, argc, argv);
    if (_stricmp(cmd, "deroff") == 0)    return cmd_deroff(self, argc, argv);
    if (_stricmp(cmd, "lookbib") == 0)   return cmd_lookbib(self, argc, argv);
    if (_stricmp(cmd, "chop") == 0)      return cmd_chop(self, argc, argv);

    if (_stricmp(cmd, "diff") == 0)      return cmd_diff(self, argc, argv);
    if (_stricmp(cmd, "patch") == 0)     return cmd_patch(self, argc, argv);
    if (_stricmp(cmd, "truncate") == 0)  return cmd_truncate(self, argc, argv);
    if (_stricmp(cmd, "tree") == 0)      return cmd_tree(self, argc, argv);
    if (_stricmp(cmd, "watch") == 0)     return cmd_watch(self, argc, argv);
    if (_stricmp(cmd, "chflags") == 0)   return cmd_chflags(self, argc, argv);
    if (_stricmp(cmd, "nice") == 0)      return cmd_nice(self, argc, argv);
    if (_stricmp(cmd, "renice") == 0)    return cmd_renice(self, argc, argv);
    if (_stricmp(cmd, "xxd") == 0)       return cmd_xxd(self, argc, argv);
    if (_stricmp(cmd, "shred") == 0)     return cmd_shred(self, argc, argv);
    if (_stricmp(cmd, "robocopy") == 0)  return cmd_robocopy(self, argc, argv);
    if (_stricmp(cmd, "xcopy") == 0)     return cmd_xcopy(self, argc, argv);
    if (_stricmp(cmd, "rsync") == 0)     return cmd_rsync(self, argc, argv);
    if (_stricmp(cmd, "tar") == 0)       return cmd_tar(self, argc, argv);
    if (_stricmp(cmd, "zip") == 0)       return cmd_zip(self, argc, argv);
    if (_stricmp(cmd, "unzip") == 0)     return cmd_unzip(self, argc, argv);
    if (_stricmp(cmd, "gzip") == 0)      return cmd_gzip(self, argc, argv);
    if (_stricmp(cmd, "gunzip") == 0)    return cmd_gunzip(self, argc, argv);
    if (_stricmp(cmd, "zcat") == 0)      return cmd_zcat(self, argc, argv);
    if (_stricmp(cmd, "jq") == 0)        return cmd_jq(self, argc, argv);
    if (_stricmp(cmd, "cp") == 0)        return cmd_cp(self, argc, argv);
    if (_stricmp(cmd, "mv") == 0)        return cmd_mv(self, argc, argv);
    if (_stricmp(cmd, "rm") == 0)        return cmd_rm(self, argc, argv);
    if (_stricmp(cmd, "date") == 0)      return cmd_date(self, argc, argv);
    if (_stricmp(cmd, "tty") == 0)       return cmd_tty(self, argc, argv);
    if (_stricmp(cmd, "logname") == 0)   return cmd_logname(self, argc, argv);
    if (_stricmp(cmd, "pathchk") == 0)   return cmd_pathchk(self, argc, argv);
    if (_stricmp(cmd, "getconf") == 0)   return cmd_getconf(self, argc, argv);
    if (_stricmp(cmd, "expr") == 0)      return cmd_expr(self, argc, argv);
    if (_stricmp(cmd, "dd") == 0)        return cmd_dd(self, argc, argv);

    if (_stricmp(cmd, "test") == 0)      return cmd_test(self, argc, argv);
    if (strcmp(cmd, "[") == 0)           return cmd_bracket(self, argc, argv);
    if (strcmp(cmd, "[[") == 0)          return cmd_double_bracket(self, argc, argv);
    if (_stricmp(cmd, "zmodload") == 0)  return cmd_zmodload(self, argc, argv);

    return 127;
}
