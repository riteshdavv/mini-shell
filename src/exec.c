#include "exec.h"
#include "builtins.h"
#include "jobs.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int open_retry(const char *path, int flags, mode_t mode) {
    int fd;
    do {
        fd = open(path, flags, mode);
    } while (fd < 0 && errno == EINTR);
    return fd;
}

static int dup2_retry(int oldfd, int newfd) {
    int rc;
    do {
        rc = dup2(oldfd, newfd);
    } while (rc < 0 && errno == EINTR);
    return rc;
}

static int redirect_fd(const char *path, int flags, mode_t mode, int target_fd) {
    int fd = open_retry(path, flags, mode);
    if (fd < 0) {
        perror(path);
        return -1;
    }
    if (dup2_retry(fd, target_fd) < 0) {
        perror("dup2");
        close(fd);
        return -1;
    }
    if (fd != target_fd) {
        close(fd);
    }
    return 0;
}

static int apply_redirections(const Command *cmd) {
    if (cmd->in_file) {
        if (redirect_fd(cmd->in_file, O_RDONLY, 0, STDIN_FILENO) < 0) {
            return -1;
        }
    }
    if (cmd->out_file) {
        int flags = O_WRONLY | O_CREAT | (cmd->append ? O_APPEND : O_TRUNC);
        if (redirect_fd(cmd->out_file, flags, 0644, STDOUT_FILENO) < 0) {
            return -1;
        }
    }
    if (cmd->err_file) {
        int flags = O_WRONLY | O_CREAT | O_TRUNC;
        if (redirect_fd(cmd->err_file, flags, 0644, STDERR_FILENO) < 0) {
            return -1;
        }
    }
    return 0;
}

static int run_builtin_with_redirs(const Command *cmd, int last_status,
                                   bool interactive,
                                   bool *should_exit, int *exit_code) {
    if (!cmd->in_file && !cmd->out_file && !cmd->err_file) {
        return run_builtin(cmd->argv, last_status, interactive,
                           should_exit, exit_code);
    }

    int saved_in = dup(STDIN_FILENO);
    int saved_out = dup(STDOUT_FILENO);
    int saved_err = dup(STDERR_FILENO);
    if (saved_in < 0 || saved_out < 0 || saved_err < 0) {
        perror("dup");
        if (saved_in >= 0) close(saved_in);
        if (saved_out >= 0) close(saved_out);
        if (saved_err >= 0) close(saved_err);
        return 1;
    }

    int status = 1;
    if (apply_redirections(cmd) == 0) {
        status = run_builtin(cmd->argv, last_status, interactive,
                             should_exit, exit_code);
    }

    dup2_retry(saved_in, STDIN_FILENO);
    dup2_retry(saved_out, STDOUT_FILENO);
    dup2_retry(saved_err, STDERR_FILENO);
    close(saved_in);
    close(saved_out);
    close(saved_err);
    return status;
}

static void restore_default_signals(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = SIG_DFL;
    sigemptyset(&sa.sa_mask);

    int sigs[] = {SIGINT, SIGQUIT, SIGTSTP, SIGTTIN, SIGTTOU, SIGPIPE};
    for (size_t i = 0; i < sizeof(sigs) / sizeof(sigs[0]); i++) {
        sigaction(sigs[i], &sa, NULL);
    }
}

static void close_all_pipes(int (*pipes)[2], size_t num_pipes) {
    for (size_t i = 0; i < num_pipes; i++) {
        close(pipes[i][0]);
        close(pipes[i][1]);
    }
}

int execute_pipeline(const Pipeline *p, int last_status, bool interactive,
                     bool *should_exit, int *exit_code) {
    if (!p || p->num_cmds == 0) {
        return last_status;
    }

    size_t n = p->num_cmds;
    if (n == 1 && !p->background && is_builtin(p->cmds[0].argv[0])) {
        return run_builtin_with_redirs(&p->cmds[0], last_status, interactive,
                                       should_exit, exit_code);
    }

    size_t num_pipes = n - 1;
    int (*pipes)[2] = NULL;
    if (num_pipes > 0) {
        pipes = calloc(num_pipes, sizeof(int[2]));
        if (!pipes) {
            perror("calloc");
            return 1;
        }
        for (size_t i = 0; i < num_pipes; i++) {
            if (pipe(pipes[i]) < 0) {
                perror("pipe");
                close_all_pipes(pipes, i);
                free(pipes);
                return 1;
            }
        }
    }

    pid_t *pids = calloc(n, sizeof(pid_t));
    if (!pids) {
        perror("calloc");
        close_all_pipes(pipes, num_pipes);
        free(pipes);
        return 1;
    }

    /* Block SIGCHLD around fork + job registration to prevent reaping a fast-exiting child early. */
    sigset_t chld_mask, old_mask;
    sigemptyset(&chld_mask);
    sigaddset(&chld_mask, SIGCHLD);
    if (sigprocmask(SIG_BLOCK, &chld_mask, &old_mask) < 0) {
        perror("sigprocmask");
        close_all_pipes(pipes, num_pipes);
        free(pipes);
        free(pids);
        return 1;
    }

    pid_t pgid = 0;
    for (size_t i = 0; i < n; i++) {
        const Command *cmd = &p->cmds[i];
        pid_t pid = fork();
        if (pid < 0) {
            perror("fork");
            close_all_pipes(pipes, num_pipes);
            bool dummy_stopped = false;
            int dummy_stop_sig = 0;
            int dummy_status = 0;
            wait_foreground_pids(pids, i, &dummy_stopped, &dummy_stop_sig,
                                 &dummy_status);
            sigprocmask(SIG_SETMASK, &old_mask, NULL);
            free(pipes);
            free(pids);
            return 1;
        }

        if (pid == 0) {
            /* First child becomes group leader; subsequent children join it. */
            pid_t target_pgid = (pgid == 0) ? getpid() : pgid;
            setpgid(0, target_pgid);
            restore_default_signals();
            sigprocmask(SIG_SETMASK, &old_mask, NULL);

            if (i > 0 && dup2_retry(pipes[i - 1][0], STDIN_FILENO) < 0) {
                perror("dup2");
                _exit(1);
            }
            if (i + 1 < n && dup2_retry(pipes[i][1], STDOUT_FILENO) < 0) {
                perror("dup2");
                _exit(1);
            }
            close_all_pipes(pipes, num_pipes);

            /* Explicit file redirections override pipe ends. */
            if (apply_redirections(cmd) < 0) {
                _exit(1);
            }

            if (is_builtin(cmd->argv[0])) {
                bool dummy_exit = false;
                int dummy_code = 0;
                int rc = run_builtin(cmd->argv, last_status, false,
                                     &dummy_exit, &dummy_code);
                _exit(rc);
            }

            execvp(cmd->argv[0], cmd->argv);
            int err = errno;
            fprintf(stderr, "%s: %s\n", cmd->argv[0], strerror(err));
            /* Use _exit in the child so parent stdio buffers are not flushed twice. */
            _exit(err == ENOENT ? 127 : 126);
        }

        if (pgid == 0) {
            pgid = pid;
        }
        /* Call setpgid in both parent and child to avoid the scheduling race. */
        if (setpgid(pid, pgid) < 0 && errno != EACCES) {
            perror("setpgid");
        }
        pids[i] = pid;
    }

    close_all_pipes(pipes, num_pipes);
    free(pipes);

    if (p->background) {
        int job_id = jobs_add(pgid, pids, n, p, JOB_RUNNING);
        sigprocmask(SIG_SETMASK, &old_mask, NULL);
        if (job_id < 0) {
            fprintf(stderr, "jobs: out of memory\n");
            free(pids);
            return 1;
        }
        if (interactive) {
            printf("[%d] %d\n", job_id, (int)pgid);
            fflush(stdout);
        }
        free(pids);
        return 0;
    }

    if (interactive) {
        if (tcsetpgrp(STDIN_FILENO, pgid) < 0 && errno != ENOTTY) {
            perror("tcsetpgrp");
        }
    }

    bool stopped = false;
    int stop_sig = 0;
    int status = 0;
    wait_foreground_pids(pids, n, &stopped, &stop_sig, &status);

    if (interactive) {
        if (tcsetpgrp(STDIN_FILENO, getpgrp()) < 0 && errno != ENOTTY) {
            perror("tcsetpgrp");
        }
    }

    if (stopped) {
        int job_id = jobs_add(pgid, pids, n, p, JOB_STOPPED);
        if (job_id > 0 && interactive) {
            printf("\n[%d]+ Stopped  %s\n", job_id, p->cmds[0].argv[0]);
            fflush(stdout);
        }
        status = 128 + stop_sig;
    }

    sigprocmask(SIG_SETMASK, &old_mask, NULL);
    reap_children();
    free(pids);
    return status;
}
