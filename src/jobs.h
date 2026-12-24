#ifndef JOBS_H
#define JOBS_H

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>
#include "parser.h"

typedef enum {
    JOB_RUNNING,
    JOB_DONE,
    JOB_STOPPED
} JobState;

/* Installs the SIGCHLD handler. */
void jobs_init(void);

/* Adds a background or stopped pipeline to the job table. Returns job ID (>0) or -1. */
int jobs_add(pid_t pgid, const pid_t *pids, size_t num_pids,
             const Pipeline *p, JobState initial_state);

/* Reaps any exited/stopped/continued children without blocking. */
void reap_children(void);

/* Prints notifications for finished background jobs (when interactive) and removes them. */
void jobs_notify(bool interactive);

/* Prints all active/recently-done jobs (for the 'jobs' builtin). */
void jobs_print(void);

/* Resumes a stopped or background job in the foreground ('fg [%n]'). */
int jobs_fg(const char *arg, bool interactive);

/* Resumes a stopped job in the background ('bg [%n]'). */
int jobs_bg(const char *arg);

/*
 * Waits for a foreground pipeline's PIDs (handling EINTR and WUNTRACED).
 * Exited PIDs in pids[] are set to -1.
 * Sets *stopped = true and *stop_sig if any process stopped.
 * Otherwise sets *last_status to the last process's exit/signal status.
 */
void wait_foreground_pids(pid_t *pids, size_t count,
                          bool *stopped, int *stop_sig, int *last_status);

/* Frees all memory held by the job table. */
void jobs_free_all(void);

#endif
