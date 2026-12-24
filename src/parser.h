#ifndef PARSER_H
#define PARSER_H

#include <stdbool.h>
#include <stddef.h>
#include "lexer.h"

typedef struct {
    char **argv;    /* NULL-terminated argument vector */
    size_t argc;
    char *in_file;  /* Target of '<', or NULL */
    char *out_file; /* Target of '>' or '>>', or NULL */
    bool append;    /* true for '>>', false for '>' */
    char *err_file; /* Target of '2>', or NULL */
} Command;

typedef struct {
    Command *cmds;
    size_t num_cmds;
    bool background;
} Pipeline;

/*
 * Parses tokens into a heap-allocated Pipeline.
 * If tokens is empty, sets *out = NULL and returns 0.
 * Returns 0 on success, -1 on syntax error (setting *out = NULL and *err_msg).
 */
int parse_tokens(const TokenList *tokens, Pipeline **out, const char **err_msg);

/* Frees a Pipeline and all nested allocations. Safe to pass NULL. */
void pipeline_free(Pipeline *p);

#endif
