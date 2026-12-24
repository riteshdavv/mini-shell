# mini-shell

An interactive Unix shell written in C11 and POSIX (`fork`, `execvp`, `pipe`, `dup2`, `sigaction`, `waitpid`), built without third-party libraries.

## Build & Run

```sh
make          # build ./mini-shell
./mini-shell  # start interactive REPL
make test     # run unit tests (lexer, parser) + scripted scenarios (S1-S12)
make asan     # rebuild with AddressSanitizer + UBSan and run all tests
make fuzz     # run 60-second random-input fuzz test on lexer + parser
make clean    # remove build artifacts
```

## Features

- **Command execution:** Runs external programs via `fork`/`execvp` with `PATH` lookup and reports exit codes (`127` for not found, `126` for not executable, `128 + signal` for signal-terminated children).
- **Pipelines:** Arbitrary-length pipelines (`a | b | c`) with strict file descriptor cleanup.
- **Redirections:** `<` (stdin), `>` (stdout truncate, mode `0644`), `>>` (stdout append), and `2>` (stderr, when `2>` starts an unquoted token).
- **Builtins & expansion:** `cd [dir]`, `pwd`, `exit [n]`, `export NAME=value`, `jobs`, `fg [%n]`, `bg [%n]`, plus `$VAR` and `$?` expansion (honoring single/double quotes and `\$` escapes).
- **Background jobs, job control & signals:** `&` runs pipelines in the background, `SIGCHLD` + `waitpid` reaps finished children without zombies, interactive mode ignores `SIGINT`/`SIGQUIT`/`SIGTSTP` at the prompt while restoring defaults in children, and `Ctrl+Z` (`SIGTSTP`) stops foreground jobs so they can be resumed with `bg %n` or `fg %n`.

## Explicit Non-Goals

- Scripting (`if`, loops, functions)
- Globbing (`*.c`)
- Command history or line editing (e.g. `readline`)
- Command chaining (`;`, `&&`, `||`)
- Here-documents (`<<`) and aliases
- `2>>` stderr append redirection

## Design

### Process Groups for `a | b | c`

```text
mini-shell (pgid = shell_pid, holds TTY in interactive mode)
  │
  └── fork() x 3 ──► process group pgid = pid(a)
                       ├── child 0: a  (stdout -> pipe0[1])
                       ├── child 1: b  (stdin  <- pipe0[0], stdout -> pipe1[1])
                       └── child 2: c  (stdin  <- pipe1[0])
```

### File Descriptor Table Per Process

- **Parent:** Creates `n - 1` pipes before forking, closes all `2 * (n - 1)` pipe FDs immediately after the fork loop, and waits for all `n` children (returning `c`'s exit status).
- **Child `i`:** Duplicates `pipes[i-1][0]` to `stdin` (if `i > 0`) and `pipes[i][1]` to `stdout` (if `i + 1 < n`), closes **every** pipe FD, then applies explicit `<`/`>`/`>>`/`2>` redirections (which override pipe ends).

### Signal & Reaping Strategy

- **Interactive shell:** Ignores `SIGINT`, `SIGQUIT`, `SIGTSTP`, `SIGTTIN`, `SIGTTOU` at the prompt and transfers foreground terminal control (`tcsetpgrp`) to foreground pipelines. Scripted mode (`!isatty(0)`) skips terminal control.
- **Children:** Restore `SIG_DFL` for all signals before `execvp`.
- **Zombies (`SIGCHLD`):** The `SIGCHLD` handler only saves `errno`, sets a `volatile sig_atomic_t` flag, and restores `errno`. `reap_children()` drains `waitpid(-1, &st, WNOHANG | WUNTRACED | WCONTINUED)` before each prompt and after foreground waits. `SIGCHLD` is blocked with `sigprocmask` around `fork()` and `jobs_add()` so fast-exiting children cannot be reaped before registration.

## Testing

- **Unit tests:** `tests/test_lexer.c` and `tests/test_parser.c` cover quotes, escapes, operators without spaces, `2>` rules, long lines, and all syntax errors.
- **Scripted scenarios (`tests/run_tests.py`):** Compares stdout and exit codes against `bash` for S1–S10, verifies zero zombie children after 50 background jobs (S11: scans `/proc/*/stat` on Linux, `ps` on macOS), and verifies zero leaked file descriptors across 200 sequential pipelines (S12: checks `/proc/self/fd` on Linux, `/dev/fd` on macOS).
- **Sanitizers & Fuzzing:** `make asan` builds with `-fsanitize=address,undefined`; `make fuzz` runs `tests/fuzz_parser.c` for 60 seconds against random byte sequences.

## Known Limitations

- Builtins inside a pipeline run in the child process and do not modify the parent shell's state.
- Multiple redirections of the same type on one command (e.g. `echo hi > a > b`) keep only the last file without creating/truncating earlier files.
- `cmd > f 2> f` opens `f` twice independently rather than duplicating fd 1 to fd 2.
- Redirected builtins fail if standard descriptors (`0`/`1`/`2`) were closed by the caller prior to launch.
