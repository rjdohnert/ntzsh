/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "job_control.h"
#include "shell.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <tlhelp32.h>

typedef LONG (NTAPI *pfnNtSuspendProcess)(HANDLE ProcessHandle);
typedef LONG (NTAPI *pfnNtResumeProcess)(HANDLE ProcessHandle);
typedef ULONG (NTAPI *pfnRtlNtStatusToDosError)(LONG status);

typedef struct ProcessLink {
    DWORD pid;
    DWORD parent_pid;
} ProcessLink;

static bool set_process_suspended(HANDLE hProcess, HANDLE hThread, bool suspend) {
    if (!hProcess) return false;

    HMODULE hNtdll = GetModuleHandleA("ntdll.dll");
    FARPROC proc = hNtdll
        ? GetProcAddress(hNtdll, suspend ? "NtSuspendProcess" : "NtResumeProcess")
        : NULL;
    if (proc) {
        LONG status = suspend
            ? ((pfnNtSuspendProcess)proc)(hProcess)
            : ((pfnNtResumeProcess)proc)(hProcess);
        if (status < 0) {
            pfnRtlNtStatusToDosError convert_error =
                (pfnRtlNtStatusToDosError)GetProcAddress(
                    hNtdll, "RtlNtStatusToDosError");
            SetLastError(convert_error ? convert_error(status) : ERROR_GEN_FAILURE);
        }
        return status >= 0;
    }

    if (!hThread) return false;
    if (suspend) {
        return SuspendThread(hThread) != (DWORD)-1;
    }
    return ResumeThread(hThread) != (DWORD)-1;
}

static bool set_job_suspended(Job *j, bool suspend) {
    if (!j || !j->hProcess) return false;

    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return set_process_suspended(j->hProcess, j->hThread, suspend);
    }

    size_t link_cap = 1024;
    size_t link_count = 0;
    ProcessLink *links = (ProcessLink *)malloc(sizeof(ProcessLink) * link_cap);
    if (!links) {
        CloseHandle(snapshot);
        return set_process_suspended(j->hProcess, j->hThread, suspend);
    }

    PROCESSENTRY32 entry;
    entry.dwSize = sizeof(entry);
    if (Process32First(snapshot, &entry)) {
        do {
            if (link_count == link_cap) {
                size_t new_cap = link_cap * 2;
                ProcessLink *grown = (ProcessLink *)realloc(links, sizeof(ProcessLink) * new_cap);
                if (!grown) break;
                links = grown;
                link_cap = new_cap;
            }
            links[link_count].pid = entry.th32ProcessID;
            links[link_count].parent_pid = entry.th32ParentProcessID;
            link_count++;
        } while (Process32Next(snapshot, &entry));
    }
    CloseHandle(snapshot);

    DWORD *descendants = (DWORD *)malloc(sizeof(DWORD) * (link_count + 1));
    bool *is_descendant = (bool *)calloc(link_count + 1, sizeof(bool));
    if (!descendants || !is_descendant) {
        free(links);
        free(descendants);
        free(is_descendant);
        return set_process_suspended(j->hProcess, j->hThread, suspend);
    }

    size_t descendant_count = 0;
    bool added;
    do {
        added = false;
        for (size_t i = 0; i < link_count; i++) {
            bool child_of_tree = links[i].parent_pid == j->pid;
            for (size_t p = 0; p < link_count && !child_of_tree; p++) {
                if (is_descendant[p] && links[i].parent_pid == links[p].pid) {
                    child_of_tree = true;
                }
            }
            if (child_of_tree && !is_descendant[i]) {
                is_descendant[i] = true;
                added = true;
            }
        }
    } while (added);
    for (size_t i = 0; i < link_count; i++) {
        if (is_descendant[i]) descendants[descendant_count++] = links[i].pid;
    }

    HANDLE *affected = (HANDLE *)malloc(sizeof(HANDLE) * (descendant_count + 1));
    bool success = true;
    size_t changed = 0;
    bool root_changed = false;
    if (!affected) {
        success = set_process_suspended(j->hProcess, j->hThread, suspend);
        goto cleanup;
    }

    if (suspend) {
        for (size_t i = descendant_count; i-- > 0;) {
            HANDLE child = OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, descendants[i]);
            if (!child) {
                if (GetLastError() == ERROR_INVALID_PARAMETER) continue;
                success = false;
                break;
            }
            if (set_process_suspended(child, NULL, true)) {
                affected[changed++] = child;
            } else {
                CloseHandle(child);
                success = false;
                break;
            }
        }
        if (success && set_process_suspended(j->hProcess, j->hThread, true)) {
            root_changed = true;
        } else if (success) {
            success = false;
        }
    } else {
        if (set_process_suspended(j->hProcess, j->hThread, false)) {
            root_changed = true;
        } else {
            success = false;
        }
        for (size_t i = 0; success && i < descendant_count; i++) {
            HANDLE child = OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, descendants[i]);
            if (!child) {
                if (GetLastError() == ERROR_INVALID_PARAMETER) continue;
                success = false;
                break;
            }
            if (set_process_suspended(child, NULL, false)) {
                affected[changed++] = child;
            } else {
                CloseHandle(child);
                success = false;
            }
        }
    }

    if (!success) {
        DWORD operation_error = GetLastError();
        if (root_changed) set_process_suspended(j->hProcess, j->hThread, !suspend);
        for (size_t i = 0; i < changed; i++) {
            set_process_suspended(affected[i], NULL, !suspend);
        }
        SetLastError(operation_error);
    }
    for (size_t i = 0; i < changed; i++) {
        CloseHandle(affected[i]);
    }

cleanup:
    free(affected);
    free(links);
    free(descendants);
    free(is_descendant);
    return success;
}

JobManager *job_mgr_create(void) {
    JobManager *mgr = (JobManager *)calloc(1, sizeof(JobManager));
    if (mgr) {
        mgr->next_job_id = 1;
        mgr->last_bg_pid = 0;
        mgr->count = 0;
    }
    return mgr;
}

void job_mgr_destroy(JobManager *mgr) {
    if (!mgr) return;
    for (int i = 0; i < NTZSH_MAX_JOBS; i++) {
        if (mgr->jobs[i].id > 0) {
            if (mgr->jobs[i].hJob) CloseHandle(mgr->jobs[i].hJob);
            if (mgr->jobs[i].hProcess) CloseHandle(mgr->jobs[i].hProcess);
            if (mgr->jobs[i].hThread) CloseHandle(mgr->jobs[i].hThread);
        }
    }
    free(mgr);
}

static void update_current_previous(JobManager *mgr) {
    int cur_idx = -1;
    int prev_idx = -1;

    for (int i = NTZSH_MAX_JOBS - 1; i >= 0; i--) {
        if (mgr->jobs[i].id > 0 && mgr->jobs[i].state != JOB_DONE) {
            if (cur_idx == -1) cur_idx = i;
            else if (prev_idx == -1) { prev_idx = i; break; }
        }
    }

    for (int i = 0; i < NTZSH_MAX_JOBS; i++) {
        mgr->jobs[i].is_current = (i == cur_idx);
        mgr->jobs[i].is_previous = (i == prev_idx);
    }
}

int job_mgr_add(JobManager *mgr, DWORD pid, HANDLE hProcess, HANDLE hThread, const char *cmdline) {
    if (!mgr) return -1;
    job_mgr_update(mgr);

    int slot = -1;
    for (int i = 0; i < NTZSH_MAX_JOBS; i++) {
        if (mgr->jobs[i].id == 0) {
            slot = i;
            break;
        }
    }
    if (slot == -1) {
        fprintf(stderr, "ntzsh: job table full\n");
        return -1;
    }

    Job *j = &mgr->jobs[slot];
    j->id = mgr->next_job_id++;
    j->pid = pid;
    j->hProcess = hProcess;
    j->hThread = hThread;
    j->hJob = CreateJobObjectW(NULL, NULL);
    if (j->hJob && hProcess) {
        AssignProcessToJobObject(j->hJob, hProcess);
    }
    j->state = JOB_RUNNING;
    j->exit_code = 0;
    j->notified = false;
    strncpy(j->cmdline, cmdline ? cmdline : "", sizeof(j->cmdline) - 1);
    j->cmdline[sizeof(j->cmdline) - 1] = '\0';

    mgr->last_bg_pid = pid;
    mgr->count++;

    update_current_previous(mgr);
    return j->id;
}

void job_mgr_remove(JobManager *mgr, int id) {
    if (!mgr) return;
    for (int i = 0; i < NTZSH_MAX_JOBS; i++) {
        if (mgr->jobs[i].id == id) {
            if (mgr->jobs[i].hJob) CloseHandle(mgr->jobs[i].hJob);
            if (mgr->jobs[i].hProcess) CloseHandle(mgr->jobs[i].hProcess);
            if (mgr->jobs[i].hThread) CloseHandle(mgr->jobs[i].hThread);
            memset(&mgr->jobs[i], 0, sizeof(Job));
            mgr->count--;
            break;
        }
    }
    update_current_previous(mgr);
}

void job_mgr_update(JobManager *mgr) {
    if (!mgr) return;
    for (int i = 0; i < NTZSH_MAX_JOBS; i++) {
        Job *j = &mgr->jobs[i];
        if (j->id > 0 && j->state == JOB_RUNNING) {
            DWORD exit_code = 0;
            if (GetExitCodeProcess(j->hProcess, &exit_code)) {
                if (exit_code != STILL_ACTIVE) {
                    j->state = JOB_DONE;
                    j->exit_code = (int)exit_code;
                }
            }
        }
    }
    update_current_previous(mgr);
}

int job_mgr_notify(JobManager *mgr) {
    if (!mgr) return 0;
    job_mgr_update(mgr);
    int done_count = 0;

    for (int i = 0; i < NTZSH_MAX_JOBS; i++) {
        Job *j = &mgr->jobs[i];
        if (j->id > 0 && j->state == JOB_DONE && !j->notified) {
            char mark = j->is_current ? '+' : (j->is_previous ? '-' : ' ');
            if (j->exit_code == 0) {
                printf("[%d]%c  Done                    %s\n", j->id, mark, j->cmdline);
            } else {
                printf("[%d]%c  Exit %-3d                %s\n", j->id, mark, j->exit_code, j->cmdline);
            }
            j->notified = true;
            done_count++;
            job_mgr_remove(mgr, j->id);
        }
    }
    fflush(stdout);
    return done_count;
}

Job *job_mgr_get_current(JobManager *mgr) {
    if (!mgr) return NULL;
    job_mgr_update(mgr);
    for (int i = NTZSH_MAX_JOBS - 1; i >= 0; i--) {
        if (mgr->jobs[i].id > 0 && mgr->jobs[i].is_current) {
            return &mgr->jobs[i];
        }
    }
    for (int i = NTZSH_MAX_JOBS - 1; i >= 0; i--) {
        if (mgr->jobs[i].id > 0) return &mgr->jobs[i];
    }
    return NULL;
}

Job *job_mgr_get_previous(JobManager *mgr) {
    if (!mgr) return NULL;
    job_mgr_update(mgr);
    for (int i = NTZSH_MAX_JOBS - 1; i >= 0; i--) {
        if (mgr->jobs[i].id > 0 && mgr->jobs[i].is_previous) {
            return &mgr->jobs[i];
        }
    }
    return NULL;
}

Job *job_mgr_find(JobManager *mgr, const char *spec) {
    if (!mgr || !spec) return NULL;
    job_mgr_update(mgr);

    while (*spec == ' ' || *spec == '\t') spec++;

    if (*spec == '\0' || strcmp(spec, "%") == 0 || strcmp(spec, "%+") == 0 || strcmp(spec, "+") == 0) {
        return job_mgr_get_current(mgr);
    }
    if (strcmp(spec, "%-") == 0 || strcmp(spec, "-") == 0) {
        return job_mgr_get_previous(mgr);
    }

    /* By Job ID: e.g. "%1" or "1" */
    const char *num_p = (*spec == '%') ? spec + 1 : spec;
    if (isdigit((unsigned char)*num_p)) {
        int target_id = atoi(num_p);
        if (target_id > 0) {
            for (int i = 0; i < NTZSH_MAX_JOBS; i++) {
                if (mgr->jobs[i].id == target_id) return &mgr->jobs[i];
            }
        }
    }

    /* By PID */
    DWORD target_pid = (DWORD)strtoul(spec, NULL, 10);
    if (target_pid > 0) {
        for (int i = 0; i < NTZSH_MAX_JOBS; i++) {
            if (mgr->jobs[i].id > 0 && mgr->jobs[i].pid == target_pid) return &mgr->jobs[i];
        }
    }

    /* By Command prefix: e.g. "%sleep" or "%notepad" */
    const char *prefix = (*spec == '%') ? spec + 1 : spec;
    for (int i = 0; i < NTZSH_MAX_JOBS; i++) {
        if (mgr->jobs[i].id > 0 && _strnicmp(mgr->jobs[i].cmdline, prefix, strlen(prefix)) == 0) {
            return &mgr->jobs[i];
        }
    }

    return NULL;
}

/* ========================================================================= */
/*                          BUILTIN COMMANDS                                 */
/* ========================================================================= */

int cmd_jobs(Shell *self, int argc, char **argv) {
    if (!self || !self->job_mgr) return 0;
    job_mgr_update(self->job_mgr);

    bool list_pids = false;    /* -l */
    bool pids_only = false;    /* -p */
    bool running_only = false; /* -r */
    bool stopped_only = false; /* -s */

    char *specs[16];
    int spec_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '-' && arg[1] != '\0') {
            for (const char *c = arg + 1; *c; c++) {
                if (*c == 'l') list_pids = true;
                else if (*c == 'p') pids_only = true;
                else if (*c == 'r') running_only = true;
                else if (*c == 's') stopped_only = true;
            }
        } else {
            if (spec_count < 16) specs[spec_count++] = (char *)arg;
        }
    }

    if (spec_count > 0) {
        for (int s = 0; s < spec_count; s++) {
            Job *j = job_mgr_find(self->job_mgr, specs[s]);
            if (!j) {
                fprintf(stderr, "jobs: no such job: %s\n", specs[s]);
                continue;
            }
            if (running_only && j->state != JOB_RUNNING) continue;
            if (stopped_only && j->state != JOB_STOPPED) continue;

            char mark = j->is_current ? '+' : (j->is_previous ? '-' : ' ');
            const char *state_str = (j->state == JOB_RUNNING) ? "Running" :
                                    ((j->state == JOB_STOPPED) ? "Stopped" : "Done");

            if (pids_only) {
                printf("%lu\n", j->pid);
            } else if (list_pids) {
                printf("[%d]%c %-6lu %-20s %s\n", j->id, mark, j->pid, state_str, j->cmdline);
            } else {
                printf("[%d]%c  %-20s %s\n", j->id, mark, state_str, j->cmdline);
            }
        }
        fflush(stdout);
        return 0;
    }

    for (int i = 0; i < NTZSH_MAX_JOBS; i++) {
        Job *j = &self->job_mgr->jobs[i];
        if (j->id > 0) {
            if (running_only && j->state != JOB_RUNNING) continue;
            if (stopped_only && j->state != JOB_STOPPED) continue;

            char mark = j->is_current ? '+' : (j->is_previous ? '-' : ' ');
            const char *state_str = (j->state == JOB_RUNNING) ? "Running" :
                                    ((j->state == JOB_STOPPED) ? "Stopped" : "Done");

            if (pids_only) {
                printf("%lu\n", j->pid);
            } else if (list_pids) {
                printf("[%d]%c %-6lu %-20s %s\n", j->id, mark, j->pid, state_str, j->cmdline);
            } else {
                printf("[%d]%c  %-20s %s\n", j->id, mark, state_str, j->cmdline);
            }
        }
    }
    fflush(stdout);
    return 0;
}

int cmd_fg(Shell *self, int argc, char **argv) {
    if (!self || !self->job_mgr) return 1;

    const char *spec = (argc > 1) ? argv[1] : "%+";
    Job *j = job_mgr_find(self->job_mgr, spec);
    if (!j) {
        fprintf(stderr, "fg: no such job: %s\n", spec);
        return 1;
    }

    /* Print command line being brought to foreground */
    printf("%s\n", j->cmdline);
    fflush(stdout);

    /* If stopped, resume process */
    if (j->state == JOB_STOPPED) {
        if (!set_job_suspended(j, false)) {
            fprintf(stderr, "fg: failed to resume job %d (Win32 error %lu)\n",
                    j->id, GetLastError());
            return 1;
        }
        j->state = JOB_RUNNING;
    }

    /* Wait for foreground execution to complete */
    DWORD wait_result = WaitForSingleObject(j->hProcess, INFINITE);
    if (wait_result == WAIT_FAILED) {
        fprintf(stderr, "fg: wait failed for job %d (Win32 error %lu)\n",
                j->id, GetLastError());
        return 1;
    }

    DWORD exit_code = 0;
    if (!GetExitCodeProcess(j->hProcess, &exit_code)) {
        fprintf(stderr, "fg: failed to read exit status for job %d (Win32 error %lu)\n",
                j->id, GetLastError());
        return 1;
    }

    int ret = (int)exit_code;
    self->last_exit_code = ret;

    job_mgr_remove(self->job_mgr, j->id);
    return ret;
}

int cmd_bg(Shell *self, int argc, char **argv) {
    if (!self || !self->job_mgr) return 1;

    int ret = 0;
    if (argc <= 1) {
        Job *j = job_mgr_find(self->job_mgr, "%+");
        if (!j) {
            fprintf(stderr, "bg: no current job\n");
            return 1;
        }
        if (j->state == JOB_STOPPED) {
            if (!set_job_suspended(j, false)) {
                fprintf(stderr, "bg: failed to resume job %d (Win32 error %lu)\n",
                        j->id, GetLastError());
                return 1;
            }
        }
        j->state = JOB_RUNNING;
        char mark = j->is_current ? '+' : (j->is_previous ? '-' : ' ');
        printf("[%d]%c %s &\n", j->id, mark, j->cmdline);
        fflush(stdout);
        return 0;
    }

    for (int i = 1; i < argc; i++) {
        Job *j = job_mgr_find(self->job_mgr, argv[i]);
        if (!j) {
            fprintf(stderr, "bg: no such job: %s\n", argv[i]);
            ret = 1;
            continue;
        }
        if (j->state == JOB_STOPPED) {
            if (!set_job_suspended(j, false)) {
                fprintf(stderr, "bg: failed to resume job %d (Win32 error %lu)\n",
                        j->id, GetLastError());
                ret = 1;
                continue;
            }
        }
        j->state = JOB_RUNNING;
        char mark = j->is_current ? '+' : (j->is_previous ? '-' : ' ');
        printf("[%d]%c %s &\n", j->id, mark, j->cmdline);
    }
    fflush(stdout);
    return ret;
}

int cmd_stop(Shell *self, int argc, char **argv) {
    if (!self || !self->job_mgr) return 1;

    int ret = 0;
    if (argc <= 1) {
        Job *j = job_mgr_find(self->job_mgr, "%+");
        if (!j) {
            fprintf(stderr, "stop: no current job\n");
            return 1;
        }
        if (j->state == JOB_RUNNING) {
            if (!set_job_suspended(j, true)) {
                fprintf(stderr, "stop: failed to suspend job %d (Win32 error %lu)\n",
                        j->id, GetLastError());
                return 1;
            }
            j->state = JOB_STOPPED;
        }
        char mark = j->is_current ? '+' : (j->is_previous ? '-' : ' ');
        printf("[%d]%c + suspended  %s\n", j->id, mark, j->cmdline);
        fflush(stdout);
        return 0;
    }

    for (int i = 1; i < argc; i++) {
        Job *j = job_mgr_find(self->job_mgr, argv[i]);
        if (!j) {
            fprintf(stderr, "stop: no such job: %s\n", argv[i]);
            ret = 1;
            continue;
        }
        if (j->state == JOB_RUNNING) {
            if (!set_job_suspended(j, true)) {
                fprintf(stderr, "stop: failed to suspend job %d (Win32 error %lu)\n",
                        j->id, GetLastError());
                ret = 1;
                continue;
            }
            j->state = JOB_STOPPED;
        }
        char mark = j->is_current ? '+' : (j->is_previous ? '-' : ' ');
        printf("[%d]%c + suspended  %s\n", j->id, mark, j->cmdline);
    }
    fflush(stdout);
    return ret;
}

int cmd_wait(Shell *self, int argc, char **argv) {
    if (!self || !self->job_mgr) return 0;
    job_mgr_update(self->job_mgr);

    if (argc <= 1) {
        /* Wait for all active background jobs */
        HANDLE procs[NTZSH_MAX_JOBS];
        DWORD ph_count = 0;
        bool has_stopped = false;
        for (int i = 0; i < NTZSH_MAX_JOBS; i++) {
            Job *j = &self->job_mgr->jobs[i];
            if (j->id > 0 && j->state == JOB_RUNNING) {
                procs[ph_count++] = j->hProcess;
            } else if (j->id > 0 && j->state == JOB_STOPPED) {
                has_stopped = true;
            }
        }
        if (ph_count > 0) {
            DWORD wait_result = WaitForMultipleObjects(ph_count, procs, TRUE, INFINITE);
            if (wait_result == WAIT_FAILED) {
                fprintf(stderr, "wait: failed waiting for jobs (Win32 error %lu)\n",
                        GetLastError());
                self->last_exit_code = 1;
                return 1;
            }
            job_mgr_update(self->job_mgr);
            for (int i = 0; i < NTZSH_MAX_JOBS; i++) {
                Job *j = &self->job_mgr->jobs[i];
                if (j->id > 0 && j->state != JOB_DONE) {
                    for (DWORD p = 0; p < ph_count; p++) {
                        if (j->hProcess == procs[p]) {
                            fprintf(stderr, "wait: wait completed but job %d is still active\n",
                                    j->id);
                            self->last_exit_code = 1;
                            return 1;
                        }
                    }
                }
            }
        }
        if (has_stopped) {
            fprintf(stderr, "wait: stopped jobs are still active; resume or terminate them first\n");
            self->last_exit_code = 1;
            return 1;
        }
        self->last_exit_code = 0;
        return 0;
    }

    int last_exit = 0;
    for (int a = 1; a < argc; a++) {
        Job *j = job_mgr_find(self->job_mgr, argv[a]);
        if (j) {
            if (j->state == JOB_RUNNING) {
                DWORD wait_result = WaitForSingleObject(j->hProcess, INFINITE);
                if (wait_result == WAIT_FAILED) {
                    fprintf(stderr, "wait: failed waiting for job %d (Win32 error %lu)\n",
                            j->id, GetLastError());
                    last_exit = 1;
                    continue;
                }
                DWORD code = 0;
                if (!GetExitCodeProcess(j->hProcess, &code)) {
                    fprintf(stderr, "wait: failed to read exit status for job %d (Win32 error %lu)\n",
                            j->id, GetLastError());
                    last_exit = 1;
                    continue;
                }
                j->state = JOB_DONE;
                j->exit_code = (int)code;
                last_exit = j->exit_code;
                job_mgr_remove(self->job_mgr, j->id);
            } else if (j->state == JOB_STOPPED) {
                fprintf(stderr, "wait: job %d is stopped; resume or terminate it first\n", j->id);
                last_exit = 1;
            } else {
                last_exit = j->exit_code;
                job_mgr_remove(self->job_mgr, j->id);
            }
        } else {
            /* Try waiting on raw PID */
            DWORD pid = (DWORD)strtoul(argv[a], NULL, 10);
            if (pid > 0) {
                HANDLE h = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_INFORMATION, FALSE, pid);
                if (h) {
                    DWORD wait_result = WaitForSingleObject(h, INFINITE);
                    if (wait_result == WAIT_FAILED) {
                        fprintf(stderr, "wait: failed waiting for pid %lu (Win32 error %lu)\n",
                                pid, GetLastError());
                        CloseHandle(h);
                        last_exit = 1;
                        continue;
                    }
                    DWORD code = 0;
                    if (!GetExitCodeProcess(h, &code)) {
                        fprintf(stderr, "wait: failed to read exit status for pid %lu (Win32 error %lu)\n",
                                pid, GetLastError());
                        CloseHandle(h);
                        last_exit = 1;
                        continue;
                    }
                    CloseHandle(h);
                    last_exit = (int)code;
                } else {
                    fprintf(stderr, "wait: pid %lu is not a child of this shell\n", pid);
                    last_exit = 127;
                }
            } else {
                fprintf(stderr, "wait: %s: no such job or process\n", argv[a]);
                last_exit = 127;
            }
        }
    }

    self->last_exit_code = last_exit;
    return last_exit;
}

typedef struct ForegroundExecContext {
    HANDLE hProcess;
    HANDLE hThread;
    DWORD pid;
    HANDLE hStopEvent;
    HANDLE hSuspendedEvent;
    volatile LONG suspended_by_user;
} ForegroundExecContext;

static DWORD WINAPI console_ctrl_z_monitor(LPVOID lpParam) {
    ForegroundExecContext *ctx = (ForegroundExecContext *)lpParam;
    HANDLE hStdin = GetStdHandle(STD_INPUT_HANDLE);
    INPUT_RECORD ir;
    DWORD read_count = 0;

    while (WaitForSingleObject(ctx->hStopEvent, 20) == WAIT_TIMEOUT) {
        DWORD events_available = 0;
        if (GetNumberOfConsoleInputEvents(hStdin, &events_available) && events_available > 0) {
            if (PeekConsoleInputA(hStdin, &ir, 1, &read_count) && read_count > 0) {
                if (ir.EventType == KEY_EVENT && ir.Event.KeyEvent.bKeyDown) {
                    KEY_EVENT_RECORD *ker = &ir.Event.KeyEvent;
                    bool ctrl_held = (ker->dwControlKeyState & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;
                    if (ker->uChar.AsciiChar == 26 || (ker->wVirtualKeyCode == 'Z' && ctrl_held)) {
                        ReadConsoleInputA(hStdin, &ir, 1, &read_count);
                        InterlockedExchange(&ctx->suspended_by_user, 1);
                        set_process_suspended(ctx->hProcess, ctx->hThread, true);
                        SetEvent(ctx->hSuspendedEvent);
                        break;
                    }
                }
            }
        }
    }
    return 0;
}

int job_mgr_wait_foreground(JobManager *mgr, HANDLE hProcess, HANDLE hThread, DWORD pid, const char *cmdline) {
    HANDLE hStdin = GetStdHandle(STD_INPUT_HANDLE);
    DWORD orig_mode = 0;
    bool is_console = (hStdin != INVALID_HANDLE_VALUE && GetConsoleMode(hStdin, &orig_mode));

    if (!is_console || !mgr) {
        WaitForSingleObject(hProcess, INFINITE);
        DWORD exit_code = 0;
        GetExitCodeProcess(hProcess, &exit_code);
        CloseHandle(hProcess);
        CloseHandle(hThread);
        return (int)exit_code;
    }

    HANDLE hJob = CreateJobObjectW(NULL, NULL);
    if (hJob) {
        AssignProcessToJobObject(hJob, hProcess);
    }

    ForegroundExecContext ctx;
    ctx.hProcess = hProcess;
    ctx.hThread = hThread;
    ctx.pid = pid;
    ctx.hStopEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    ctx.hSuspendedEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    ctx.suspended_by_user = 0;

    HANDLE hMonitor = NULL;
    if (ctx.hStopEvent && ctx.hSuspendedEvent) {
        hMonitor = CreateThread(NULL, 0, console_ctrl_z_monitor, &ctx, 0, NULL);
    }

    if (hMonitor) {
        HANDLE waits[2] = { hProcess, ctx.hSuspendedEvent };
        WaitForMultipleObjects(2, waits, FALSE, INFINITE);
        SetEvent(ctx.hStopEvent);
        WaitForSingleObject(hMonitor, INFINITE);
        CloseHandle(hMonitor);
    } else {
        WaitForSingleObject(hProcess, INFINITE);
    }

    if (ctx.hStopEvent) CloseHandle(ctx.hStopEvent);
    if (ctx.hSuspendedEvent) CloseHandle(ctx.hSuspendedEvent);

    if (ctx.suspended_by_user) {
        SetConsoleMode(hStdin, orig_mode);
        int jid = job_mgr_add(mgr, pid, hProcess, hThread, cmdline ? cmdline : "job");
        if (hJob) CloseHandle(hJob);
        if (jid > 0) {
            for (int i = 0; i < NTZSH_MAX_JOBS; i++) {
                if (mgr->jobs[i].id == jid) {
                    mgr->jobs[i].state = JOB_STOPPED;
                    mgr->jobs[i].notified = true;
                    break;
                }
            }
            printf("\n[%d]+  Stopped                 %s\n", jid, cmdline ? cmdline : "job");
        } else {
            printf("\nStopped (job table full)    %s\n", cmdline ? cmdline : "job");
            CloseHandle(hProcess);
            CloseHandle(hThread);
        }
        fflush(stdout);
        return 148;
    }

    DWORD exit_code = 0;
    GetExitCodeProcess(hProcess, &exit_code);
    if (hJob) CloseHandle(hJob);
    CloseHandle(hProcess);
    CloseHandle(hThread);
    return (int)exit_code;
}
