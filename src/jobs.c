#include "jobs.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

typedef struct {
    int id;
    pid_t pgid;
    pid_t *pids;
    size_t num_pids;
    size_t alive_count;
    JobState state;
    char *cmd_text;
} Job;

static Job *job_list = NULL;
static size_t job_count = 0;
static size_t job_cap = 0;

/* Async-signal-safe flag set by SIGCHLD handler; real reaping happens in main loop. */
static volatile sig_atomic_t sigchld_flag = 0;

static void sigchld_handler(int sig) {
    (void)sig;
    int saved_errno = errno;
    sigchld_flag = 1;
    errno = saved_errno;
}

void jobs_init(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = sigchld_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    if (sigaction(SIGCHLD, &sa, NULL) < 0) {
        perror("sigaction(SIGCHLD)");
    }
}

static int status_from_wait(int st) {
    if (WIFEXITED(st)) {
        return WEXITSTATUS(st);
    }
    if (WIFSIGNALED(st)) {
        return 128 + WTERMSIG(st);
    }
    return 1;
}

void wait_foreground_pids(pid_t *pids, size_t count,
                          bool *stopped, int *stop_sig, int *last_status) {
    *stopped = false;
    *stop_sig = 0;
    *last_status = 1;

    for (size_t i = 0; i < count; i++) {
        if (pids[i] <= 0) {
            continue;
        }
        int st = 0;
        pid_t w;
        do {
            w = waitpid(pids[i], &st, WUNTRACED);
        } while (w < 0 && errno == EINTR);

        if (w < 0) {
            perror("waitpid");
            pids[i] = -1;
            continue;
        }

        if (WIFSTOPPED(st)) {
            *stopped = true;
            *stop_sig = WSTOPSIG(st);
        } else {
            pids[i] = -1;
            if (i == count - 1) {
                *last_status = status_from_wait(st);
            }
        }
    }
}

static char *format_pipeline(const Pipeline *p) {
    size_t total = 1;
    for (size_t i = 0; i < p->num_cmds; i++) {
        if (i > 0) {
            total += 3; /* " | " */
        }
        for (size_t j = 0; j < p->cmds[i].argc; j++) {
            total += strlen(p->cmds[i].argv[j]) + 1;
        }
    }
    if (p->background) {
        total += 2; /* " &" */
    }

    char *buf = malloc(total);
    if (!buf) {
        return NULL;
    }
    buf[0] = '\0';

    for (size_t i = 0; i < p->num_cmds; i++) {
        if (i > 0) {
            strcat(buf, " | ");
        }
        for (size_t j = 0; j < p->cmds[i].argc; j++) {
            if (j > 0) {
                strcat(buf, " ");
            }
            strcat(buf, p->cmds[i].argv[j]);
        }
    }
    if (p->background) {
        strcat(buf, " &");
    }
    return buf;
}

static int next_job_id(void) {
    int max_id = 0;
    for (size_t i = 0; i < job_count; i++) {
        if (job_list[i].id > max_id) {
            max_id = job_list[i].id;
        }
    }
    return max_id + 1;
}

int jobs_add(pid_t pgid, const pid_t *pids, size_t num_pids,
             const Pipeline *p, JobState initial_state) {
    if (job_count >= job_cap) {
        size_t new_cap = job_cap == 0 ? 16 : job_cap * 2;
        Job *tmp = realloc(job_list, new_cap * sizeof(Job));
        if (!tmp) {
            return -1;
        }
        job_list = tmp;
        job_cap = new_cap;
    }

    pid_t *pids_copy = malloc(num_pids * sizeof(pid_t));
    if (!pids_copy) {
        return -1;
    }
    memcpy(pids_copy, pids, num_pids * sizeof(pid_t));

    size_t alive = 0;
    for (size_t i = 0; i < num_pids; i++) {
        if (pids_copy[i] > 0) {
            alive++;
        }
    }

    char *cmd_text = format_pipeline(p);
    if (!cmd_text) {
        free(pids_copy);
        return -1;
    }

    int id = next_job_id();
    job_list[job_count++] = (Job){
        .id = id,
        .pgid = pgid,
        .pids = pids_copy,
        .num_pids = num_pids,
        .alive_count = alive,
        .state = initial_state,
        .cmd_text = cmd_text,
    };
    return id;
}

static void update_job_for_pid(pid_t pid, int st) {
    for (size_t i = 0; i < job_count; i++) {
        Job *j = &job_list[i];
        for (size_t k = 0; k < j->num_pids; k++) {
            if (j->pids[k] != pid) {
                continue;
            }
            if (WIFEXITED(st) || WIFSIGNALED(st)) {
                j->pids[k] = -1;
                if (j->alive_count > 0) {
                    j->alive_count--;
                }
                if (j->alive_count == 0) {
                    j->state = JOB_DONE;
                }
            } else if (WIFSTOPPED(st)) {
                j->state = JOB_STOPPED;
            } else if (WIFCONTINUED(st)) {
                j->state = JOB_RUNNING;
            }
            return;
        }
    }
}

void reap_children(void) {
    sigchld_flag = 0;
    for (;;) {
        int st = 0;
        pid_t pid = waitpid(-1, &st, WNOHANG | WUNTRACED | WCONTINUED);
        if (pid > 0) {
            update_job_for_pid(pid, st);
        } else if (pid < 0 && errno == EINTR) {
            continue;
        } else {
            break;
        }
    }
}

static void remove_job_at(size_t idx) {
    free(job_list[idx].pids);
    free(job_list[idx].cmd_text);
    for (size_t i = idx; i + 1 < job_count; i++) {
        job_list[i] = job_list[i + 1];
    }
    job_count--;
}

void jobs_notify(bool interactive) {
    reap_children();
    size_t i = 0;
    while (i < job_count) {
        if (job_list[i].state == JOB_DONE) {
            if (interactive) {
                printf("[%d]+ Done   %s\n", job_list[i].id, job_list[i].cmd_text);
            }
            remove_job_at(i);
        } else {
            i++;
        }
    }
    if (interactive) {
        fflush(stdout);
    }
}

static const char *state_str(JobState s) {
    switch (s) {
    case JOB_RUNNING:
        return "Running";
    case JOB_DONE:
        return "Done";
    case JOB_STOPPED:
        return "Stopped";
    }
    return "Unknown";
}

void jobs_print(void) {
    reap_children();
    size_t i = 0;
    while (i < job_count) {
        printf("[%d]  %-8s %s\n",
               job_list[i].id,
               state_str(job_list[i].state),
               job_list[i].cmd_text);
        if (job_list[i].state == JOB_DONE) {
            remove_job_at(i);
        } else {
            i++;
        }
    }
    fflush(stdout);
}

static ssize_t find_job_index(const char *arg, const char *caller) {
    if (job_count == 0) {
        fprintf(stderr, "%s: no current job\n", caller);
        return -1;
    }
    if (!arg) {
        return (ssize_t)(job_count - 1);
    }

    const char *num_str = (arg[0] == '%') ? arg + 1 : arg;
    errno = 0;
    char *end = NULL;
    long id = strtol(num_str, &end, 10);
    if (errno != 0 || end == num_str || *end != '\0' || id <= 0) {
        fprintf(stderr, "%s: %s: no such job\n", caller, arg);
        return -1;
    }

    for (size_t i = 0; i < job_count; i++) {
        if (job_list[i].id == (int)id) {
            return (ssize_t)i;
        }
    }
    fprintf(stderr, "%s: %s: no such job\n", caller, arg);
    return -1;
}

int jobs_fg(const char *arg, bool interactive) {
    reap_children();
    ssize_t idx = find_job_index(arg, "fg");
    if (idx < 0) {
        return 1;
    }

    Job *j = &job_list[idx];
    int job_id = j->id;
    pid_t pgid = j->pgid;

    printf("%s\n", j->cmd_text);
    fflush(stdout);

    sigset_t chld_mask, old_mask;
    sigemptyset(&chld_mask);
    sigaddset(&chld_mask, SIGCHLD);
    sigprocmask(SIG_BLOCK, &chld_mask, &old_mask);

    if (interactive) {
        if (tcsetpgrp(STDIN_FILENO, pgid) < 0 && errno != ENOTTY) {
            perror("tcsetpgrp");
        }
    }

    j->state = JOB_RUNNING;
    if (kill(-pgid, SIGCONT) < 0) {
        perror("kill(SIGCONT)");
    }

    bool stopped = false;
    int stop_sig = 0;
    int status = 0;
    wait_foreground_pids(j->pids, j->num_pids, &stopped, &stop_sig, &status);

    if (interactive) {
        if (tcsetpgrp(STDIN_FILENO, getpgrp()) < 0 && errno != ENOTTY) {
            perror("tcsetpgrp");
        }
    }

    /* Re-locate by job_id in case future extensions mutate job_list. */
    size_t cur_idx = (size_t)idx;
    if (stopped) {
        size_t alive = 0;
        for (size_t k = 0; k < job_list[cur_idx].num_pids; k++) {
            if (job_list[cur_idx].pids[k] > 0) {
                alive++;
            }
        }
        job_list[cur_idx].alive_count = alive;
        job_list[cur_idx].state = JOB_STOPPED;
        printf("\n[%d]+ Stopped  %s\n", job_id, job_list[cur_idx].cmd_text);
        fflush(stdout);
        sigprocmask(SIG_SETMASK, &old_mask, NULL);
        return 128 + stop_sig;
    }

    remove_job_at(cur_idx);
    sigprocmask(SIG_SETMASK, &old_mask, NULL);
    reap_children();
    return status;
}

int jobs_bg(const char *arg) {
    reap_children();
    ssize_t idx = find_job_index(arg, "bg");
    if (idx < 0) {
        return 1;
    }

    Job *j = &job_list[idx];
    if (j->state == JOB_RUNNING) {
        fprintf(stderr, "bg: job %d already in background\n", j->id);
        return 0;
    }

    j->state = JOB_RUNNING;
    if (kill(-j->pgid, SIGCONT) < 0) {
        perror("kill(SIGCONT)");
        return 1;
    }

    printf("[%d]+ %s &\n", j->id, j->cmd_text);
    fflush(stdout);
    return 0;
}

void jobs_free_all(void) {
    for (size_t i = 0; i < job_count; i++) {
        free(job_list[i].pids);
        free(job_list[i].cmd_text);
    }
    free(job_list);
    job_list = NULL;
    job_count = 0;
    job_cap = 0;
}
