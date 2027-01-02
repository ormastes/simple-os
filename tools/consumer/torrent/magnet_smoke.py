"""Independent standard-library peer serving BEP 9 metadata and a single file."""
import hashlib
from pathlib import Path
import re
import socket
import struct
import subprocess
import sys
import tempfile

from independent import DATA, HEADER, SIZE, TOOL, encode, frame, read

payload = DATA[:SIZE]
digest = hashlib.sha256(payload).hexdigest()


def fixture(kind):
    name = b"../unsafe" if kind == "unsafe" else b"fixture.bin"
    info = {b"name": name, b"piece length": SIZE, b"private": 1}
    if kind != "v2":
        info.update({b"length": SIZE, b"pieces": hashlib.sha1(payload).digest()})
    if kind in ("v2", "hybrid"):
        info[b"meta version"] = 2
        info[b"file tree"] = {name: {b"": {b"length": SIZE, b"pieces root": bytes.fromhex(digest)}}}
    if kind == "v1":
        info[b"comment"] = b"x" * SIZE  # force a second BEP 9 metadata block
    blob = encode(info)
    v1 = hashlib.sha1(blob).digest()
    v2 = hashlib.sha256(blob).digest()
    topics = []
    if kind != "v2":
        topics.append("xt=urn:btih:" + v1.hex())
    if kind in ("v2", "hybrid"):
        topics.append("xt=urn:btmh:1220" + v2.hex())
    if kind == "corrupt":
        blob = blob.replace(name, b"changed.bin")
    return blob, "magnet:?" + "&".join(topics), v2[:20] if kind == "v2" else v1


def message(conn):
    length, = struct.unpack(">I", read(conn, 4))
    if length > 65536:
        raise RuntimeError("oversized frame")
    return read(conn, length)


def serve(conn, swarm, blob):
    conn.settimeout(6)
    hello = read(conn, 68)
    if hello[:20] != HEADER:
        return False
    if hello[28:48] != swarm:
        raise RuntimeError("wrong handshake")
    peer = b"-PY0002-independent!"
    if blob is None:
        conn.sendall(HEADER + bytes(8) + swarm + peer + frame(b"\x05\x80") + frame(b"\x01"))
        for _ in range(20):
            msg = message(conn)
            if msg[:1] == b"\x06":
                if struct.unpack(">III", msg[1:]) != (0, 0, SIZE):
                    raise RuntimeError("wrong payload request")
                conn.sendall(frame(b"\x07" + bytes(8) + payload))
                return True
        raise RuntimeError("no payload request")
    if not hello[25] & 16:
        raise RuntimeError("extension handshake missing")
    handshake = encode({b"m": {b"ut_metadata": 6}, b"metadata_size": len(blob)})
    conn.sendall(HEADER + bytes(5) + b"\x10\0\0" + swarm + peer + frame(b"\x14\0" + handshake))
    pending = set(range((len(blob) + SIZE - 1) // SIZE))
    remote = None
    for _ in range(32):
        msg = message(conn)
        if msg[:2] == b"\x14\0":
            remote = int(re.search(rb"11:ut_metadatai([0-9]+)e", msg)[1])
            if b"ut_pex" in msg:
                raise RuntimeError("unexpected peer discovery extension")
        if msg[:1] == b"\x06":
            raise RuntimeError("payload requested before validation")
        if msg[:2] != b"\x14\x06":
            continue
        index = int(re.search(rb"5:piecei([0-9]+)e", msg)[1])
        pending.remove(index)
        header = encode({b"msg_type": 1, b"piece": index, b"total_size": len(blob)})
        conn.sendall(frame(bytes((20, remote)) + header + blob[index * SIZE:(index + 1) * SIZE]))
        if not pending:
            return True
    raise RuntimeError("metadata requests incomplete")


def exercise(kind):
    blob, magnet, swarm = fixture(kind)
    with tempfile.TemporaryDirectory() as folder, socket.socket() as listener:
        listener.bind(("127.0.0.1", 0))
        listener.listen()
        listener.settimeout(12)
        port = str(listener.getsockname()[1])
        args = [TOOL, "magnet", magnet, port, "out.bin", digest]
        if kind == "v1":
            bad = [*args]
            bad[2] += "&tr=bad"
            if subprocess.run(bad, cwd=folder, timeout=3).returncode != 3:
                raise RuntimeError("accepted discovery hints")
        valid = kind in ("v1", "v2", "hybrid")
        with subprocess.Popen(args, cwd=folder) as worker:
            try:
                for part in ([blob, None] if valid else [blob]):
                    for _ in range(2):
                        conn, _ = listener.accept()
                        with conn:
                            if serve(conn, swarm, part):
                                break
                    else:
                        raise RuntimeError("no plain handshake")
                rc = worker.wait(timeout=14)
            finally:
                if worker.poll() is None:
                    worker.kill()
        dest = Path(folder) / "out.bin"
        if rc != (0 if valid else 3) or dest.exists() != valid:
            raise RuntimeError((kind, rc))
        if valid and dest.read_bytes() != payload:
            raise RuntimeError("wrong payload")
        if list(Path(folder).glob(".torrent-*")):
            raise RuntimeError("staging residue")
    print("PASS magnet", kind, len(blob), flush=True)


for case in sys.argv[2:] or ["v1", "v2", "hybrid", "unsafe", "corrupt"]:
    exercise(case)
