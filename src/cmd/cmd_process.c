/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "cmd_builtins.h"
#include "../core/shell.h"

#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdbool.h>
#include <errno.h>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "psapi.lib")

typedef struct ProcInfo {
    DWORD pid;
    DWORD ppid;
    char name[MAX_PATH];
    char session_name[32];
    DWORD session_id;
    unsigned long long mem_bytes;
    char status[32];
    char username[128];
    char cputime[32];
    char window_title[256];
    char services[512];
    char modules[1024];
    HWND hwnd;
} ProcInfo;

typedef struct Filter {
    char name[32];
    char op[8];
    char value[128];
} Filter;

typedef struct WindowSearch {
    DWORD pid;
    char title[256];
    HWND hwnd;
    bool found;
} WindowSearch;

static BOOL CALLBACK EnumWindowsProc(HWND hwnd, LPARAM lParam) {
    WindowSearch *ws = (WindowSearch *)lParam;
    DWORD procId = 0;
    GetWindowThreadProcessId(hwnd, &procId);
    if (procId == ws->pid && IsWindowVisible(hwnd)) {
        char title[256] = {0};
        GetWindowTextA(hwnd, title, sizeof(title));
        if (title[0] != '\0') {
            strncpy(ws->title, title, sizeof(ws->title) - 1);
            ws->hwnd = hwnd;
            ws->found = true;
            return FALSE;
        }
    }
    return TRUE;
}

static bool wildcard_match(const char *pattern, const char *text) {
    if (!pattern || !text) return false;
    const char *star_pat = NULL;
    const char *star_txt = NULL;
    while (*text) {
        if (*pattern == '*') {
            while (*pattern == '*') pattern++;
            if (!*pattern) return true;
            star_pat = pattern;
            star_txt = text;
        } else if (*pattern == '?' || tolower((unsigned char)*pattern) == tolower((unsigned char)*text)) {
            pattern++;
            text++;
        } else if (star_pat) {
            pattern = star_pat;
            text = ++star_txt;
        } else {
            return false;
        }
    }
    while (*pattern == '*') pattern++;
    return *pattern == '\0';
}

static void get_process_services(DWORD pid, char *out_svc, size_t max_len) {
    out_svc[0] = '\0';
    SC_HANDLE hSCM = OpenSCManagerA(NULL, NULL, SC_MANAGER_ENUMERATE_SERVICE);
    if (!hSCM) {
        strcpy(out_svc, "N/A");
        return;
    }

    DWORD bytesNeeded = 0, servicesReturned = 0, resumeHandle = 0;
    EnumServicesStatusExA(hSCM, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_STATE_ALL,
                         NULL, 0, &bytesNeeded, &servicesReturned, &resumeHandle, NULL);

    if (bytesNeeded > 0) {
        BYTE *buffer = (BYTE *)malloc(bytesNeeded);
        if (buffer) {
            if (EnumServicesStatusExA(hSCM, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_STATE_ALL,
                                     buffer, bytesNeeded, &bytesNeeded, &servicesReturned, &resumeHandle, NULL)) {
                ENUM_SERVICE_STATUS_PROCESSA *services = (ENUM_SERVICE_STATUS_PROCESSA *)buffer;
                int count = 0;
                for (DWORD i = 0; i < servicesReturned; i++) {
                    if (services[i].ServiceStatusProcess.dwProcessId == pid) {
                        if (count > 0) strncat(out_svc, ", ", max_len - strlen(out_svc) - 1);
                        strncat(out_svc, services[i].lpServiceName, max_len - strlen(out_svc) - 1);
                        count++;
                    }
                }
            }
            free(buffer);
        }
    }
    CloseServiceHandle(hSCM);
    if (out_svc[0] == '\0') {
        strcpy(out_svc, "N/A");
    }
}

static void get_process_modules(DWORD pid, char *out_mod, size_t max_len, const char *filter_mod) {
    out_mod[0] = '\0';
    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (hSnap == INVALID_HANDLE_VALUE) {
        strcpy(out_mod, "N/A");
        return;
    }

    MODULEENTRY32 me;
    me.dwSize = sizeof(me);
    int count = 0;
    bool matched_filter = false;

    if (Module32First(hSnap, &me)) {
        do {
            if (filter_mod && filter_mod[0] != '\0') {
                if (wildcard_match(filter_mod, me.szModule)) {
                    matched_filter = true;
                }
            }
            if (strlen(out_mod) < max_len - 64) {
                if (count > 0) strncat(out_mod, ", ", max_len - strlen(out_mod) - 1);
                strncat(out_mod, me.szModule, max_len - strlen(out_mod) - 1);
                count++;
            }
        } while (Module32Next(hSnap, &me));
    }
    CloseHandle(hSnap);

    if (filter_mod && filter_mod[0] != '\0' && !matched_filter) {
        out_mod[0] = '\0';
    } else if (out_mod[0] == '\0') {
        strcpy(out_mod, "N/A");
    }
}

static bool parse_filter(const char *str, Filter *f) {
    memset(f, 0, sizeof(*f));
    while (*str == ' ' || *str == '"') str++;

    char buf[256];
    strncpy(buf, str, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    size_t blen = strlen(buf);
    if (blen > 0) {
        char *end = buf + blen - 1;
        while (end >= buf && (*end == ' ' || *end == '"')) *end-- = '\0';
    }

    char *p = buf;
    while (*p == ' ') p++;
    char *name_start = p;
    while (*p && *p != ' ') p++;
    if (!*p) return false;
    *p++ = '\0';
    strncpy(f->name, name_start, sizeof(f->name) - 1);

    while (*p == ' ') p++;
    char *op_start = p;
    while (*p && *p != ' ') p++;
    if (*p) *p++ = '\0';
    strncpy(f->op, op_start, sizeof(f->op) - 1);

    while (*p == ' ' || *p == '"') p++;
    char *val_start = p;
    size_t vlen = strlen(val_start);
    if (vlen > 0) {
        char *end = val_start + vlen - 1;
        while (end >= val_start && (*end == ' ' || *end == '"')) *end-- = '\0';
    }
    strncpy(f->value, val_start, sizeof(f->value) - 1);

    static const char *valid_names[] = {
        "PID", "SESSION", "MEMUSAGE", "IMAGENAME", "STATUS", "USERNAME",
        "SESSIONNAME", "WINDOWTITLE", "SERVICES", "MODULES", NULL
    };
    static const char *valid_ops[] = { "eq", "ne", "gt", "lt", "ge", "le", NULL };
    bool valid_name = false;
    for (const char **name = valid_names; *name; name++) {
        if (_stricmp(f->name, *name) == 0) {
            valid_name = true;
            break;
        }
    }
    bool valid_op = false;
    for (const char **op = valid_ops; *op; op++) {
        if (_stricmp(f->op, *op) == 0) {
            valid_op = true;
            break;
        }
    }
    if (!valid_name || !valid_op) return false;
    bool numeric_field = (_stricmp(f->name, "PID") == 0 ||
                          _stricmp(f->name, "SESSION") == 0 ||
                          _stricmp(f->name, "MEMUSAGE") == 0);
    if (numeric_field) {
        char *number_end = NULL;
        errno = 0;
        unsigned long long parsed = _strtoui64(f->value, &number_end, 10);
        (void)parsed;
        if (errno != 0 || !number_end || *number_end != '\0') return false;
    } else if (_stricmp(f->op, "eq") != 0 && _stricmp(f->op, "ne") != 0) {
        return false;
    }
    return (f->name[0] != '\0' && f->op[0] != '\0' && f->value[0] != '\0');
}

static bool eval_filter(const Filter *f, const ProcInfo *p) {
    char name_upper[32];
    strncpy(name_upper, f->name, sizeof(name_upper) - 1);
    name_upper[sizeof(name_upper) - 1] = '\0';
    for (char *c = name_upper; *c; c++) *c = (char)toupper((unsigned char)*c);

    bool is_eq = (_stricmp(f->op, "eq") == 0);
    bool is_ne = (_stricmp(f->op, "ne") == 0);
    bool is_gt = (_stricmp(f->op, "gt") == 0);
    bool is_lt = (_stricmp(f->op, "lt") == 0);
    bool is_ge = (_stricmp(f->op, "ge") == 0);
    bool is_le = (_stricmp(f->op, "le") == 0);

    if (strcmp(name_upper, "PID") == 0) {
        unsigned long target_pid = strtoul(f->value, NULL, 10);
        if (is_eq) return p->pid == target_pid;
        if (is_ne) return p->pid != target_pid;
        if (is_gt) return p->pid > target_pid;
        if (is_lt) return p->pid < target_pid;
        if (is_ge) return p->pid >= target_pid;
        if (is_le) return p->pid <= target_pid;
    } else if (strcmp(name_upper, "SESSION") == 0) {
        unsigned long target_sess = strtoul(f->value, NULL, 10);
        if (is_eq) return p->session_id == target_sess;
        if (is_ne) return p->session_id != target_sess;
        if (is_gt) return p->session_id > target_sess;
        if (is_lt) return p->session_id < target_sess;
        if (is_ge) return p->session_id >= target_sess;
        if (is_le) return p->session_id <= target_sess;
    } else if (strcmp(name_upper, "MEMUSAGE") == 0) {
        unsigned long long target_kb = _strtoui64(f->value, NULL, 10);
        unsigned long long cur_kb = p->mem_bytes / 1024;
        if (is_eq) return cur_kb == target_kb;
        if (is_ne) return cur_kb != target_kb;
        if (is_gt) return cur_kb > target_kb;
        if (is_lt) return cur_kb < target_kb;
        if (is_ge) return cur_kb >= target_kb;
        if (is_le) return cur_kb <= target_kb;
    } else if (strcmp(name_upper, "IMAGENAME") == 0) {
        bool match = wildcard_match(f->value, p->name);
        return is_eq ? match : !match;
    } else if (strcmp(name_upper, "STATUS") == 0) {
        bool match = wildcard_match(f->value, p->status);
        return is_eq ? match : !match;
    } else if (strcmp(name_upper, "USERNAME") == 0) {
        bool match = wildcard_match(f->value, p->username);
        return is_eq ? match : !match;
    } else if (strcmp(name_upper, "SESSIONNAME") == 0) {
        bool match = wildcard_match(f->value, p->session_name);
        return is_eq ? match : !match;
    } else if (strcmp(name_upper, "WINDOWTITLE") == 0) {
        bool match = wildcard_match(f->value, p->window_title);
        return is_eq ? match : !match;
    } else if (strcmp(name_upper, "SERVICES") == 0) {
        bool match = wildcard_match(f->value, p->services);
        return is_eq ? match : !match;
    } else if (strcmp(name_upper, "MODULES") == 0) {
        bool match = wildcard_match(f->value, p->modules);
        return is_eq ? match : !match;
    }

    return false;
}

static ProcInfo *collect_processes(int *out_count, bool need_verbose, bool need_services, bool need_modules, const char *module_filter) {
    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnap == INVALID_HANDLE_VALUE) {
        *out_count = 0;
        return NULL;
    }

    int capacity = 128;
    ProcInfo *list = (ProcInfo *)malloc(capacity * sizeof(ProcInfo));
    if (!list) {
        CloseHandle(hSnap);
        *out_count = 0;
        return NULL;
    }
    int count = 0;

    PROCESSENTRY32 pe;
    pe.dwSize = sizeof(pe);

    if (Process32First(hSnap, &pe)) {
        do {
            if (count >= capacity) {
                int new_cap = capacity * 2;
                ProcInfo *new_list = (ProcInfo *)realloc(list, new_cap * sizeof(ProcInfo));
                if (!new_list) break;
                list = new_list;
                capacity = new_cap;
            }

            ProcInfo *p = &list[count++];
            memset(p, 0, sizeof(*p));
            p->pid = pe.th32ProcessID;
            p->ppid = pe.th32ParentProcessID;
            if (p->pid == 0) {
                strcpy(p->name, "System Idle Process");
            } else {
                strncpy(p->name, pe.szExeFile, sizeof(p->name) - 1);
            }

            /* Session ID and Name */
            if (!ProcessIdToSessionId(p->pid, &p->session_id)) {
                p->session_id = 0;
            }
            if (p->session_id == 0) {
                strcpy(p->session_name, "Services");
            } else {
                strcpy(p->session_name, "Console");
            }

            strcpy(p->status, "Running");
            strcpy(p->username, "N/A");
            strcpy(p->cputime, "0:00:00");
            strcpy(p->window_title, "N/A");
            strcpy(p->services, "N/A");
            strcpy(p->modules, "N/A");

            /* Memory and detail query */
            HANDLE hProc = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, p->pid);
            if (!hProc) {
                hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, p->pid);
            }

            if (hProc) {
                PROCESS_MEMORY_COUNTERS pmc;
                ZeroMemory(&pmc, sizeof(pmc));
                pmc.cb = sizeof(pmc);
                if (GetProcessMemoryInfo(hProc, &pmc, sizeof(pmc))) {
                    p->mem_bytes = pmc.WorkingSetSize;
                }

                if (need_verbose) {
                    /* CPU Time */
                    FILETIME ftC, ftE, ftK, ftU;
                    if (GetProcessTimes(hProc, &ftC, &ftE, &ftK, &ftU)) {
                        ULARGE_INTEGER k, u;
                        k.LowPart = ftK.dwLowDateTime; k.HighPart = ftK.dwHighDateTime;
                        u.LowPart = ftU.dwLowDateTime; u.HighPart = ftU.dwHighDateTime;
                        unsigned long long total_sec = (k.QuadPart + u.QuadPart) / 10000000ULL;
                        unsigned long h = (unsigned long)(total_sec / 3600);
                        unsigned long m = (unsigned long)((total_sec % 3600) / 60);
                        unsigned long s = (unsigned long)(total_sec % 60);
                        snprintf(p->cputime, sizeof(p->cputime), "%lu:%02lu:%02lu", h, m, s);
                    }

                    /* Username */
                    HANDLE hToken = NULL;
                    if (OpenProcessToken(hProc, TOKEN_QUERY, &hToken)) {
                        DWORD tokenLen = 0;
                        GetTokenInformation(hToken, TokenUser, NULL, 0, &tokenLen);
                        if (tokenLen > 0) {
                            TOKEN_USER *tu = (TOKEN_USER *)malloc(tokenLen);
                            if (tu) {
                                if (GetTokenInformation(hToken, TokenUser, tu, tokenLen, &tokenLen)) {
                                    char acc[64], dom[64];
                                    DWORD accLen = sizeof(acc), domLen = sizeof(dom);
                                    SID_NAME_USE use;
                                    if (LookupAccountSidA(NULL, tu->User.Sid, acc, &accLen, dom, &domLen, &use)) {
                                        snprintf(p->username, sizeof(p->username), "%s\\%s", dom, acc);
                                    }
                                }
                                free(tu);
                            }
                        }
                        CloseHandle(hToken);
                    }
                }
                CloseHandle(hProc);
            }

            if (p->pid == 0 || p->pid == 4) {
                strcpy(p->username, "NT AUTHORITY\\SYSTEM");
            }

            if (need_verbose) {
                /* Window title */
                WindowSearch ws;
                memset(&ws, 0, sizeof(ws));
                ws.pid = p->pid;
                EnumWindows(EnumWindowsProc, (LPARAM)&ws);
                if (ws.found) {
                    strncpy(p->window_title, ws.title, sizeof(p->window_title) - 1);
                    p->hwnd = ws.hwnd;
                }
            }

            if (need_services) {
                get_process_services(p->pid, p->services, sizeof(p->services));
            }

            if (need_modules) {
                get_process_modules(p->pid, p->modules, sizeof(p->modules), module_filter);
            }

        } while (Process32Next(hSnap, &pe));
    }

    CloseHandle(hSnap);
    *out_count = count;
    return list;
}

int cmd_tasklist(Shell *self, int argc, char **argv) {
    (void)self;
    char format[16] = "TABLE";
    bool no_header = false;
    bool verbose = false;
    bool services = false;
    bool modules = false;
    char module_name[MAX_PATH] = {0};

    Filter filters[16];
    int filter_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (_stricmp(arg, "/?") == 0 || _stricmp(arg, "-?") == 0) {
            printf("\nTASKLIST [/S system [/U username [/P [password]]]]\n");
            printf("         [/M [module] | /SVC | /V] [/FI filter] [/FO format] [/NH]\n\n");
            printf("Description:\n");
            printf("    This tool displays a list of currently running processes on\n");
            printf("    either a local or remote machine.\n\n");
            printf("Parameter List:\n");
            printf("   /M     [module]         Lists all tasks currently using the given exe/dll name.\n");
            printf("   /SVC                    Displays services hosted in each process.\n");
            printf("   /V                      Displays verbose task information.\n");
            printf("   /FI    filter           Displays a set of tasks that match a given criteria.\n");
            printf("   /FO    format           Specifies output format: TABLE, LIST, CSV.\n");
            printf("   /NH                     Specifies that the Column Header should not be displayed.\n");
            printf("   /?                      Displays this help message.\n\n");
            return 0;
        } else if (_stricmp(arg, "/NH") == 0) {
            no_header = true;
        } else if (_stricmp(arg, "/V") == 0) {
            verbose = true;
        } else if (_stricmp(arg, "/SVC") == 0) {
            services = true;
        } else if (_strnicmp(arg, "/M", 2) == 0) {
            modules = true;
            if (arg[2] == ':' || arg[2] == '=') {
                strncpy(module_name, arg + 3, sizeof(module_name) - 1);
            } else if (i + 1 < argc && argv[i + 1][0] != '/') {
                strncpy(module_name, argv[++i], sizeof(module_name) - 1);
            }
        } else if (_stricmp(arg, "/FO") == 0 && i + 1 < argc) {
            strncpy(format, argv[++i], sizeof(format) - 1);
            for (char *c = format; *c; c++) *c = (char)toupper((unsigned char)*c);
        } else if (_strnicmp(arg, "/FO:", 4) == 0) {
            strncpy(format, arg + 4, sizeof(format) - 1);
            for (char *c = format; *c; c++) *c = (char)toupper((unsigned char)*c);
        } else if (_stricmp(arg, "/FI") == 0 && i + 1 < argc) {
            if (filter_count < 16) {
                if (!parse_filter(argv[++i], &filters[filter_count])) {
                    fprintf(stderr, "ERROR: Invalid filter syntax.\n");
                    return 1;
                } else {
                    filter_count++;
                }
            }
        } else if (_strnicmp(arg, "/FI:", 4) == 0) {
            if (filter_count < 16) {
                if (!parse_filter(arg + 4, &filters[filter_count])) {
                    fprintf(stderr, "ERROR: Invalid filter syntax.\n");
                    return 1;
                } else {
                    filter_count++;
                }
            }
        }
    }

    int count = 0;
    ProcInfo *list = collect_processes(&count, verbose, services, modules, module_name[0] ? module_name : NULL);
    if (!list) {
        printf("INFO: No tasks are currently running to match the specified criteria.\n");
        return 0;
    }

    bool is_csv = (_stricmp(format, "CSV") == 0);
    bool is_list = (_stricmp(format, "LIST") == 0);

    /* Print Header */
    if (!no_header) {
        if (is_csv) {
            if (verbose) {
                printf("\"Image Name\",\"PID\",\"Session Name\",\"Session#\",\"Mem Usage\",\"Status\",\"User Name\",\"CPU Time\",\"Window Title\"\n");
            } else if (services) {
                printf("\"Image Name\",\"PID\",\"Services\"\n");
            } else if (modules) {
                printf("\"Image Name\",\"PID\",\"Modules\"\n");
            } else {
                printf("\"Image Name\",\"PID\",\"Session Name\",\"Session#\",\"Mem Usage\"\n");
            }
        } else if (!is_list) {
            /* TABLE format */
            if (verbose) {
                printf("%-25.25s %8s %-16.16s %11s %12s %-15.15s %-50.50s %12s %s\n",
                       "Image Name", "PID", "Session Name", "Session#", "Mem Usage", "Status", "User Name", "CPU Time", "Window Title");
                printf("========================= ======== ================ =========== ============ =============== ================================================== ============ ========================================================================\n");
            } else if (services) {
                printf("%-25.25s %8s %s\n", "Image Name", "PID", "Services");
                printf("========================= ======== ====================================================================================\n");
            } else if (modules) {
                printf("%-25.25s %8s %s\n", "Image Name", "PID", "Modules");
                printf("========================= ======== ====================================================================================\n");
            } else {
                printf("%-25.25s %8s %-16.16s %11s %12s\n",
                       "Image Name", "PID", "Session Name", "Session#", "Mem Usage");
                printf("========================= ======== ================ =========== ============\n");
            }
        }
    }

    int displayed = 0;
    for (int i = 0; i < count; i++) {
        ProcInfo *p = &list[i];

        /* Skip module filtering mismatches */
        if (modules && module_name[0] != '\0' && p->modules[0] == '\0') {
            continue;
        }

        /* Filter evaluation */
        bool pass = true;
        for (int f = 0; f < filter_count; f++) {
            if (!eval_filter(&filters[f], p)) {
                pass = false;
                break;
            }
        }
        if (!pass) continue;
        displayed++;

        char mem_str[32];
        char comma_kb[32];
        cmd_format_commas(p->mem_bytes / 1024, comma_kb, sizeof(comma_kb));
        snprintf(mem_str, sizeof(mem_str), "%s K", comma_kb);

        if (is_csv) {
            if (verbose) {
                printf("\"%s\",\"%lu\",\"%s\",\"%lu\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\"\n",
                       p->name, p->pid, p->session_name, p->session_id, mem_str,
                       p->status, p->username, p->cputime, p->window_title);
            } else if (services) {
                printf("\"%s\",\"%lu\",\"%s\"\n", p->name, p->pid, p->services);
            } else if (modules) {
                printf("\"%s\",\"%lu\",\"%s\"\n", p->name, p->pid, p->modules);
            } else {
                printf("\"%s\",\"%lu\",\"%s\",\"%lu\",\"%s\"\n",
                       p->name, p->pid, p->session_name, p->session_id, mem_str);
            }
        } else if (is_list) {
            printf("Image Name:   %s\n", p->name);
            printf("PID:          %lu\n", p->pid);
            if (services) {
                printf("Services:     %s\n", p->services);
            } else if (modules) {
                printf("Modules:      %s\n", p->modules);
            } else {
                printf("Session Name: %s\n", p->session_name);
                printf("Session#:     %lu\n", p->session_id);
                printf("Mem Usage:    %s\n", mem_str);
                if (verbose) {
                    printf("Status:       %s\n", p->status);
                    printf("User Name:    %s\n", p->username);
                    printf("CPU Time:     %s\n", p->cputime);
                    printf("Window Title: %s\n", p->window_title);
                }
            }
            printf("\n");
        } else {
            /* TABLE */
            if (verbose) {
                printf("%-25.25s %8lu %-16.16s %11lu %12s %-15.15s %-50.50s %12s %s\n",
                       p->name, p->pid, p->session_name, p->session_id, mem_str,
                       p->status, p->username, p->cputime, p->window_title);
            } else if (services) {
                printf("%-25.25s %8lu %s\n", p->name, p->pid, p->services);
            } else if (modules) {
                printf("%-25.25s %8lu %s\n", p->name, p->pid, p->modules);
            } else {
                printf("%-25.25s %8lu %-16.16s %11lu %12s\n",
                       p->name, p->pid, p->session_name, p->session_id, mem_str);
            }
        }
    }

    free(list);
    if (displayed == 0 && filter_count > 0) {
        printf("INFO: No tasks are currently running to match the specified criteria.\n");
    }

    fflush(stdout);
    return 0;
}

static bool terminate_single_pid(DWORD pid, DWORD parent_pid, bool force, bool is_child) {
    if (pid == 0 || pid == 4) {
        printf("ERROR: The process with PID %lu could not be terminated.\nReason: Access is denied.\n", pid);
        return false;
    }

    if (!force) {
        HANDLE hWait = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!hWait) {
            DWORD err = GetLastError();
            printf("ERROR: The process with PID %lu could not be signaled (Win32 error %lu).\n",
                   pid, err);
            return false;
        }

        WindowSearch ws;
        memset(&ws, 0, sizeof(ws));
        ws.pid = pid;
        EnumWindows(EnumWindowsProc, (LPARAM)&ws);
        if (ws.found && ws.hwnd) {
            if (!PostMessageA(ws.hwnd, WM_CLOSE, 0, 0)) {
                DWORD err = GetLastError();
                CloseHandle(hWait);
                printf("ERROR: The process with PID %lu could not be signaled (Win32 error %lu).\n",
                       pid, err);
                return false;
            }
            DWORD wait_result = WaitForSingleObject(hWait, 5000);
            CloseHandle(hWait);
            if (wait_result == WAIT_OBJECT_0) {
                printf("SUCCESS: Sent termination signal to process with PID %lu.\n", pid);
                return true;
            }
            printf("ERROR: The process with PID %lu did not terminate after receiving WM_CLOSE (use /F).\n",
                   pid);
            return false;
        } else {
            CloseHandle(hWait);
            printf("ERROR: The process with PID %lu could not be terminated.\nReason: This process can only be terminated forcefully (use /F option).\n", pid);
            return false;
        }
    }

    HANDLE hProc = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
    if (!hProc) {
        DWORD err = GetLastError();
        if (err == ERROR_ACCESS_DENIED) {
            printf("ERROR: The process with PID %lu could not be terminated.\nReason: Access is denied.\n", pid);
        } else {
            printf("ERROR: The process with PID %lu not found.\n", pid);
        }
        return false;
    }

    BOOL ret = TerminateProcess(hProc, 1);
    DWORD term_error = ret ? ERROR_SUCCESS : GetLastError();
    if (ret && WaitForSingleObject(hProc, 5000) != WAIT_OBJECT_0) {
        ret = FALSE;
        term_error = WAIT_TIMEOUT;
    }
    CloseHandle(hProc);

    if (ret) {
        if (is_child) {
            printf("SUCCESS: The process with PID %lu (child process of PID %lu) has been terminated.\n", pid, parent_pid);
        } else {
            printf("SUCCESS: The process with PID %lu has been terminated.\n", pid);
        }
        return true;
    } else {
        printf("ERROR: The process with PID %lu could not be terminated (Win32 error %lu).\n",
               pid, term_error);
        return false;
    }
}

static bool kill_tree_recursive_internal(DWORD target_pid, const ProcInfo *list, int count,
                                          bool force, int depth) {
    if (depth >= 64) return false;
    bool ok = true;
    for (int i = 0; i < count; i++) {
        if (list[i].ppid == target_pid && list[i].pid != target_pid && list[i].pid != 0) {
            if (!kill_tree_recursive_internal(list[i].pid, list, count, force, depth + 1)) ok = false;
            if (!terminate_single_pid(list[i].pid, target_pid, force, true)) ok = false;
        }
    }
    return ok;
}

static bool kill_tree_recursive(DWORD target_pid, const ProcInfo *list, int count, bool force) {
    return kill_tree_recursive_internal(target_pid, list, count, force, 0);
}

int cmd_taskkill(Shell *self, int argc, char **argv) {
    (void)self;
    bool force = false;
    bool tree = false;

    DWORD target_pids[64];
    int pid_count = 0;

    char target_images[64][MAX_PATH];
    int image_count = 0;

    Filter filters[16];
    int filter_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (_stricmp(arg, "/?") == 0 || _stricmp(arg, "-?") == 0) {
            printf("\nTASKKILL [/S system [/U username [/P [password]]]]\n");
            printf("         { [/FI filter] [/PID processid | /IM imagename] } [/T] [/F]\n\n");
            printf("Description:\n");
            printf("    This tool is used to terminate tasks by process id (PID) or image name.\n\n");
            printf("Parameter List:\n");
            printf("    /PID  processid        Specifies the PID of the process to be terminated.\n");
            printf("    /IM   imagename        Specifies the image name of the process to be terminated.\n");
            printf("    /T                     Terminates the specified process and any child processes.\n");
            printf("    /F                     Specifies to forcefully terminate the process(es).\n");
            printf("    /FI   filter           Applies a filter to select a set of tasks.\n");
            printf("    /?                     Displays this help message.\n\n");
            return 0;
        } else if (_stricmp(arg, "/F") == 0) {
            force = true;
        } else if (_stricmp(arg, "/T") == 0) {
            tree = true;
        } else if (_stricmp(arg, "/PID") == 0 && i + 1 < argc) {
            if (pid_count < 64) {
                char *endp = NULL;
                unsigned long val = strtoul(argv[++i], &endp, 10);
                if (endp == argv[i] || *endp != '\0') {
                    fprintf(stderr, "ERROR: Invalid PID '%s'.\n", argv[i]);
                    return 1;
                }
                target_pids[pid_count++] = (DWORD)val;
            }
        } else if (_strnicmp(arg, "/PID:", 5) == 0) {
            if (pid_count < 64) {
                char *endp = NULL;
                unsigned long val = strtoul(arg + 5, &endp, 10);
                if (endp == arg + 5 || *endp != '\0') {
                    fprintf(stderr, "ERROR: Invalid PID '%s'.\n", arg + 5);
                    return 1;
                }
                target_pids[pid_count++] = (DWORD)val;
            }
        } else if (_stricmp(arg, "/IM") == 0 && i + 1 < argc) {
            if (image_count < 64) {
                strncpy(target_images[image_count], argv[++i], MAX_PATH - 1);
                target_images[image_count][MAX_PATH - 1] = '\0';
                image_count++;
            }
        } else if (_strnicmp(arg, "/IM:", 4) == 0) {
            if (image_count < 64) {
                strncpy(target_images[image_count], arg + 4, MAX_PATH - 1);
                target_images[image_count][MAX_PATH - 1] = '\0';
                image_count++;
            }
        } else if (_stricmp(arg, "/FI") == 0 && i + 1 < argc) {
            if (filter_count < 16) {
                if (!parse_filter(argv[++i], &filters[filter_count])) {
                    fprintf(stderr, "ERROR: Invalid filter syntax.\n");
                    return 1;
                } else {
                    filter_count++;
                }
            }
        } else if (_strnicmp(arg, "/FI:", 4) == 0) {
            if (filter_count < 16) {
                if (!parse_filter(arg + 4, &filters[filter_count])) {
                    fprintf(stderr, "ERROR: Invalid filter syntax.\n");
                    return 1;
                } else {
                    filter_count++;
                }
            }
        }
    }

    if (pid_count == 0 && image_count == 0 && filter_count == 0) {
        printf("ERROR: Invalid syntax. /PID, /IM, or /FI switch must be specified.\n");
        printf("Type \"TASKKILL /?\" for usage.\n");
        return 1;
    }

    int proc_count = 0;
    ProcInfo *procs = collect_processes(&proc_count, true, false, false, NULL);
    if (!procs) {
        printf("ERROR: Could not enumerate system processes.\n");
        return 1;
    }

    int killed_total = 0;
    bool had_failure = false;

    /* Handle direct /PID */
    for (int p = 0; p < pid_count; p++) {
        DWORD target = target_pids[p];
        bool found = false;
        for (int i = 0; i < proc_count; i++) {
            if (procs[i].pid == target) {
                found = true;
                if (tree) {
                    if (!kill_tree_recursive(target, procs, proc_count, force)) had_failure = true;
                }
                if (terminate_single_pid(target, 0, force, false)) {
                    killed_total++;
                } else {
                    had_failure = true;
                }
                break;
            }
        }
        if (!found) {
            printf("ERROR: The process with PID %lu not found.\n", target);
            had_failure = true;
        }
    }

    /* Handle direct /IM */
    for (int m = 0; m < image_count; m++) {
        const char *target_im = target_images[m];
        int found_for_im = 0;
        for (int i = 0; i < proc_count; i++) {
            if (wildcard_match(target_im, procs[i].name)) {
                found_for_im++;
                if (tree) {
                    if (!kill_tree_recursive(procs[i].pid, procs, proc_count, force)) had_failure = true;
                }
                if (terminate_single_pid(procs[i].pid, 0, force, false)) {
                    killed_total++;
                } else {
                    had_failure = true;
                }
            }
        }
        if (found_for_im == 0) {
            printf("ERROR: The process \"%s\" not found.\n", target_im);
            had_failure = true;
        }
    }

    /* Handle /FI filters */
    if (filter_count > 0 && pid_count == 0 && image_count == 0) {
        int filter_matched = 0;
        for (int i = 0; i < proc_count; i++) {
            bool pass = true;
            for (int f = 0; f < filter_count; f++) {
                if (!eval_filter(&filters[f], &procs[i])) {
                    pass = false;
                    break;
                }
            }
            if (pass) {
                filter_matched++;
                if (tree) {
                    if (!kill_tree_recursive(procs[i].pid, procs, proc_count, force)) had_failure = true;
                }
                if (terminate_single_pid(procs[i].pid, 0, force, false)) {
                    killed_total++;
                } else {
                    had_failure = true;
                }
            }
        }
        if (filter_matched == 0) {
            printf("INFO: No tasks are currently running to match the specified criteria.\n");
        }
    }

    free(procs);
    fflush(stdout);
    return (killed_total > 0 && !had_failure) ? 0 : 1;
}
