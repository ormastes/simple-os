"""Concurrent loopback TLS fixture for the Linux batch supervisor."""
import os
import queue
import subprocess
import threading
import time


def serve(handler, payload):
    key = handler.path.rsplit("/", 1)[1]
    server = handler.server
    server.arrivals.put(key)
    if not server.gates[key].wait(12):
        return
    handler.send_response(200)
    handler.send_header("Content-Length", str(len(payload)))
    handler.end_headers()
    handler.wfile.write(payload)


def exercise(server, tool, root, cert, host, payload, digest):
    config = dict(cwd=root, env={"SSL_CERT_FILE": str(cert), "PATH": "/usr/bin:/bin"},
                  stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    server.arrivals = queue.Queue()
    server.gates = {}

    def cli(*args, code=0):
        r = subprocess.run([tool, *args], timeout=8, **config)
        if r.returncode != code:
            raise RuntimeError((args, r))
        return r.stdout.strip()

    def add(name):
        server.gates[name] = threading.Event()
        return cli("submit", host + "/pool/" + name, name, digest)

    def wait_status(job, expected):
        end = time.monotonic() + 6
        while time.monotonic() < end:
            state = cli("status", job)
            if state == expected:
                return
            time.sleep(.05)
        raise RuntimeError((job, expected, state))

    for args in [("0",), ("5",), ("-1",), ("2", "1"), ("2", "3x"), ("1", "0")]:
        cli("drain", *args, code=2)
    ids = {name: add(name) for name in ["one", "two", "three", "four"]}
    for index, job in enumerate(ids.values()):
        os.utime(root / ".simple-downloads" / job, (100 + index, 100 + index))
    with subprocess.Popen([tool, "drain", "2"], **config) as batch:
        try:
            assert {server.arrivals.get(timeout=5) for _ in range(2)} == {"one", "two"}
            cli("drain", "4", code=6)
            assert server.arrivals.empty()
            assert cli("status", ids["three"]) == "queued"
            cli("pause", ids["four"])
            server.gates["two"].set()
            assert server.arrivals.get(timeout=5) == "three"
            server.gates["three"].set()
            wait_status(ids["three"], "published")
            assert cli("status", ids["one"]) == "transferring"
            server.gates["one"].set()
            output, error = batch.communicate(timeout=8)
            assert batch.returncode == 0, (batch.returncode, output, error)
            for name in ["one", "two", "three"]:
                assert ids[name] + " exit 0" in output, output
                assert (root / name).read_bytes() == payload
            assert server.arrivals.empty() and not (root / "four").exists()
        finally:
            for gate in server.gates.values():
                gate.set()
            if batch.poll() is None:
                batch.kill()
    print("PASS two-slot limit, queued pause, refill around a stalled job, exclusive drain", flush=True)
    jobs = [add("five"), add("six")]
    cli("background", "2", "16777216")
    assert {server.arrivals.get(timeout=5) for _ in range(2)} == {"five", "six"}
    start = time.monotonic()
    server.gates["five"].set()
    server.gates["six"].set()
    for job in jobs:
        wait_status(job, "published")
    elapsed = time.monotonic() - start
    assert elapsed >= 1.5, elapsed
    for name in ["five", "six"]:
        assert (root / name).read_bytes() == payload
    print("PASS detached shared rate, 32 MiB in", round(elapsed, 2), "seconds")


def failures(tool, root, cert, host, payload, digest):
    config = dict(cwd=root, env={"SSL_CERT_FILE": str(cert), "PATH": "/usr/bin:/bin"},
                  text=True, capture_output=True, timeout=10)

    def cli(*args, code=0):
        r = subprocess.run([tool, *args], **config)
        assert r.returncode == code, r
        return r.stdout.strip()

    first = cli("submit", host + "/binary", "wrong.bin", "0" * 64)
    second = cli("submit", host + "/binary", "ok.bin", digest)
    os.utime(root / ".simple-downloads" / first, (10, 10))
    out = cli("drain", code=4)
    assert out.splitlines() == ["File verification failed", first + " exit 4", second + " exit 0"], out
    assert cli("status", first) == "failed"
    assert cli("status", second) == "published"
    assert not (root / "wrong.bin").exists()
    assert (root / "ok.bin").read_bytes() == payload
    assert not cli("drain", "4")
    print("PASS default sequential drain, failed digest surfaced, subsequent job published")
