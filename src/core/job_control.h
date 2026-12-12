/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#ifndef NTZSH_JOB_CONTROL_H
#define NTZSH_JOB_CONTROL_H

#include <windows.h>
#include <stdbool.h>

#define NTZSH_MAX_JOBS 64

typedef enum {
    JOB_RUNNING,
    JOB_STOPPED,
    JOB_DONE
} JobState;

typedef struct Job {
    int id;               /* 1, 2, 3 ... */
    DWORD pid;            /* Win32 Process ID */
    HANDLE hProcess;      /* Win32 Process Handle */
    HANDLE hThread;       /* Win32 Main Thread Handle */
    HANDLE hJob;          /* Win32 Job Object Handle */
    JobState state;
    int exit_code;
    char cmdline[256];
    bool notified;
    bool is_current;      /* '+' */
    bool is_previous;     /* '-' */
} Job;

typedef struct JobManager {
    Job jobs[NTZSH_MAX_JOBS];
    int count;
    int next_job_id;
    DWORD last_bg_pid;    /* for $! */
} JobManager;

typedef struct Shell Shell;

JobManager *job_mgr_create(void);
void job_mgr_destroy(JobManager *mgr);

/* Add new background job */
int job_mgr_add(JobManager *mgr, DWORD pid, HANDLE hProcess, HANDLE hThread, const char *cmdline);

/* Wait for a foreground child process with real-time Ctrl+Z suspension support */
int job_mgr_wait_foreground(JobManager *mgr, HANDLE hProcess, HANDLE hThread, DWORD pid, const char *cmdline);

/* Update status of all jobs (checks GetExitCodeProcess) */
void job_mgr_update(JobManager *mgr);

/* Notify user of completed/stopped jobs (called before interactive prompt) */
void job_mgr_notify(JobManager *mgr);

/* Find job by spec: "%1", "1", "%+", "%-", or PID string */
Job *job_mgr_find(JobManager *mgr, const char *spec);
Job *job_mgr_get_current(JobManager *mgr);
Job *job_mgr_get_previous(JobManager *mgr);

/* Remove a job from table */
void job_mgr_remove(JobManager *mgr, int id);

/* Builtin commands */
int cmd_jobs(Shell *self, int argc, char **argv);
int cmd_fg(Shell *self, int argc, char **argv);
int cmd_bg(Shell *self, int argc, char **argv);
int cmd_stop(Shell *self, int argc, char **argv);
int cmd_wait(Shell *self, int argc, char **argv);

#endif /* NTZSH_JOB_CONTROL_H */
