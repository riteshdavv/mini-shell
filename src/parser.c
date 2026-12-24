#include "parser.h"

#include <stdlib.h>
#include <string.h>

static char *dup_str(const char *s) {
    size_t len = strlen(s);
    char *copy = malloc(len + 1);
    if (!copy) {
        return NULL;
    }
    memcpy(copy, s, len + 1);
    return copy;
}

static int cmd_push_arg(Command *cmd, const char *arg) {
    /* Always keep room for the trailing NULL terminator. */
    char **tmp = realloc(cmd->argv, (cmd->argc + 2) * sizeof(char *));
    if (!tmp) {
        return -1;
    }
    cmd->argv = tmp;
    cmd->argv[cmd->argc] = dup_str(arg);
    if (!cmd->argv[cmd->argc]) {
        cmd->argv[cmd->argc] = NULL;
        return -1;
    }
    cmd->argc++;
    cmd->argv[cmd->argc] = NULL;
    return 0;
}

static int pipeline_add_cmd(Pipeline *p, size_t *cap) {
    if (p->num_cmds >= *cap) {
        size_t new_cap = *cap == 0 ? 4 : (*cap * 2);
        Command *tmp = realloc(p->cmds, new_cap * sizeof(Command));
        if (!tmp) {
            return -1;
        }
        p->cmds = tmp;
        *cap = new_cap;
    }
    Command *c = &p->cmds[p->num_cmds++];
    memset(c, 0, sizeof(*c));
    return 0;
}

static bool is_redirect(TokenType t) {
    return t == TOK_LT || t == TOK_GT || t == TOK_GTGT || t == TOK_ERR_GT;
}

static int apply_redirect(Command *cmd, TokenType op, const char *target) {
    char *copy = dup_str(target);
    if (!copy) {
        return -1;
    }
    if (op == TOK_LT) {
        free(cmd->in_file);
        cmd->in_file = copy;
    } else if (op == TOK_GT || op == TOK_GTGT) {
        free(cmd->out_file);
        cmd->out_file = copy;
        cmd->append = (op == TOK_GTGT);
    } else {
        free(cmd->err_file);
        cmd->err_file = copy;
    }
    return 0;
}

int parse_tokens(const TokenList *tokens, Pipeline **out, const char **err_msg) {
    *out = NULL;
    *err_msg = NULL;

    if (!tokens || tokens->count == 0) {
        return 0;
    }

    Pipeline *p = calloc(1, sizeof(Pipeline));
    if (!p) {
        *err_msg = "out of memory";
        return -1;
    }

    size_t cmd_cap = 0;
    if (pipeline_add_cmd(p, &cmd_cap) < 0) {
        *err_msg = "out of memory";
        goto error;
    }

    for (size_t i = 0; i < tokens->count; i++) {
        const Token *tok = &tokens->items[i];
        Command *cur = &p->cmds[p->num_cmds - 1];

        if (tok->type == TOK_WORD) {
            if (cmd_push_arg(cur, tok->text) < 0) {
                *err_msg = "out of memory";
                goto error;
            }
        } else if (is_redirect(tok->type)) {
            if (i + 1 >= tokens->count ||
                tokens->items[i + 1].type != TOK_WORD) {
                *err_msg = "syntax error: missing redirect target";
                goto error;
            }
            if (apply_redirect(cur, tok->type, tokens->items[i + 1].text) < 0) {
                *err_msg = "out of memory";
                goto error;
            }
            i++;
        } else if (tok->type == TOK_PIPE) {
            if (cur->argc == 0) {
                *err_msg = "syntax error: empty command before '|'";
                goto error;
            }
            if (i + 1 >= tokens->count) {
                *err_msg = "syntax error: empty command after '|'";
                goto error;
            }
            if (pipeline_add_cmd(p, &cmd_cap) < 0) {
                *err_msg = "out of memory";
                goto error;
            }
        } else if (tok->type == TOK_AMP) {
            if (cur->argc == 0) {
                *err_msg = "syntax error: missing command before '&'";
                goto error;
            }
            if (i + 1 != tokens->count) {
                *err_msg = "syntax error: '&' must be at the end";
                goto error;
            }
            p->background = true;
        }
    }

    if (p->cmds[p->num_cmds - 1].argc == 0) {
        *err_msg = "syntax error: missing command";
        goto error;
    }

    *out = p;
    return 0;

error:
    pipeline_free(p);
    return -1;
}

void pipeline_free(Pipeline *p) {
    if (!p) {
        return;
    }
    for (size_t i = 0; i < p->num_cmds; i++) {
        Command *c = &p->cmds[i];
        if (c->argv) {
            for (size_t j = 0; j < c->argc; j++) {
                free(c->argv[j]);
            }
            free(c->argv);
        }
        free(c->in_file);
        free(c->out_file);
        free(c->err_file);
    }
    free(p->cmds);
    free(p);
}
