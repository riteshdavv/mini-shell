# Test Results

## Linux Verification (Ubuntu 24.04 — Primary Source of Truth)

### Environment

```text
$ uname -a
Linux 52f8ba588c29 7.0.14-linuxkit #1 SMP PREEMPT Fri Oct 30 13:45:20 UTC 2026 aarch64 aarch64 aarch64 GNU/Linux

$ cc --version
cc (Ubuntu 13.3.0-6ubuntu2~24.04.2) 13.3.0
Copyright (C) 2023 Free Software Foundation, Inc.
```

### Unit Tests, Scripted Scenarios (S1–S12), & ASan + LSan + UBSan (`make test` & `make asan`)

```text
$ make test
./test_lexer
test_lexer: all tests passed
./test_parser
test_parser: all tests passed
python3 tests/run_tests.py ./mini-shell
PASS test_s1_echo
PASS test_s2_redirect_in_out
PASS test_s3_redirect_append
PASS test_s4_redirect_stderr
PASS test_redirect_builtin_and_missing_input
PASS test_s5_pipeline_three_stage
PASS test_s6_sigpipe_no_hang
PASS test_s7_exit_status
PASS test_var_expansion
PASS test_s8_nosuchcmd
PASS test_s9_cd_pwd
PASS test_s10_syntax_errors
PASS test_s11_no_zombies
PASS test_background_and_jobs_builtin
PASS test_s12_no_fd_leak_pipelines
PASS test_export_builtin
All 16 scripted scenarios passed.

$ python3 tests/test_pty_sigint.py ./mini-shell
PASS test_pty_sigint

$ python3 tests/test_pty_job_control.py ./mini-shell
PASS test_pty_job_control

$ make asan
./test_lexer
test_lexer: all tests passed
./test_parser
test_parser: all tests passed
python3 tests/run_tests.py ./mini-shell
PASS test_s1_echo
PASS test_s2_redirect_in_out
PASS test_s3_redirect_append
PASS test_s4_redirect_stderr
PASS test_redirect_builtin_and_missing_input
PASS test_s5_pipeline_three_stage
PASS test_s6_sigpipe_no_hang
PASS test_s7_exit_status
PASS test_var_expansion
PASS test_s8_nosuchcmd
PASS test_s9_cd_pwd
PASS test_s10_syntax_errors
PASS test_s11_no_zombies
PASS test_background_and_jobs_builtin
PASS test_s12_no_fd_leak_pipelines
PASS test_export_builtin
All 16 scripted scenarios passed.
```

---

## macOS Verification (`arm64-apple-darwin24.6.0`)

### Environment

```text
$ uname -a
Darwin Riteshs-MacBook.local 24.6.0 Darwin Kernel Version 24.6.0: Mon Jul 14 11:30:34 PDT 2025; root:xnu-11417.140.69~1/RELEASE_ARM64_T8103 arm64

$ cc --version
Apple clang version 17.0.0 (clang-1700.0.13.5)
```

### Fuzzing (`make fuzz`) & Interactive PTY Tests

```text
$ make fuzz
./fuzz_parser 60
fuzz_parser: 6573575 iterations in 60s with 0 crashes

$ python3 tests/test_pty_job_control.py ./mini-shell
PASS test_pty_job_control
```
