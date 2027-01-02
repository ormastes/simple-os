"""Exercise only child processes created by this test, never a caller's PID."""
import contextlib
import os
from pathlib import Path
import signal
import subprocess
import sys

tool = str(Path(sys.argv[1]).resolve())
fixture = """
import ctypes, signal, sys
# Include both a false stat terminator and an embedded newline.
if ctypes.CDLL(None).prctl(15, b'fixture) S 1\\n)', 0, 0, 0):
    sys.exit(8)
signal.signal(signal.SIGTERM, lambda *_: sys.exit(43))
print('ready', flush=True)
sys.stdin.read(1)
"""


@contextlib.contextmanager
def child(*cmd):
    with subprocess.Popen(cmd, text=True, stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE) as proc:
        try:
            yield proc
        finally:
            if proc.poll() is None:
                proc.stdin.close()
                proc.wait(timeout=3)


def run(*args, code, answer=""):
    result = subprocess.run([tool, *args], text=True, input=answer,
                            capture_output=True, timeout=5)
    assert result.returncode == code, (result.returncode, result.stdout, result.stderr)
    return result.stdout.strip()


def preview(proc, expected):
    assert proc.stdout.readline().startswith("Confirm")
    assert proc.stdout.readline().strip() == expected
    assert "anon_inode:[pidfd]" in {
        os.readlink(fd) for fd in Path(f"/proc/{proc.pid}/fd").iterdir()
    }


def exercise(stale):
    with child(sys.executable, "-c", fixture) as target:
        assert target.stdout.readline() == "ready\n"
        pid = str(target.pid)
        boot = Path("/proc/sys/kernel/random/boot_id").read_text().strip()
        stat = Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()
        identity = f"pid={pid} uid={os.getuid()} start_ticks={stat[19]} boot_id={boot}"
        expected = "SIGTERM " + identity
        if not stale:
            assert run("inspect", pid, code=0) == identity
            run("force", pid, code=2)
            run("terminate", "0" + pid, code=2)
            run("terminate", pid, code=4)
            for key in ("uid=", "start_ticks=", "boot_id="):
                wrong = expected.replace(key, key + "9")
                run("terminate", pid, code=4, answer=wrong + "\n")
            assert target.poll() is None
        with child(tool, "terminate", pid) as action:
            preview(action, expected)
            if stale:
                target.stdin.close()
                assert target.wait(timeout=3) == 0
            output, _ = action.communicate(expected + "\n", timeout=3)
            if stale:
                assert action.returncode == 3 and "exited" in output
            else:
                assert action.returncode == 0 and "SIGTERM sent" in output
                assert target.wait(timeout=3) == 43


signal.alarm(20)
exercise(False)
exercise(True)
print("PASS owned-child identity, pidfd, cancellation, stale target and SIGTERM")
