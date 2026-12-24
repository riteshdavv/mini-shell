#ifndef LEXER_H
#define LEXER_H

#include <stddef.h>

typedef enum {
    TOK_WORD,
    TOK_PIPE,    /* |  */
    TOK_LT,      /* <  */
    TOK_GT,      /* >  */
    TOK_GTGT,    /* >> */
    TOK_ERR_GT,  /* 2> */
    TOK_AMP      /* &  */
} TokenType;

typedef struct {
    TokenType type;
    char *text; /* Non-NULL only for TOK_WORD */
} Token;

typedef struct {
    Token *items;
    size_t count;
    size_t capacity;
} TokenList;

/*
 * Tokenizes a NUL-terminated input line into out, expanding $VAR and $?
 * (outside single quotes) using last_status.
 * Returns 0 on success, -1 on syntax error (setting *err_msg to a static string).
 * Caller must always call token_list_free(out).
 */
int lex_line(const char *line, int last_status,
             TokenList *out, const char **err_msg);

/* Frees all tokens and resets list to empty. */
void token_list_free(TokenList *list);

#endif
