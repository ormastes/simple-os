"""Exercise the native wget front end against a private HTTPS fixture."""
import hashlib
import http.server
import os
from pathlib import Path
import re
import ssl
import subprocess
import sys
import tempfile
import threading

payload = bytes(range(256)) * 128
digest = hashlib.sha256(payload).hexdigest()


class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        if self.path == "/retry" and self.server.first:
            self.server.first = False
            self.send_error(503)
            return
        self.send_response(200)
        self.send_header("Content-Length", str(len(payload)))
        self.end_headers()
        self.wfile.write(payload)


tool = Path(sys.argv[1]).resolve(strict=True)
with tempfile.TemporaryDirectory() as directory:
    root = Path(directory)
    cert, key = root / "ca.pem", root / "key.pem"
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                    "-days", "1", "-subj", "/CN=localhost", "-addext",
                    "subjectAltName=IP:127.0.0.1", "-keyout", key, "-out", cert],
                   stderr=subprocess.DEVNULL, check=True)
    env = dict(os.environ, SSL_CERT_FILE=str(cert), NO_PROXY="*", no_proxy="*")

    def call(*args, code=0, program=tool):
        result = subprocess.run([program, *args], cwd=root, env=env, capture_output=True,
                                text=True, timeout=12)
        if result.returncode != code:
            raise RuntimeError((args, result.returncode, result.stdout, result.stderr))
        return result.stdout.strip()

    with http.server.HTTPServer(("127.0.0.1", 0), Handler) as server:
        server.first = True
        tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        tls.load_cert_chain(cert, key)
        server.socket = tls.wrap_socket(server.socket, server_side=True)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        host = f"https://127.0.0.1:{server.server_port}"
        worker = tool.with_name("download")
        for args in [("-o",), ("-t", "6"), ("-c", "bad"), (host,),
                     ("http://localhost", "--sha256", digest),
                     (host, "-o", "one", "-O", "two", "--sha256", digest)]:
            call(*args, code=2)
        result = call(host + "/blob", "-o", "file name", "--sha256", digest)
        job = result.splitlines()[0]
        assert re.fullmatch("[a-f0-9]{32}", job)
        assert call("status", job, program=worker) == "published"
        assert (root / "file name").read_bytes() == payload
        assert call("-q", "-O", "second", host, "--sha256", digest) == ""
        assert (root / "second").read_bytes() == payload
        call(host + "/folder/bin?version=1", "--sha256", digest)
        assert (root / "bin").read_bytes() == payload
        call(host + "/retry", "--sha256", digest, "-t", "2")
        assert (root / "retry").read_bytes() == payload
        token = call("submit", host, "from-queue", digest, program=worker)
        call("-c", token)
        assert (root / "from-queue").read_bytes() == payload
        call(host, "-o", "invalid", "--sha256", "0" * 64, code=4)
        assert not (root / "invalid").exists()
        call(host, "-o", "second", "--sha256", digest, code=5)
        assert (root / "second").read_bytes() == payload
        server.shutdown()
print("Hosted wget and queue interoperability passed")
