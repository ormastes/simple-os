"""Exercise detached workers against a gated private TLS peer."""
import os
import subprocess
import threading
import time


def exercise(server, tool, root, cert, host, payload, digest):
    env = dict(cwd=root, env={"SSL_CERT_FILE": str(cert), "PATH": "/usr/bin:/bin"},
               text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    server.partial = threading.Event()
    server.proceed = threading.Event()

    def cli(*args, code=0, lines=""):
        r = subprocess.run([tool, *args], input=lines, timeout=4, **env)
        if r.returncode != code:
            raise RuntimeError((args, r))
        return r.stdout.strip()

    def wait_for(job, expected):
        end = time.monotonic() + 6
        while time.monotonic() < end:
            state = cli("progress", job)
            if state == expected:
                return
            time.sleep(.05)
        raise RuntimeError((state, expected))

    cli("start", "", code=2)
    cli("watch", "../invalid", code=2)
    job = cli("submit", host + "/gate", "one.bin", digest)
    cli("--tui", lines=f"start {job}\nq\n")
    try:
        assert server.partial.wait(4)
        wait_for(job, "transferring staged_bytes=65536")
        assert "staged_bytes=65536" in cli("list")
        cli("start", job, code=2)
        assert not (root / "one.bin").exists()
        with subprocess.Popen([tool, "watch", job], **env) as watch:
            try:
                time.sleep(.7)
                server.proceed.set()
                output, err = watch.communicate(timeout=6)
                assert watch.returncode == 0 and "staged_bytes=65536" in output, (output, err)
                assert output.strip().endswith("published staged_bytes=-"), output
            finally:
                if watch.poll() is None:
                    watch.kill()
    finally:
        server.proceed.set()
    assert (root / "one.bin").read_bytes() == payload
    server.partial.clear()
    server.proceed.clear()
    active = cli("submit", host + "/gate", "two.bin", digest)
    try:
        cli("background")
        assert server.partial.wait(4)
        cli("drain", code=6)
        cli("pause", active)
        wait_for(active, "paused staged_bytes=65536")
    finally:
        server.proceed.set()
    assert not (root / "two.bin").exists()
    cli("cancel", active)
    cli("start", active, code=2)
    print("PASS detached TUI and batch, staging visibility, watch, lock, pause and cancel")
