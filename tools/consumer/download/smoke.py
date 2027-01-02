"""Private loopback TLS peer for the installed native downloader."""
import hashlib
import http.server
import os
from pathlib import Path
import ssl
import subprocess
import sys
import tempfile
import threading

payload = bytes(range(256)) * 65537
digest = hashlib.sha256(payload).hexdigest()
tool = Path(sys.argv[1]).resolve()


class Peer(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path.startswith("/pool/"):
            from parallel_smoke import serve
            return serve(self, payload)
        if self.path == "/gate":
            self.send_response(200)
            self.send_header("Content-Length", str(len(payload)))
            self.send_header("ETag", '"gate"')
            self.end_headers()
            self.wfile.write(payload[:65536])
            self.server.partial.set()
            if self.server.proceed.wait(12):
                try:
                    self.wfile.write(payload[65536:])
                except (ConnectionError, ssl.SSLError):
                    pass
            return
        if self.path == "/blocked":
            self.server.started.set()
            self.server.release.wait(10)
            return
        if self.path.startswith("/resume"):
            request = (self.headers.get("Range"), self.headers.get("If-Range"))
            self.server.observed.append(request)
            initial = not request[0]
            full = self.path == "/resume-full"
            total = len(payload)
            self.send_response(200 if initial or full else 206)
            tag = '"v1"'
            if self.path == "/resume-weak":
                tag = 'W/"v1"'
            elif not initial and (full or self.path == "/resume-changed"):
                tag = '"v2"'
            self.send_header("ETag", tag)
            if not initial and not full:
                offset = 101 if self.path == "/resume-wrong" else 100
                self.send_header("Content-Range", f"bytes {offset}-{total - 1}/{total}")
            self.send_header("Content-Length", str(total if initial or full else total - 100))
            self.end_headers()
            try:
                if initial:
                    self.wfile.write(b"x" * 100 if full else payload[:100])
                    if self.path == "/resume-control":
                        self.server.started.set()
                        self.server.release.wait(10)
                else:
                    self.wfile.write(payload if full else payload[100:])
            except (ConnectionResetError, BrokenPipeError, ssl.SSLError):
                pass  # Invalid ranges are rejected before consuming the full response.
            return
        self.send_response(302 if self.path == "/redirect" else 200)
        if self.path == "/redirect":
            self.send_header("Location", "/binary")
            self.end_headers()
            return
        self.send_header("Content-Length", str(len(payload)))
        self.end_headers()
        self.wfile.write(payload if self.path == "/binary" else payload[:100])


with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    cert, key = root / "cert.pem", root / "key.pem"
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                    "-days", "1", "-subj", "/CN=localhost", "-addext",
                    "subjectAltName=IP:127.0.0.1", "-keyout", key, "-out", cert],
                   check=True, stderr=subprocess.DEVNULL)
    server_type = http.server.ThreadingHTTPServer if "--parallel" in sys.argv else http.server.HTTPServer
    with server_type(("127.0.0.1", 0), Peer) as server:
        tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        tls.load_cert_chain(cert, key)
        server.socket = tls.wrap_socket(server.socket, server_side=True)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        host = f"https://127.0.0.1:{server.server_port}"

        if "--batch-failure" in sys.argv:
            from parallel_smoke import failures
            failures(tool, root, cert, host, payload, digest)
        elif "--parallel" in sys.argv:
            from parallel_smoke import exercise
            exercise(server, tool, root, cert, host, payload, digest)
        elif "--background" in sys.argv:
            from background_smoke import exercise
            exercise(server, tool, root, cert, host, payload, digest)
        elif "--manager" in sys.argv or "--manager-gui" in sys.argv:
            from manager_smoke import exercise
            exercise(tool, root, cert, host, payload, digest, "--manager-gui" in sys.argv)
        elif "--queue-only" in sys.argv:
            from queue_smoke import exercise
            exercise(server, tool, root, cert, host, payload, digest)
        elif "--resume-only" in sys.argv:
            def attempt(route, status, sha=digest):
                result = subprocess.run([tool, host + route, "final", sha, "--resume"],
                                        cwd=root, timeout=15, env={"SSL_CERT_FILE": str(cert)})
                if result.returncode != status or (root / "final").exists() != (status == 0):
                    raise RuntimeError((route, status, result.returncode))
            for route, expected in [("/resume", 0), ("/resume-wrong", 3),
                                    ("/resume-changed", 3), ("/resume-full", 0),
                                    ("/resume-digest", 4)]:
                sha = "0" * 64 if expected == 4 else digest
                prefix = root / (".download-resume-" + sha)
                server.observed = []
                attempt(route, 3, sha)
                if prefix.stat().st_size != 100 or prefix.stat().st_mode & 0o077:
                    raise RuntimeError("insecure or wrong prefix")
                attempt(route, expected, sha)
                if server.observed != [(None, None), ("bytes=100-", '"v1"')]:
                    raise RuntimeError(server.observed)
                if expected == 0:
                    if (root / "final").read_bytes() != payload:
                        raise RuntimeError("wrong resumed content")
                    (root / "final").unlink()
                if expected == 3:
                    prefix.unlink()
                elif prefix.exists():
                    raise RuntimeError("stale cache")
            attempt("/resume-weak", 3)
            if list(root.glob(".download-*")):
                raise RuntimeError("weak checkpoint or leaked staging")
            prefix = root / (".download-resume-" + digest)
            prefix.symlink_to(cert)
            attempt("/resume", 3)
            if not prefix.is_symlink():
                raise RuntimeError("checkpoint symlink replaced")
            print("PASS resume, full restart, wrong range, changed ETag, digest, weak ETag and symlink")
        else:
            def check(code, url, name="test file", sha=digest, trust=True, via_path=False):
                env = {"PATH": f"{root}:{tool.parent}:/usr/bin:/bin"}
                if trust:
                    env["SSL_CERT_FILE"] = str(cert)
                result = subprocess.run([tool.name if via_path else tool, url, name, sha], cwd=root, env=env, timeout=15)
                if result.returncode != code or list(root.glob(".download-*")):
                    raise RuntimeError((url, name, code, result.returncode))

            url = host + "/binary"
            check(2, "http://127.0.0.1/")
            check(2, url, "../escape")
            check(2, url, sha="g" * 64)
            check(3, url, trust=False)
            check(3, host + "/truncated")
            check(3, host + "/redirect")
            check(4, url, sha="0" * 64)
            dest = root / "test file"
            if dest.exists():
                raise RuntimeError("published failed transfer")
            # A malicious helper earlier on PATH must never intercept a download.
            (root / (tool.name + ".https")).symlink_to("/usr/bin/false")
            check(0, url, via_path=True)
            if dest.read_bytes() != payload or dest.stat().st_mode & 0o077:
                raise RuntimeError("content or permissions")
            dest.write_bytes(b"original")
            check(5, url)
            (root / "alias").symlink_to(dest)
            check(5, url, "alias")
            if dest.read_bytes() != b"original" or not (root / "alias").is_symlink():
                raise RuntimeError("overwrote destination")
            print("PASS", len(payload), "binary bytes, 10 cases")
        server.shutdown()
