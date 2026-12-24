CC := cc
CFLAGS := -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Wpedantic -g
ASAN_FLAGS := -fsanitize=address,undefined -fno-omit-frame-pointer

SRCS := src/main.c src/lexer.c src/parser.c src/exec.c src/builtins.c src/jobs.c
OBJS := $(SRCS:.c=.o)

CORE_SRCS := src/lexer.c src/parser.c

.PHONY: all test asan fuzz clean

all: mini-shell

mini-shell: $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

test_lexer: tests/test_lexer.c src/lexer.c
	$(CC) $(CFLAGS) -Isrc -o $@ $^

test_parser: tests/test_parser.c $(CORE_SRCS)
	$(CC) $(CFLAGS) -Isrc -o $@ $^

test: mini-shell test_lexer test_parser
	./test_lexer
	./test_parser
	python3 tests/run_tests.py ./mini-shell

asan: CFLAGS += $(ASAN_FLAGS)
asan: clean test

fuzz_parser: tests/fuzz_parser.c $(CORE_SRCS)
	$(CC) $(CFLAGS) -Isrc -o $@ $^

fuzz: fuzz_parser
	./fuzz_parser 60

clean:
	rm -f $(OBJS) mini-shell test_lexer test_parser fuzz_parser
	rm -rf *.dSYM
