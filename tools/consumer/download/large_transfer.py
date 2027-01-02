"""Linux 10 GiB loopback acceptance check. Set TMPDIR to a disk with 12 GiB free."""
import hashlib
from http.server import BaseHTTPRequestHandler, HTTPServer
import os
from pathlib import Path
import shutil
import ssl
import subprocess
import sys
import tempfile
import threading
import time

MIB = 1 << 20
BLOCKS = 10 * 1024
BODY = bytes(range(256)) * 4096


def chunks():
    for n in range(BLOCKS):
        yield n.to_bytes(8, "big") + BODY[8:]


class Peer(BaseHTTPRequestHandler):
    def do_GET(self):
        self.send_response(200)
        self.send_header("Content-Length", str(BLOCKS * MIB))
        self.send_header("ETag", '"large-fixture"')
        self.end_headers()
        for block in chunks():
            self.wfile.write(block)


def rss_kib(pid):
    # Include the HTTPS and digest helpers. Shared pages may be counted twice.
    try:
        base = Path("/proc") / str(pid)
        resident = int((base / "statm").read_text().split()[1])
        children = (base / "task" / str(pid) / "children").read_text().split()
    except (FileNotFoundError, ProcessLookupError):
        return 0
    return resident * os.sysconf("SC_PAGE_SIZE") // 1024 + sum(map(rss_kib, children))


def run(tool, root):
    if shutil.disk_usage(root).free < 12 * 1024 * MIB:
        raise RuntimeError("select TMPDIR with at least 12 GiB free")
    expected = hashlib.sha256()
    for block in chunks():
        expected.update(block)
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                    "-days", "1", "-subj", "/CN=localhost", "-addext",
                    "subjectAltName=IP:127.0.0.1", "-keyout", "key", "-out", "cert"],
                   cwd=root, check=True, stderr=subprocess.DEVNULL)
    env = {"SSL_CERT_FILE": str(root / "cert"), "PATH": "/usr/bin:/bin"}
    with HTTPServer(("127.0.0.1", 0), Peer) as server:
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.load_cert_chain(root / "cert", root / "key")
        server.socket = ctx.wrap_socket(server.socket, server_side=True)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        url = f"https://127.0.0.1:{server.server_port}/large"
        job = subprocess.check_output([tool, "submit", url, "data", expected.hexdigest()],
                                      cwd=root, env=env, text=True).strip()
        start = time.monotonic()
        peak = 0
        with subprocess.Popen([tool, "run", job], cwd=root, env=env) as worker:
            while worker.poll() is None:
                peak = max(peak, rss_kib(worker.pid))
                time.sleep(0.02)
            if worker.returncode:
                raise RuntimeError(f"worker status {worker.returncode}")
        elapsed = time.monotonic() - start
        server.shutdown()
    state = subprocess.check_output([tool, "status", job], cwd=root, env=env, text=True)
    if state.strip() != "published":
        raise RuntimeError("missing publication receipt")
    with (root / "data").open("rb") as output:
        for index, block in enumerate(chunks()):
            if output.read(MIB) != block:
                raise RuntimeError(f"mismatch at MiB {index}")
        if output.read(1):
            raise RuntimeError("trailing data")
    print(f"bytes={BLOCKS * MIB} seconds={elapsed:.2f} peak_sampled_kib={peak} sha256={expected.hexdigest()}")
    if not 0 < peak <= 128 * 1024:
        raise RuntimeError("missing sample or absolute RSS exceeded 128 MiB")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        run(Path(sys.argv[1]).resolve(), Path(directory))
