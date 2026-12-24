# mini-shell

An interactive Unix shell written in C11 and POSIX (`fork`, `execvp`, `pipe`, `dup2`, `sigaction`, `waitpid`), built from scratch with zero third-party libraries.

## Quick Start

```sh
make          # build ./mini-shell
./mini-shell  # start interactive REPL
make test     # run unit tests + 16 scripted scenarios (compared against bash)
make asan     # rebuild with AddressSanitizer + UBSan (+ LeakSanitizer on Linux)
make fuzz     # run 60-second random-input fuzzer on lexer + parser
make clean    # remove build artifacts
```

### Example Session

```text
mini-shell> printf 'b\na\nc\n' | sort | head -2 > out.txt
mini-shell> cat out.txt
a
b
mini-shell> export NAME=Qualcomm
mini-shell> echo "Hello $NAME"
Hello Qualcomm
mini-shell> false
mini-shell> echo $?
1
mini-shell> sleep 30
^Z
[1]+ Stopped  sleep 30
mini-shell> bg %1
[1]+ sleep 30 &
```

## Features

- **Command execution:** Runs external programs via `fork`/`execvp` with `PATH` lookup and reports exit codes (`127` not found, `126` not executable, `128 + signal` for signal-terminated children).
- **Pipelines:** Arbitrary-length pipelines (`a | b | c`) with strict file descriptor cleanup.
- **Redirections:** `<` (stdin), `>` (stdout truncate, mode `0644`), `>>` (stdout append), and `2>` (stderr, recognized when `2>` starts an unquoted token).
- **Builtins & expansion:** `cd [dir]`, `pwd`, `exit [n]`, `export NAME=value`, `jobs`, `fg [%n]`, `bg [%n]`, plus quote-aware `$VAR` and `$?` expansion (`'$VAR'` stays literal, `"$VAR"` expands, `\$VAR` escapes).
- **Background jobs, job control & signals:** `&` runs pipelines in the background, `SIGCHLD` + `waitpid` reaps finished children with zero zombies, interactive mode ignores `SIGINT`/`SIGQUIT`/`SIGTSTP` at the prompt while restoring `SIG_DFL` in children, and `Ctrl+Z` (`SIGTSTP`) stops foreground jobs for `bg %n` / `fg %n`.

## Explicit Non-Goals

- Scripting (`if`, loops, functions)
- Globbing (`*.c`)
- Command history or line editing (e.g. `readline`)
- Command chaining (`;`, `&&`, `||`)
- Here-documents (`<<`) and aliases
- `2>>` stderr append redirection

## How It Works (Design)

### 1. Pipeline Process Groups & File Descriptors (`a | b | c`)

```text
mini-shell (parent, pgid = shell_pid, holds TTY at prompt)
  │  creates 2 pipes (FDs 3..6), blocks SIGCHLD, forks 3 children,
  │  then closes FDs 3..6 immediately so readers see EOF on exit.
  ▼
process group pgid = pid(a)  [receives TTY via tcsetpgrp in interactive mode]
  ├── child 0: a   fd 0 <- TTY       | fd 1 -> pipe0[1]  | FDs 3..6 closed
  ├── child 1: b   fd 0 <- pipe0[0]  | fd 1 -> pipe1[1]  | FDs 3..6 closed
  └── child 2: c   fd 0 <- pipe1[0]  | fd 1 -> TTY       | FDs 3..6 closed
```

- **Explicit redirects override pipes:** `apply_redirections()` runs *after* `dup2()` for pipes.
- **Avoid `setpgid` race:** `setpgid()` is called in **both** parent and child.
- **Safe child failure:** Failed `execvp()` calls `_exit(127/126)` instead of `exit()` so parent `stdio` buffers are not flushed twice.

### 2. Signal & Zombie-Free Reaping Strategy

- **At the prompt (interactive mode):** `mini-shell` ignores `SIGINT`, `SIGQUIT`, `SIGTSTP`, `SIGTTIN`, and `SIGTTOU`. In scripted mode (`!isatty(0)`), terminal control (`tcsetpgrp`) is skipped.
- **In children:** `SIG_DFL` is restored for all signals before `execvp()`, so `Ctrl+C`, `Ctrl+Z`, and `SIGPIPE` (`yes | head -3`) behave normally.
- **`SIGCHLD` reaping:** The handler only saves `errno`, sets a `volatile sig_atomic_t` flag, and restores `errno`. `reap_children()` drains `waitpid(-1, &st, WNOHANG | WUNTRACED | WCONTINUED)` before each prompt and after foreground waits.
- **No reap-before-register race:** `SIGCHLD` is blocked with `sigprocmask(SIG_BLOCK, ...)` around `fork()` and `jobs_add()`.

## Project Layout

```text
src/
  main.c        # REPL (getline), interactive TTY setup, prompt notifications
  lexer.c/.h    # dynamic tokenizer, quotes/escapes, $VAR & $? expansion
  parser.c/.h   # Pipeline/Command structs, syntax validation, cleanup
  builtins.c/.h # cd, pwd, exit, export, jobs, fg, bg
  exec.c/.h     # pipes, fork, setpgid, dup2, redirections, wait
  jobs.c/.h     # job table, SIGCHLD handler, reap_children, fg/bg control
tests/
  test_lexer.c / test_parser.c   # C unit tests
  run_tests.py                   # S1-S12 scripted scenarios vs bash + zombie/FD checks
  test_pty_sigint.py             # automated PTY Ctrl+C test
  test_pty_job_control.py        # automated PTY Ctrl+Z -> bg %1 -> fg %1 test
  fuzz_parser.c                  # 60-second random-input front-end fuzzer
docs/
  results.md                     # verified Ubuntu 24.04 & macOS test outputs
```

## Testing

- **Unit & scripted tests:** `make test` runs `test_lexer`, `test_parser`, and `tests/run_tests.py` (S1–S12, verifying `0` zombies via `/proc/*/stat` on Linux / `ps` on macOS, and `0` leaked FDs across 200 pipelines via `/proc/self/fd` / `/dev/fd`).
- **PTY interactive tests:** `python3 tests/test_pty_sigint.py ./mini-shell` and `python3 tests/test_pty_job_control.py ./mini-shell`.
- **Sanitizers & fuzzing:** `make asan` runs under AddressSanitizer + UBSan (+ LeakSanitizer on Linux); `make fuzz` runs `tests/fuzz_parser.c` for 60s (`6.57M+` iterations, `0` crashes). Full outputs are recorded in [docs/results.md](docs/results.md).

## Known Limitations

- Builtins inside a pipeline run in the child process and do not modify the parent shell's state.
- `$VAR` expansion does not perform `IFS` word-splitting or braced `${VAR}` syntax.
- Multiple redirections of the same type on one command (e.g. `echo hi > a > b`) keep only the last file without creating/truncating earlier files.
- `cmd > f 2> f` opens `f` twice independently rather than duplicating fd 1 to fd 2.
- Redirected builtins fail if standard descriptors (`0`/`1`/`2`) were closed by the caller prior to launch.
