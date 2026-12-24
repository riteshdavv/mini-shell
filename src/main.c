#include <errno.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

#include "exec.h"
#include "jobs.h"
#include "lexer.h"
#include "parser.h"

static void setup_interactive_signals(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = SIG_IGN;
    sigemptyset(&sa.sa_mask);

    int sigs[] = {SIGINT, SIGQUIT, SIGTSTP, SIGTTIN, SIGTTOU};
    for (size_t i = 0; i < sizeof(sigs) / sizeof(sigs[0]); i++) {
        if (sigaction(sigs[i], &sa, NULL) < 0) {
            perror("sigaction");
        }
    }
}

static void init_interactive_terminal(void) {
    pid_t pgid = getpgrp();
    while (tcgetpgrp(STDIN_FILENO) != pgid) {
        if (errno == ENOTTY) {
            return;
        }
        kill(-pgid, SIGTTIN);
        pgid = getpgrp();
    }

    setup_interactive_signals();

    pid_t pid = getpid();
    if (setpgid(pid, pid) < 0 && errno != EPERM) {
        perror("setpgid");
    }
    if (tcsetpgrp(STDIN_FILENO, pid) < 0 && errno != ENOTTY) {
        perror("tcsetpgrp");
    }
}

int main(void) {
    bool interactive = isatty(STDIN_FILENO) != 0;
    if (interactive) {
        init_interactive_terminal();
    }
    jobs_init();

    char *line = NULL;
    size_t cap = 0;
    int last_status = 0;
    bool should_exit = false;
    int exit_code = 0;

    for (;;) {
        jobs_notify(interactive);
        if (interactive) {
            printf("mini-shell> ");
            fflush(stdout);
        }

        errno = 0;
        ssize_t nread = getline(&line, &cap, stdin);
        if (nread < 0) {
            if (feof(stdin)) {
                break;
            }
            if (errno == EINTR) {
                clearerr(stdin);
                continue;
            }
            perror("getline");
            last_status = 1;
            break;
        }

        TokenList tokens;
        const char *err_msg = NULL;
        if (lex_line(line, last_status, &tokens, &err_msg) < 0) {
            fprintf(stderr, "%s\n", err_msg);
            token_list_free(&tokens);
            last_status = 2;
            continue;
        }

        Pipeline *pipeline = NULL;
        if (parse_tokens(&tokens, &pipeline, &err_msg) < 0) {
            fprintf(stderr, "%s\n", err_msg);
            token_list_free(&tokens);
            pipeline_free(pipeline);
            last_status = 2;
            continue;
        }

        token_list_free(&tokens);
        if (!pipeline) {
            continue;
        }

        last_status = execute_pipeline(pipeline, last_status, interactive,
                                       &should_exit, &exit_code);
        pipeline_free(pipeline);

        if (should_exit) {
            break;
        }
    }

    free(line);
    jobs_free_all();
    if (interactive && !should_exit) {
        printf("\n");
    }
    return should_exit ? exit_code : last_status;
}
