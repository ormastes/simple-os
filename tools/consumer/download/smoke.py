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
    with http.server.HTTPServer(("127.0.0.1", 0), Peer) as server:
        tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        tls.load_cert_chain(cert, key)
        server.socket = tls.wrap_socket(server.socket, server_side=True)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        host = f"https://127.0.0.1:{server.server_port}"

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
        server.shutdown()
        print("PASS", len(payload), "binary bytes, 10 cases")
