"""Local authorized fixtures only. The seed uses the stock Python binding."""
from pathlib import Path
import hashlib
import socket
import subprocess
import sys
import tempfile
import time
import libtorrent as lt

tool = Path(sys.argv[1]).resolve()
data = bytes(range(256)) * 1025
digest = hashlib.sha256(data).hexdigest()


def run(*args, rc=0):
    proc = subprocess.run([tool, *args], cwd=out, capture_output=True, text=True, timeout=40)
    if proc.returncode != rc or list(out.glob(".torrent-*")):
        raise RuntimeError((args, proc.returncode, proc.stdout, proc.stderr, list(out.iterdir())))
    return proc.stdout


def check(version, flags):
    files = lt.file_storage()
    files.add_file(source.name, len(data))
    creator = lt.create_torrent(files, 16384, flags)
    creator.set_priv(True)
    lt.set_piece_hashes(creator, str(seed))
    info = creator.generate()
    meta = root / f"{version}.torrent"
    meta.write_bytes(lt.bencode(info))
    report = run("inspect", meta)
    hashes = lt.torrent_info(info).info_hashes()
    for kind in ["v1", "v2"]:
        expected = version in ("hybrid", "canary", kind)
        if (f"{kind}: {getattr(hashes, kind)}" in report) != expected:
            raise RuntimeError(report)
    if "private: true" not in report or f"bytes: {len(data)}" not in report:
        raise RuntimeError(report)
    config = dict(listen_interfaces="127.0.0.1:0", outgoing_interfaces="127.0.0.1",
                  enable_dht=False, enable_lsd=False, enable_upnp=False, enable_natpmp=False,
                  enable_incoming_utp=False, enable_outgoing_utp=False, dht_bootstrap_nodes="")
    session = lt.session(config)
    handle = session.add_torrent(dict(ti=lt.torrent_info(info), save_path=str(seed)))
    for _ in range(100):
        if handle.status().is_seeding and session.listen_port() >= 1024:
            break
        time.sleep(0.05)
    else:
        raise RuntimeError(handle.status().errc.message())
    port = str(session.listen_port())
    target = out / version
    if version == "canary":
        # Add untrusted discovery hints only to the receiver's metainfo.
        with socket.socket() as canary:
            canary.bind(("127.0.0.1", 0))
            canary.listen()
            canary.settimeout(0.25)
            address = f"http://127.0.0.1:{canary.getsockname()[1]}".encode()
            info[b"announce"] = address + b"/announce"
            info[b"url-list"] = [address + b"/seed"]
            meta.write_bytes(lt.bencode(info))
            run("receive", meta, port, target.name, digest)
            try:
                connection, _ = canary.accept()
            except TimeoutError:
                pass
            else:
                connection.close()
                raise RuntimeError("private torrent contacted a discovery service")
    else:
        run("receive", meta, port, target.name, digest)
    if target.read_bytes() != data:
        raise RuntimeError("binary mismatch")
    if version == "hybrid":
        run("receive", meta, port, "wrong", "0" * 64, rc=4)
        run("receive", meta, port, "../escape", digest, rc=2)
        run("receive", meta, "127.0.0.1:8080", "invalid", digest, rc=2)
        target.write_bytes(b"preserved")
        run("receive", meta, port, target.name, digest, rc=5)
        if target.read_bytes() != b"preserved" or (out / "wrong").exists():
            raise RuntimeError("publication policy violated")
        info[b"info"][b"name"] = b"../unsafe"
        meta.write_bytes(lt.bencode(info))
        run("inspect", meta, rc=3)
        meta.write_bytes(b"l" * 200 + b"e" * 200)
        run("inspect", meta, rc=3)
    print("PASS", version, len(data), flush=True)


with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    seed = root / "seed"
    out = root / "receive"
    seed.mkdir()
    out.mkdir()
    source = seed / "fixture.bin"
    source.write_bytes(data)
    for label, flags in [("v1", lt.create_torrent.v1_only),
                         ("v2", lt.create_torrent.v2_only), ("hybrid", 0), ("canary", 0)]:
        if len(sys.argv) == 2 or label in sys.argv[2:]:
            check(label, flags)
