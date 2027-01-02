"""Disposable loopback peers. Run as a normal user with pyftpdlib and pyOpenSSL."""
import contextlib
import getpass
import hashlib
import logging
import os
from pathlib import Path
import re
import socket
import subprocess
import sys
import tempfile
import threading
import time

from pyftpdlib.authorizers import DummyAuthorizer
from pyftpdlib.handlers import FTPHandler, TLS_FTPHandler
from pyftpdlib.servers import FTPServer

tool = Path(sys.argv[1]).resolve()
payload = bytes(range(256)) * 4097
digest = hashlib.sha256(payload).hexdigest()
logging.disable(logging.INFO)


class Implicit(TLS_FTPHandler):
    tls_control_required = tls_data_required = True

    def handle(self):
        self.secure_connection(self.ssl_context)

    def handle_ssl_established(self):
        super().handle()


def invoke(*args, code=0):
    result = subprocess.run([tool, *args], timeout=15, capture_output=True, text=True)
    if result.returncode != code:
        raise RuntimeError((args, result))
    return result.stdout.strip()


def transfer(url, name, code=0, sha=digest):
    action = "submit-plaintext-ftp" if url.startswith("ftp:") else "submit"
    token = invoke(action, url, name, sha)
    assert re.fullmatch("[0-9a-f]{32}", token), token
    invoke("run", token, code=code)
    assert invoke("status", token) == ("failed" if code else "published")
    if code:
        assert not Path(name).exists()
    else:
        assert Path(name).read_bytes() == payload


def ftp(source):
    cert = Path.cwd() / "cert"
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                    "-days", "1", "-subj", "/CN=localhost", "-addext",
                    "subjectAltName=IP:127.0.0.1", "-keyout", "key", "-out", cert],
                   check=True, stderr=subprocess.DEVNULL)
    Implicit.certfile = str(cert)
    Implicit.keyfile = "key"
    for scheme, handler in [("ftp", FTPHandler), ("ftps", Implicit)]:
        handler.authorizer = DummyAuthorizer()
        handler.authorizer.add_anonymous(str(source), perm="elr")
        server = FTPServer(("127.0.0.1", 0), handler)
        stop = threading.Event()

        def serve():
            while not stop.is_set():
                server.serve_forever(timeout=.05, blocking=False, handle_exit=False)

        port = server.socket.getsockname()[1]
        thread = threading.Thread(target=serve)
        thread.start()
        try:
            url = f"{scheme}://127.0.0.1:{port}/binary"
            if scheme == "ftp":
                invoke("submit", url, "legacy", digest, code=2)
            else:
                os.environ.pop("SSL_CERT_FILE", None)
                transfer(url, "untrusted", 3)
                os.environ["SSL_CERT_FILE"] = str(cert)
            transfer(url, scheme)
            transfer(url, scheme + "-wrong", 4, "0" * 64)
            print("PASS", scheme, flush=True)
        finally:
            stop.set()
            thread.join()
            server.close_all()


@contextlib.contextmanager
def daemon(args):
    proc = subprocess.Popen(args, stdout=subprocess.DEVNULL)
    try:
        yield
    finally:
        proc.terminate()
        proc.wait(timeout=5)


def sftp(source):
    root = Path.cwd()
    for name in ["host", "client", "other"]:
        subprocess.run(["ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-f", name], check=True)
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        port = sock.getsockname()[1]
    config = root / "sshd.conf"
    config.write_text(f"""ListenAddress 127.0.0.1
Port {port}
HostKey {root}/host
AuthorizedKeysFile {root}/client.pub
PidFile {root}/pid
PasswordAuthentication no
KbdInteractiveAuthentication no
UsePAM no
DisableForwarding yes
ForceCommand internal-sftp -R
Subsystem sftp internal-sftp
LogLevel ERROR
""")
    hosts = root / "known"
    os.environ.update(SSH_AUTH_SOCK=str(root / "agent"), SIMPLE_SFTP_USER=getpass.getuser(),
                      SIMPLE_SFTP_KNOWN_HOSTS=str(hosts))
    with daemon(["ssh-agent", "-D", "-a", str(root / "agent")]), daemon(
            ["/usr/sbin/sshd", "-D", "-e", "-f", config]):
        for _ in range(100):
            if (root / "agent").exists() and (root / "pid").exists():
                break
            time.sleep(.03)
        subprocess.run(["ssh-add", "-q", "client"], check=True)
        url = f"sftp://127.0.0.1:{port}{source}/binary"
        for key, code in [("host", 0), ("other", 3)]:
            hosts.write_text(f"[127.0.0.1]:{port} " + Path(key + ".pub").read_text())
            transfer(url, "sftp-" + key, code)
        hosts.write_text("")
        transfer(url, "unknown", 3)
        print("PASS sftp agent, changed and unknown host keys")


with tempfile.TemporaryDirectory() as folder:
    os.chdir(folder)
    source = Path.cwd() / "public"
    source.mkdir()
    (source / "binary").write_bytes(payload)
    if "--sftp-only" not in sys.argv:
        ftp(source)
    if "--ftp-only" not in sys.argv:
        sftp(source)
