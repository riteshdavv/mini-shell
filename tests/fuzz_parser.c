#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "lexer.h"
#include "parser.h"

int main(int argc, char **argv) {
    int seconds = 5;
    if (argc > 1) {
        seconds = atoi(argv[1]);
        if (seconds <= 0) {
            seconds = 5;
        }
    }

    srand((unsigned int)time(NULL));
    time_t end = time(NULL) + seconds;
    unsigned long long iters = 0;

    char buf[512];
    while (time(NULL) < end) {
        size_t len = (size_t)(rand() % (sizeof(buf) - 1));
        for (size_t i = 0; i < len; i++) {
            /* Include printable ASCII, quotes, operators, and arbitrary non-NUL bytes. */
            int r = rand() % 255 + 1;
            buf[i] = (char)r;
        }
        buf[len] = '\0';

        TokenList list;
        const char *err = NULL;
        if (lex_line(buf, 0, &list, &err) == 0) {
            Pipeline *p = NULL;
            if (parse_tokens(&list, &p, &err) == 0) {
                pipeline_free(p);
            }
        }
        token_list_free(&list);
        iters++;
    }

    printf("fuzz_parser: %llu iterations in %ds with 0 crashes\n", iters, seconds);
    return 0;
}
