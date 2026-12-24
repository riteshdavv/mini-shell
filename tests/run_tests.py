#!/usr/bin/env python3
import os
import platform
import subprocess
import sys
import tempfile


def run_shell(shell_bin: str, script: str, cwd: str, timeout: int = 30):
    return subprocess.run(
        [shell_bin],
        input=script,
        text=True,
        capture_output=True,
        cwd=cwd,
        timeout=timeout,
    )


def compare_with_bash(shell_bin: str, name: str, script: str, cwd: str):
    sh_dir = tempfile.mkdtemp(prefix=f"{name}_sh_", dir=cwd)
    ba_dir = tempfile.mkdtemp(prefix=f"{name}_ba_", dir=cwd)
    sh_res = run_shell(shell_bin, script, sh_dir)
    ba_res = run_shell("bash", script, ba_dir)
    assert sh_res.stdout == ba_res.stdout, (
        f"{name}: stdout mismatch\nmini-shell: {sh_res.stdout!r}\nbash: {ba_res.stdout!r}"
    )
    assert sh_res.returncode == ba_res.returncode, (
        f"{name}: exit code mismatch\nmini-shell: {sh_res.returncode}\nbash: {ba_res.returncode}"
    )


def test_s1_echo(shell_bin: str, tmpdir: str):
    compare_with_bash(shell_bin, "S1_echo", "echo hello\n", tmpdir)


def test_s2_redirect_in_out(shell_bin: str, tmpdir: str):
    compare_with_bash(shell_bin, "S2_in_out", "echo hi > f2\ncat < f2\n", tmpdir)


def test_s3_redirect_append(shell_bin: str, tmpdir: str):
    compare_with_bash(
        shell_bin,
        "S3_append",
        "echo a >> f3\necho b >> f3\ncat f3\n",
        tmpdir,
    )


def test_s4_redirect_stderr(shell_bin: str, tmpdir: str):
    res = run_shell(shell_bin, "ls /nonexistent_xyz_999 2> err4\n", tmpdir)
    assert res.returncode != 0, "S4: expected non-zero exit code"
    assert res.stdout == "", f"S4: expected empty stdout, got {res.stdout!r}"
    err_path = os.path.join(tmpdir, "err4")
    assert os.path.exists(err_path), "S4: err4 file not created"
    with open(err_path, "r") as f:
        assert f.read().strip() != "", "S4: err4 file is empty"


def test_redirect_builtin_and_missing_input(shell_bin: str, tmpdir: str):
    res = run_shell(shell_bin, "pwd > pwd_out\ncat pwd_out\n", tmpdir)
    assert res.returncode == 0
    assert res.stdout.strip() == os.path.realpath(tmpdir)

    res_bad = run_shell(shell_bin, "cat < no_such_file_xyz\nexit\n", tmpdir)
    assert res_bad.returncode == 1


def test_s5_pipeline_three_stage(shell_bin: str, tmpdir: str):
    compare_with_bash(
        shell_bin,
        "S5_pipeline_3",
        "printf 'b\\na\\nc\\n' | sort | head -2\n",
        tmpdir,
    )


def test_s6_sigpipe_no_hang(shell_bin: str, tmpdir: str):
    compare_with_bash(shell_bin, "S6_yes_head", "yes | head -3\n", tmpdir)


def count_zombies(parent_pid: int) -> int:
    zombies = 0
    if platform.system() == "Linux":
        for entry in os.listdir("/proc"):
            if not entry.isdigit():
                continue
            stat_path = os.path.join("/proc", entry, "stat")
            try:
                with open(stat_path, "r") as f:
                    data = f.read()
            except OSError:
                continue
            rparen = data.rfind(")")
            if rparen < 0:
                continue
            fields = data[rparen + 2 :].split()
            if len(fields) >= 2:
                state, ppid = fields[0], int(fields[1])
                if ppid == parent_pid and state == "Z":
                    zombies += 1
    else:
        ps = subprocess.run(
            ["ps", "-axo", "pid=,ppid=,stat="],
            text=True,
            capture_output=True,
            check=True,
        )
        for line in ps.stdout.splitlines():
            parts = line.split()
            if len(parts) >= 3:
                ppid, stat = int(parts[1]), parts[2]
                if ppid == parent_pid and stat.startswith("Z"):
                    zombies += 1
    return zombies


def test_s11_no_zombies(shell_bin: str, tmpdir: str):
    proc = subprocess.Popen(
        [shell_bin],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        cwd=tmpdir,
    )
    try:
        script = ("sleep 0.2 &\n" * 50) + "sleep 1\npwd\n"
        proc.stdin.write(script)
        proc.stdin.flush()

        line = proc.stdout.readline()
        assert line.strip() == os.path.realpath(tmpdir), (
            f"S11: expected {os.path.realpath(tmpdir)!r}, got {line!r}"
        )

        z = count_zombies(proc.pid)
        assert z == 0, f"S11: found {z} zombie child processes!"

        proc.stdin.write("exit\n")
        proc.stdin.flush()
        proc.stdin.close()
        rc = proc.wait(timeout=10)
        assert rc == 0, f"S11: expected exit 0, got {rc}"
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait()


def test_background_and_jobs_builtin(shell_bin: str, tmpdir: str):
    script = "sleep 0.4 &\njobs\nsleep 0.6\njobs\n"
    res = run_shell(shell_bin, script, tmpdir)
    assert res.returncode == 0, f"jobs: expected 0, got {res.returncode}"
    lines = res.stdout.splitlines()
    assert len(lines) == 1, f"jobs: expected 1 active job line, got {lines}"
    assert "Running" in lines[0] and "sleep 0.4 &" in lines[0], (
        f"jobs: unexpected line {lines[0]!r}"
    )


def test_s12_no_fd_leak_pipelines(shell_bin: str, tmpdir: str):
    fd_dir = "/proc/self/fd" if platform.system() == "Linux" else "/dev/fd"
    lines = [f"ls {fd_dir} | wc -l\n"]
    lines.extend(["echo x | cat | cat > /dev/null\n"] * 200)
    lines.append(f"ls {fd_dir} | wc -l\n")
    res = run_shell(shell_bin, "".join(lines), tmpdir)
    assert res.returncode == 0, f"S12: expected 0, got {res.returncode}"
    counts = [int(x.strip()) for x in res.stdout.strip().splitlines()]
    assert len(counts) == 2, f"S12: expected 2 fd counts, got {counts}"
    assert counts[0] == counts[1], (
        f"S12: fd leak detected! start={counts[0]}, end={counts[1]}"
    )


def test_s7_exit_status(shell_bin: str, tmpdir: str):
    compare_with_bash(shell_bin, "S7_false_exit", "false\nexit\n", tmpdir)
    compare_with_bash(shell_bin, "S7_false_echo", "false\necho $?\n", tmpdir)
    compare_with_bash(shell_bin, "S7_exit_code", "exit 42\n", tmpdir)


def test_var_expansion(shell_bin: str, tmpdir: str):
    compare_with_bash(
        shell_bin,
        "var_expansion",
        "export MINI_EXP=qualcomm\necho $MINI_EXP \"$MINI_EXP\" '$MINI_EXP' \\$MINI_EXP\n",
        tmpdir,
    )


def test_s8_nosuchcmd(shell_bin: str, tmpdir: str):
    res = run_shell(shell_bin, "nosuchcmd_xyz_123\necho alive\n", tmpdir)
    assert res.returncode == 0, f"S8: expected 0, got {res.returncode}"
    assert res.stdout == "alive\n", f"S8: unexpected stdout {res.stdout!r}"
    assert res.stderr.strip() != "", "S8: expected error message on stderr"

    res_code = run_shell(shell_bin, "nosuchcmd_xyz_123\nexit\n", tmpdir)
    assert res_code.returncode == 127, f"S8: expected 127, got {res_code.returncode}"


def test_s9_cd_pwd(shell_bin: str, tmpdir: str):
    real_tmp = os.path.realpath("/tmp")
    res = run_shell(shell_bin, "cd /tmp\npwd\n", tmpdir)
    assert res.returncode == 0, f"S9: expected 0, got {res.returncode}"
    assert res.stdout.strip() == real_tmp, (
        f"S9: expected {real_tmp!r}, got {res.stdout.strip()!r}"
    )

    real_dir = os.path.realpath(tmpdir)
    compare_with_bash(shell_bin, "S9_cd_real", f"cd {real_dir}\npwd\n", tmpdir)


def test_s10_syntax_errors(shell_bin: str, tmpdir: str):
    script = (
        "| ls\n"
        "ls |\n"
        "ls | | wc\n"
        "ls >\n"
        "ls & wc\n"
        "echo 'unclosed\n"
        "echo recovered\n"
    )
    res = run_shell(shell_bin, script, tmpdir)
    assert res.returncode == 0, f"S10: expected 0, got {res.returncode}"
    assert res.stdout == "recovered\n", f"S10: unexpected stdout {res.stdout!r}"
    assert res.stderr.strip() != "", "S10: expected syntax error messages"


def test_export_builtin(shell_bin: str, tmpdir: str):
    compare_with_bash(
        shell_bin,
        "export_valid",
        "export MINI_TEST_VAR=hello_qualcomm\nprintenv MINI_TEST_VAR\n",
        tmpdir,
    )
    res_bad = run_shell(shell_bin, "export\nexit\n", tmpdir)
    assert res_bad.returncode == 1, f"export no-arg: expected 1, got {res_bad.returncode}"
    res_bad2 = run_shell(shell_bin, "export NOVAL\nexit\n", tmpdir)
    assert res_bad2.returncode == 1, f"export no-eq: expected 1, got {res_bad2.returncode}"


def main():
    if len(sys.argv) < 2:
        print(f"usage: {sys.argv[0]} <path-to-mini-shell>", file=sys.stderr)
        sys.exit(2)

    shell_bin = os.path.abspath(sys.argv[1])
    tests = [
        test_s1_echo,
        test_s2_redirect_in_out,
        test_s3_redirect_append,
        test_s4_redirect_stderr,
        test_redirect_builtin_and_missing_input,
        test_s5_pipeline_three_stage,
        test_s6_sigpipe_no_hang,
        test_s7_exit_status,
        test_var_expansion,
        test_s8_nosuchcmd,
        test_s9_cd_pwd,
        test_s10_syntax_errors,
        test_s11_no_zombies,
        test_background_and_jobs_builtin,
        test_s12_no_fd_leak_pipelines,
        test_export_builtin,
    ]

    with tempfile.TemporaryDirectory(prefix="mini_shell_test_") as tmpdir:
        for t in tests:
            t(shell_bin, tmpdir)
            print(f"PASS {t.__name__}")

    print(f"All {len(tests)} scripted scenarios passed.")


if __name__ == "__main__":
    main()
