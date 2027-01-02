"""Process-level checks invoked by smoke.py --queue-only."""
import os
import re
import subprocess
import threading
import time


def exercise(server, tool, root, cert, host, payload, digest):
    settings = dict(cwd=root, env={"SSL_CERT_FILE": str(cert), "PATH": "/usr/bin:/bin"},
                    capture_output=True, text=True)

    def invoke(*args, rc=0):
        result = subprocess.run([tool, *args], timeout=15, **settings)
        if result.returncode != rc:
            raise RuntimeError((args, result.returncode, result.stdout, result.stderr))
        return result.stdout.strip()

    def state(job, expected):
        if invoke("status", job) != expected:
            raise RuntimeError((job, expected))

    def submit(route, name):
        job = invoke("submit", host + route, name, digest)
        if not re.fullmatch("[0-9a-f]{32}", job):
            raise RuntimeError("invalid job identifier")
        return job

    store = root / ".simple-downloads"
    store.symlink_to(root)
    invoke("submit", host + "/binary", "example", digest, rc=5)
    store.unlink()
    invoke("status", "../private", rc=2)
    invoke("submit", host + "/binary", "../escape", digest, rc=2)
    invoke("submit", "https://user@example.com/file", "alias", digest, rc=2)
    server.observed = []
    dest = root / "binary file"
    job = submit("/resume-queue", dest.name)
    if store.stat().st_mode & 0o077 or (store / job).stat().st_mode & 0o077:
        raise RuntimeError("queue exposed to another user")
    state(job, "queued")
    invoke("run", job, rc=3)
    state(job, "failed")
    if dest.exists() or (store / job / "checkpoint").stat().st_size != 100:
        raise RuntimeError("failed transfer did not preserve only its own prefix")
    invoke("retry", job)
    state(job, "queued")
    invoke("run", job)
    state(job, "published")
    invoke("run", job)
    if server.observed != [(None, None), ("bytes=100-", '"v1"')] or dest.read_bytes() != payload:
        raise RuntimeError("wrong resume, replay or final bytes")
    invoke("retry", job, rc=2)

    # Model a crash after no-clobber link but before the durable status update.
    record = store / job / "job.sdn"
    os.link(dest, store / job / "payload")
    record.write_text(record.read_text().replace("state: published", "state: verifying"))
    invoke("retry", job)
    state(job, "published")
    if dest.stat().st_nlink != 1:
        raise RuntimeError("publication recovery leaked a hard link")

    server.started = threading.Event()
    server.release = threading.Event()
    active = submit("/blocked", "wait")
    with subprocess.Popen([tool, "run", active], cwd=root, env=settings["env"]) as worker:
        try:
            if not server.started.wait(5):
                raise RuntimeError("worker did not reach TLS peer")
            state(active, "transferring")
            invoke("run", active, rc=6)
            invoke("retry", active, rc=6)
        finally:
            worker.kill()
            worker.wait()
            server.release.set()
    invoke("retry", active)
    state(active, "queued")
    other = submit("/binary", dest.name)
    invoke("run", other, rc=5)
    state(other, "failed")
    if dest.read_bytes() != payload:
        raise RuntimeError("destination changed")
    for action, code in [("pause", 7), ("cancel", 8)]:
        server.started.clear()
        server.release.clear()
        server.observed.clear()
        token = submit("/resume-control", action)
        invoke("pause", token)
        state(token, "paused")
        invoke("run", token, rc=2)
        invoke("resume", token)
        invoke("run", token, "0", rc=2)
        with subprocess.Popen([tool, "run", token], cwd=root, env=settings["env"]) as worker:
            try:
                if not server.started.wait(5):
                    raise RuntimeError("missing transfer")
                time.sleep(.2)
                invoke(action, token)
                if worker.wait(timeout=5) != code:
                    raise RuntimeError((action, worker.returncode))
            finally:
                server.release.set()
                if worker.poll() is None:
                    worker.kill()
        if (root / action).exists():
            raise RuntimeError("unexpected publication")
        if action == "cancel":
            state(token, "cancelled")
            invoke("retry", token, rc=2)
            if (store / token / "checkpoint").exists():
                raise RuntimeError("cancel left a checkpoint")
        else:
            state(token, "paused")
            invoke("resume", token)
            start = time.monotonic()
            invoke("run", token, "8388608")
            elapsed = time.monotonic() - start
            if elapsed < 1.5 or server.observed[-1] != ("bytes=100-", '"v1"'):
                raise RuntimeError((elapsed, server.observed))
            if (root / action).read_bytes() != payload:
                raise RuntimeError("wrong resumed bytes")
            invoke("cancel", token, rc=2)
            state(token, "published")
            print("PASS rate limit and 206 resume", round(elapsed, 2))
    print("PASS pause and cancellation during blocked HTTPS")
    record.write_text('state: queued\nurl: "untrusted"\n')
    invoke("run", job, rc=5)
    print("PASS queue persistence, resume, replay, publication recovery, exclusion, kill, conflicts")
