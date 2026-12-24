#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lexer.h"

static void test_basic_and_whitespace(void) {
    TokenList list;
    const char *err = NULL;

    assert(lex_line("   echo   hello   world  \n", 0, &list, &err) == 0);
    assert(err == NULL);
    assert(list.count == 3);
    assert(list.items[0].type == TOK_WORD && strcmp(list.items[0].text, "echo") == 0);
    assert(list.items[1].type == TOK_WORD && strcmp(list.items[1].text, "hello") == 0);
    assert(list.items[2].type == TOK_WORD && strcmp(list.items[2].text, "world") == 0);
    token_list_free(&list);
}

static void test_empty_and_null(void) {
    TokenList list;
    const char *err = NULL;

    assert(lex_line("", 0, &list, &err) == 0);
    assert(list.count == 0);
    token_list_free(&list);

    assert(lex_line("   \t  \n ", 0, &list, &err) == 0);
    assert(list.count == 0);
    token_list_free(&list);
}

static void test_quotes_and_escapes(void) {
    TokenList list;
    const char *err = NULL;

    /* Single quotes preserve everything literally */
    assert(lex_line("echo 'hello | > \"world\" \\\\'", 0, &list, &err) == 0);
    assert(list.count == 2);
    assert(strcmp(list.items[1].text, "hello | > \"world\" \\\\") == 0);
    token_list_free(&list);

    /* Double quotes allow \" and \\ */
    assert(lex_line("echo \"a \\\"b\\\" \\\\ c\"", 0, &list, &err) == 0);
    assert(list.count == 2);
    assert(strcmp(list.items[1].text, "a \"b\" \\ c") == 0);
    token_list_free(&list);

    /* Unquoted backslash escapes spaces and operators */
    assert(lex_line("echo hello\\ world \\|foo", 0, &list, &err) == 0);
    assert(list.count == 3);
    assert(strcmp(list.items[1].text, "hello world") == 0);
    assert(strcmp(list.items[2].text, "|foo") == 0);
    token_list_free(&list);

    /* Empty quotes produce empty word tokens */
    assert(lex_line("echo \"\" ''", 0, &list, &err) == 0);
    assert(list.count == 3);
    assert(strcmp(list.items[1].text, "") == 0);
    assert(strcmp(list.items[2].text, "") == 0);
    token_list_free(&list);

    /* Adjacent quoted and unquoted segments form one word */
    assert(lex_line("foo\"bar baz\"'qux'", 0, &list, &err) == 0);
    assert(list.count == 1);
    assert(strcmp(list.items[0].text, "foobar bazqux") == 0);
    token_list_free(&list);
}

static void test_operators_without_spaces(void) {
    TokenList list;
    const char *err = NULL;

    assert(lex_line("ls>out", 0, &list, &err) == 0);
    assert(list.count == 3);
    assert(list.items[0].type == TOK_WORD && strcmp(list.items[0].text, "ls") == 0);
    assert(list.items[1].type == TOK_GT);
    assert(list.items[2].type == TOK_WORD && strcmp(list.items[2].text, "out") == 0);
    token_list_free(&list);

    assert(lex_line("a|b>>c<d&", 0, &list, &err) == 0);
    assert(list.count == 8);
    assert(list.items[0].type == TOK_WORD && strcmp(list.items[0].text, "a") == 0);
    assert(list.items[1].type == TOK_PIPE);
    assert(list.items[2].type == TOK_WORD && strcmp(list.items[2].text, "b") == 0);
    assert(list.items[3].type == TOK_GTGT);
    assert(list.items[4].type == TOK_WORD && strcmp(list.items[4].text, "c") == 0);
    assert(list.items[5].type == TOK_LT);
    assert(list.items[6].type == TOK_WORD && strcmp(list.items[6].text, "d") == 0);
    assert(list.items[7].type == TOK_AMP);
    token_list_free(&list);
}

static void test_stderr_redirect_rules(void) {
    TokenList list;
    const char *err = NULL;

    /* 2> at start of unquoted token */
    assert(lex_line("cmd 2>err", 0, &list, &err) == 0);
    assert(list.count == 3);
    assert(list.items[0].type == TOK_WORD);
    assert(list.items[1].type == TOK_ERR_GT);
    assert(list.items[2].type == TOK_WORD && strcmp(list.items[2].text, "err") == 0);
    token_list_free(&list);

    /* echo 2 > f -> word "2", GT, word "f" */
    assert(lex_line("echo 2 > f", 0, &list, &err) == 0);
    assert(list.count == 4);
    assert(list.items[1].type == TOK_WORD && strcmp(list.items[1].text, "2") == 0);
    assert(list.items[2].type == TOK_GT);
    assert(list.items[3].type == TOK_WORD && strcmp(list.items[3].text, "f") == 0);
    token_list_free(&list);

    /* echo a2>f -> word "a2", GT, word "f" */
    assert(lex_line("echo a2>f", 0, &list, &err) == 0);
    assert(list.count == 4);
    assert(list.items[1].type == TOK_WORD && strcmp(list.items[1].text, "a2") == 0);
    assert(list.items[2].type == TOK_GT);
    assert(list.items[3].type == TOK_WORD && strcmp(list.items[3].text, "f") == 0);
    token_list_free(&list);

    /* Quoted '2'>f -> word "2", GT, word "f" */
    assert(lex_line("'2'>f", 0, &list, &err) == 0);
    assert(list.count == 3);
    assert(list.items[0].type == TOK_WORD && strcmp(list.items[0].text, "2") == 0);
    assert(list.items[1].type == TOK_GT);
    token_list_free(&list);

    /* 2>> is not supported: lexes as TOK_ERR_GT followed by TOK_GT */
    assert(lex_line("cmd 2>>err", 0, &list, &err) == 0);
    assert(list.count == 4);
    assert(list.items[1].type == TOK_ERR_GT);
    assert(list.items[2].type == TOK_GT);
    token_list_free(&list);
}

static void test_long_line_and_errors(void) {
    TokenList list;
    const char *err = NULL;

    size_t len = 10000;
    char *big = malloc(len + 6);
    assert(big != NULL);
    memcpy(big, "echo ", 5);
    memset(big + 5, 'x', len);
    big[len + 5] = '\0';

    assert(lex_line(big, 0, &list, &err) == 0);
    assert(list.count == 2);
    assert(strlen(list.items[1].text) == len);
    token_list_free(&list);
    free(big);

    assert(lex_line("echo 'unterminated", 0, &list, &err) == -1);
    assert(err != NULL);
    token_list_free(&list);

    assert(lex_line("echo \"unterminated\\\"", 0, &list, &err) == -1);
    assert(err != NULL);
    token_list_free(&list);
}

static void test_var_and_status_expansion(void) {
    TokenList list;
    const char *err = NULL;

    assert(setenv("MINI_LEX_TEST", "qualcomm", 1) == 0);
    assert(lex_line("echo $? \"$?\" '$?' \\$? $MINI_LEX_TEST $NO_SUCH_VAR $",
                    42, &list, &err) == 0);
    assert(list.count == 8);
    assert(strcmp(list.items[1].text, "42") == 0);
    assert(strcmp(list.items[2].text, "42") == 0);
    assert(strcmp(list.items[3].text, "$?") == 0);
    assert(strcmp(list.items[4].text, "$?") == 0);
    assert(strcmp(list.items[5].text, "qualcomm") == 0);
    assert(strcmp(list.items[6].text, "") == 0);
    assert(strcmp(list.items[7].text, "$") == 0);
    token_list_free(&list);
}

int main(void) {
    test_basic_and_whitespace();
    test_empty_and_null();
    test_quotes_and_escapes();
    test_operators_without_spaces();
    test_stderr_redirect_rules();
    test_long_line_and_errors();
    test_var_and_status_expansion();
    printf("test_lexer: all tests passed\n");
    return 0;
}
