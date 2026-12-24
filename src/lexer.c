#include "lexer.h"

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char *data;
    size_t len;
    size_t cap;
} StrBuf;

static int sb_push(StrBuf *sb, char c) {
    if (sb->len + 1 >= sb->cap) {
        size_t new_cap = sb->cap == 0 ? 32 : sb->cap * 2;
        char *tmp = realloc(sb->data, new_cap);
        if (!tmp) {
            return -1;
        }
        sb->data = tmp;
        sb->cap = new_cap;
    }
    sb->data[sb->len++] = c;
    sb->data[sb->len] = '\0';
    return 0;
}

static int sb_push_str(StrBuf *sb, const char *s) {
    for (size_t i = 0; s[i] != '\0'; i++) {
        if (sb_push(sb, s[i]) < 0) {
            return -1;
        }
    }
    return 0;
}

static int token_list_push(TokenList *list, TokenType type, char *text) {
    if (list->count >= list->capacity) {
        size_t new_cap = list->capacity == 0 ? 16 : list->capacity * 2;
        Token *tmp = realloc(list->items, new_cap * sizeof(Token));
        if (!tmp) {
            return -1;
        }
        list->items = tmp;
        list->capacity = new_cap;
    }
    list->items[list->count].type = type;
    list->items[list->count].text = text;
    list->count++;
    return 0;
}

static bool is_operator_char(char c) {
    return c == '|' || c == '<' || c == '>' || c == '&';
}

static bool is_var_start(char c) {
    return isalpha((unsigned char)c) || c == '_';
}

static bool is_var_char(char c) {
    return isalnum((unsigned char)c) || c == '_';
}

/*
 * Expands $? or $NAME starting right after '$' at line[*idx].
 * Advances *idx past the consumed variable name (or '?' ).
 */
static int expand_dollar(const char *line, size_t *idx, int last_status,
                         StrBuf *sb) {
    size_t i = *idx;
    if (line[i] == '?') {
        char buf[32];
        snprintf(buf, sizeof(buf), "%d", last_status);
        *idx = i + 1;
        return sb_push_str(sb, buf);
    }

    if (is_var_start(line[i])) {
        size_t start = i;
        while (is_var_char(line[i])) {
            i++;
        }
        size_t name_len = i - start;
        char *name = malloc(name_len + 1);
        if (!name) {
            return -1;
        }
        memcpy(name, line + start, name_len);
        name[name_len] = '\0';

        const char *val = getenv(name);
        free(name);
        *idx = i;
        if (val) {
            return sb_push_str(sb, val);
        }
        return 0;
    }

    return sb_push(sb, '$');
}

/*
 * Scans a single word token starting at line[*idx].
 * Single quotes are literal; double quotes allow \", \\, \$ and $ expansion;
 * unquoted text allows \ escapes and $ expansion.
 */
static int lex_word(const char *line, size_t *idx, int last_status,
                    TokenList *out, const char **err_msg) {
    StrBuf sb = {NULL, 0, 0};
    /* Allocate at least "" so empty quotes like "" produce an empty word. */
    if (sb_push(&sb, '\0') < 0) {
        *err_msg = "out of memory";
        return -1;
    }
    sb.len = 0;

    size_t i = *idx;
    while (line[i] != '\0') {
        char c = line[i];
        if (isspace((unsigned char)c) || is_operator_char(c)) {
            break;
        }

        if (c == '\'') {
            i++;
            while (line[i] != '\0' && line[i] != '\'') {
                if (sb_push(&sb, line[i]) < 0) {
                    goto oom;
                }
                i++;
            }
            if (line[i] != '\'') {
                free(sb.data);
                *err_msg = "syntax error: unmatched single quote";
                return -1;
            }
            i++; /* consume closing ' */
        } else if (c == '"') {
            i++;
            while (line[i] != '\0' && line[i] != '"') {
                if (line[i] == '\\' &&
                    (line[i + 1] == '"' || line[i + 1] == '\\' ||
                     line[i + 1] == '$')) {
                    i++;
                    if (sb_push(&sb, line[i]) < 0) {
                        goto oom;
                    }
                    i++;
                } else if (line[i] == '$') {
                    i++;
                    if (expand_dollar(line, &i, last_status, &sb) < 0) {
                        goto oom;
                    }
                } else {
                    if (sb_push(&sb, line[i]) < 0) {
                        goto oom;
                    }
                    i++;
                }
            }
            if (line[i] != '"') {
                free(sb.data);
                *err_msg = "syntax error: unmatched double quote";
                return -1;
            }
            i++; /* consume closing " */
        } else if (c == '\\') {
            i++;
            if (line[i] == '\0') {
                if (sb_push(&sb, '\\') < 0) {
                    goto oom;
                }
                break;
            }
            if (sb_push(&sb, line[i]) < 0) {
                goto oom;
            }
            i++;
        } else if (c == '$') {
            i++;
            if (expand_dollar(line, &i, last_status, &sb) < 0) {
                goto oom;
            }
        } else {
            if (sb_push(&sb, c) < 0) {
                goto oom;
            }
            i++;
        }
    }

    if (token_list_push(out, TOK_WORD, sb.data) < 0) {
        goto oom;
    }
    *idx = i;
    return 0;

oom:
    free(sb.data);
    *err_msg = "out of memory";
    return -1;
}

int lex_line(const char *line, int last_status,
             TokenList *out, const char **err_msg) {
    out->items = NULL;
    out->count = 0;
    out->capacity = 0;
    *err_msg = NULL;

    if (!line) {
        return 0;
    }

    size_t i = 0;
    while (line[i] != '\0') {
        while (line[i] != '\0' && isspace((unsigned char)line[i])) {
            i++;
        }
        if (line[i] == '\0') {
            break;
        }

        if (line[i] == '|') {
            if (token_list_push(out, TOK_PIPE, NULL) < 0) {
                goto oom;
            }
            i++;
        } else if (line[i] == '<') {
            if (token_list_push(out, TOK_LT, NULL) < 0) {
                goto oom;
            }
            i++;
        } else if (line[i] == '&') {
            if (token_list_push(out, TOK_AMP, NULL) < 0) {
                goto oom;
            }
            i++;
        } else if (line[i] == '>') {
            if (line[i + 1] == '>') {
                if (token_list_push(out, TOK_GTGT, NULL) < 0) {
                    goto oom;
                }
                i += 2;
            } else {
                if (token_list_push(out, TOK_GT, NULL) < 0) {
                    goto oom;
                }
                i++;
            }
        } else if (line[i] == '2' && line[i + 1] == '>') {
            /* 2> is recognized only at the start of an unquoted token. */
            if (token_list_push(out, TOK_ERR_GT, NULL) < 0) {
                goto oom;
            }
            i += 2;
        } else {
            if (lex_word(line, &i, last_status, out, err_msg) < 0) {
                token_list_free(out);
                return -1;
            }
        }
    }

    return 0;

oom:
    *err_msg = "out of memory";
    token_list_free(out);
    return -1;
}

void token_list_free(TokenList *list) {
    if (!list) {
        return;
    }
    for (size_t i = 0; i < list->count; i++) {
        free(list->items[i].text);
    }
    free(list->items);
    list->items = NULL;
    list->count = 0;
    list->capacity = 0;
}
