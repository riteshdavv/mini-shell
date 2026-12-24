#ifndef BUILTINS_H
#define BUILTINS_H

#include <stdbool.h>

/* Returns true if name is a shell builtin command. */
bool is_builtin(const char *name);

/*
 * Executes a builtin command in the current process.
 * Sets *should_exit = true and *exit_code when 'exit' is invoked.
 * Returns the command exit status (0 on success, non-zero on error).
 */
int run_builtin(char *const argv[], int last_status, bool interactive,
                bool *should_exit, int *exit_code);

#endif
