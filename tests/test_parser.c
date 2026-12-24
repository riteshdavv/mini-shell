#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "lexer.h"
#include "parser.h"

static Pipeline *must_parse(const char *line) {
    TokenList list;
    const char *err = NULL;
    assert(lex_line(line, 0, &list, &err) == 0);

    Pipeline *p = NULL;
    assert(parse_tokens(&list, &p, &err) == 0);
    assert(err == NULL);
    token_list_free(&list);
    return p;
}

static void must_fail_parse(const char *line) {
    TokenList list;
    const char *err = NULL;
    if (lex_line(line, 0, &list, &err) < 0) {
        token_list_free(&list);
        assert(err != NULL);
        return;
    }

    Pipeline *p = NULL;
    assert(parse_tokens(&list, &p, &err) == -1);
    assert(p == NULL);
    assert(err != NULL);
    token_list_free(&list);
}

static void test_valid_pipelines(void) {
    Pipeline *p = must_parse("   ");
    assert(p == NULL);

    p = must_parse("echo hello world");
    assert(p != NULL);
    assert(p->num_cmds == 1);
    assert(!p->background);
    assert(p->cmds[0].argc == 3);
    assert(strcmp(p->cmds[0].argv[0], "echo") == 0);
    assert(strcmp(p->cmds[0].argv[2], "world") == 0);
    assert(p->cmds[0].argv[3] == NULL);
    pipeline_free(p);

    p = must_parse("<in cat -n>>out 2>err");
    assert(p->num_cmds == 1);
    assert(p->cmds[0].argc == 2);
    assert(strcmp(p->cmds[0].argv[0], "cat") == 0);
    assert(strcmp(p->cmds[0].argv[1], "-n") == 0);
    assert(strcmp(p->cmds[0].in_file, "in") == 0);
    assert(strcmp(p->cmds[0].out_file, "out") == 0);
    assert(p->cmds[0].append == true);
    assert(strcmp(p->cmds[0].err_file, "err") == 0);
    pipeline_free(p);

    p = must_parse("printf 'b\\na\\n' | sort | head -2 &");
    assert(p->num_cmds == 3);
    assert(p->background == true);
    assert(strcmp(p->cmds[0].argv[0], "printf") == 0);
    assert(strcmp(p->cmds[1].argv[0], "sort") == 0);
    assert(strcmp(p->cmds[2].argv[0], "head") == 0);
    assert(strcmp(p->cmds[2].argv[1], "-2") == 0);
    pipeline_free(p);
}

static void test_syntax_errors(void) {
    const char *bad_lines[] = {
        "| ls",
        "ls |",
        "ls | | wc",
        "ls >",
        "ls <",
        "ls >>",
        "ls 2>",
        "ls > | wc",
        "ls > &",
        "ls 2>> err",
        "ls & wc",
        "ls & | wc",
        "&",
        "ls | &",
        "> out",
        "echo 'unclosed",
        "echo \"unclosed",
    };

    size_t n = sizeof(bad_lines) / sizeof(bad_lines[0]);
    for (size_t i = 0; i < n; i++) {
        must_fail_parse(bad_lines[i]);
    }
}

int main(void) {
    test_valid_pipelines();
    test_syntax_errors();
    printf("test_parser: all tests passed\n");
    return 0;
}
