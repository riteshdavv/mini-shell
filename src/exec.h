#ifndef EXEC_H
#define EXEC_H

#include <stdbool.h>
#include "parser.h"

/*
 * Executes a parsed Pipeline.
 * Returns the exit status (last command's status, or 128 + sig if signalled).
 * Sets *should_exit and *exit_code if 'exit' builtin runs in the shell.
 */
int execute_pipeline(const Pipeline *p, int last_status, bool interactive,
                     bool *should_exit, int *exit_code);

#endif
