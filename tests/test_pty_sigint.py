#!/usr/bin/env python3
"""Automated PTY test for interactive Ctrl+C (SIGINT) behavior (PRD 7.3)."""
import fcntl
import os
import pty
import select
import subprocess
import sys
import termios
import time


def read_until(fd: int, needle: bytes, timeout: float = 5.0) -> bytes:
    buf = b""
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        r, _, _ = select.select([fd], [], [], 0.1)
        if fd in r:
            chunk = os.read(fd, 4096)
            if not chunk:
                break
            buf += chunk
            if needle in buf:
                return buf
    raise AssertionError(f"Timed out waiting for {needle!r}; got {buf!r}")


def main():
    if len(sys.argv) < 2:
        print(f"usage: {sys.argv[0]} <path-to-mini-shell>", file=sys.stderr)
        sys.exit(2)

    shell_bin = os.path.abspath(sys.argv[1])
    master_fd, slave_fd = pty.openpty()

    def child_setup():
        os.setsid()
        fcntl.ioctl(slave_fd, termios.TIOCSCTTY, 0)

    proc = subprocess.Popen(
        [shell_bin],
        stdin=slave_fd,
        stdout=slave_fd,
        stderr=slave_fd,
        preexec_fn=child_setup,
        close_fds=True,
    )
    os.close(slave_fd)

    try:
        read_until(master_fd, b"mini-shell> ")

        # 1. Ctrl+C at the prompt should keep the shell alive.
        os.write(master_fd, b"\x03")
        os.write(master_fd, b"echo still_here\n")
        out = read_until(master_fd, b"mini-shell> ")
        assert b"still_here" in out, f"Expected still_here, got {out!r}"

        # 2. Ctrl+C during 'sleep 10' should kill sleep, not mini-shell.
        os.write(master_fd, b"sleep 10\n")
        time.sleep(0.3)
        os.write(master_fd, b"\x03")
        read_until(master_fd, b"mini-shell> ")

        os.write(master_fd, b"echo after_sigint\n")
        out = read_until(master_fd, b"mini-shell> ")
        assert b"after_sigint" in out, f"Expected after_sigint, got {out!r}"

        os.write(master_fd, b"exit 0\n")
        rc = proc.wait(timeout=5)
        assert rc == 0, f"Expected exit 0, got {rc}"
        print("PASS test_pty_sigint")
    finally:
        os.close(master_fd)
        if proc.poll() is None:
            proc.kill()
            proc.wait()


if __name__ == "__main__":
    main()
