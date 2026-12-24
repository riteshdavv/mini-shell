#include "builtins.h"
#include "jobs.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int builtin_cd(char *const argv[]) {
    const char *target = argv[1];
    if (!target) {
        target = getenv("HOME");
        if (!target) {
            fprintf(stderr, "cd: HOME not set\n");
            return 1;
        }
    } else if (argv[2] != NULL) {
        fprintf(stderr, "cd: too many arguments\n");
        return 1;
    }

    if (chdir(target) < 0) {
        perror("cd");
        return 1;
    }
    return 0;
}

static int builtin_pwd(void) {
    size_t cap = 256;
    char *buf = malloc(cap);
    if (!buf) {
        perror("pwd");
        return 1;
    }

    while (getcwd(buf, cap) == NULL) {
        if (errno != ERANGE) {
            perror("pwd");
            free(buf);
            return 1;
        }
        cap *= 2;
        char *tmp = realloc(buf, cap);
        if (!tmp) {
            perror("pwd");
            free(buf);
            return 1;
        }
        buf = tmp;
    }

    printf("%s\n", buf);
    fflush(stdout);
    free(buf);
    return 0;
}

static int builtin_exit(char *const argv[], int last_status,
                        bool *should_exit, int *exit_code) {
    *should_exit = true;
    if (!argv[1]) {
        *exit_code = last_status;
        return last_status;
    }

    errno = 0;
    char *end = NULL;
    long val = strtol(argv[1], &end, 10);
    if (errno != 0 || end == argv[1] || *end != '\0') {
        fprintf(stderr, "exit: %s: numeric argument required\n", argv[1]);
        *exit_code = 2;
        return 2;
    }

    *exit_code = (int)(val & 0xFF);
    return *exit_code;
}

static int builtin_export(char *const argv[]) {
    if (!argv[1] || argv[2] != NULL) {
        fprintf(stderr, "usage: export NAME=value\n");
        return 1;
    }

    const char *eq = strchr(argv[1], '=');
    if (!eq || eq == argv[1]) {
        fprintf(stderr, "usage: export NAME=value\n");
        return 1;
    }

    size_t name_len = (size_t)(eq - argv[1]);
    char *name = malloc(name_len + 1);
    if (!name) {
        perror("export");
        return 1;
    }
    memcpy(name, argv[1], name_len);
    name[name_len] = '\0';

    const char *val = eq + 1;
    int rc = setenv(name, val, 1);
    if (rc < 0) {
        perror("export");
        free(name);
        return 1;
    }

    free(name);
    return 0;
}

bool is_builtin(const char *name) {
    if (!name) {
        return false;
    }
    return strcmp(name, "cd") == 0 ||
           strcmp(name, "exit") == 0 ||
           strcmp(name, "pwd") == 0 ||
           strcmp(name, "export") == 0 ||
           strcmp(name, "jobs") == 0 ||
           strcmp(name, "fg") == 0 ||
           strcmp(name, "bg") == 0;
}

int run_builtin(char *const argv[], int last_status, bool interactive,
                bool *should_exit, int *exit_code) {
    if (strcmp(argv[0], "cd") == 0) {
        return builtin_cd(argv);
    }
    if (strcmp(argv[0], "pwd") == 0) {
        return builtin_pwd();
    }
    if (strcmp(argv[0], "exit") == 0) {
        return builtin_exit(argv, last_status, should_exit, exit_code);
    }
    if (strcmp(argv[0], "export") == 0) {
        return builtin_export(argv);
    }
    if (strcmp(argv[0], "jobs") == 0) {
        jobs_print();
        return 0;
    }
    if (strcmp(argv[0], "fg") == 0) {
        return jobs_fg(argv[1], interactive);
    }
    if (strcmp(argv[0], "bg") == 0) {
        return jobs_bg(argv[1]);
    }
    return 1;
}
