"""Loopback-only wire peer and metainfo generator without libtorrent."""
import hashlib
from pathlib import Path
import socket
import struct
import subprocess
import sys
import tempfile

TOOL = Path(sys.argv[1]).resolve()
SIZE = 16384
DATA = bytes(range(256)) * 64 + bytes(reversed(range(256))) * 64
DIGEST = hashlib.sha256(DATA).hexdigest()
HEADER = b"\x13BitTorrent protocol"


def encode(x):
    if isinstance(x, int):
        return b"i%d" % x + b"e"
    if isinstance(x, bytes):
        return b"%d:" % len(x) + x
    return b"d" + b"".join(encode(k) + encode(x[k]) for k in sorted(x)) + b"e"


def metadata(kind):
    name = b"sample.bin"
    info = {b"name": name, b"piece length": SIZE, b"private": 1}
    meta = {b"info": info}
    blocks = [DATA[:SIZE], DATA[SIZE:]]
    if kind != "v2":
        info.update({b"length": len(DATA), b"pieces": b"".join(hashlib.sha1(b).digest() for b in blocks)})
    if kind != "v1":
        layer = b"".join(hashlib.sha256(b).digest() for b in blocks)
        root = hashlib.sha256(layer).digest()
        info[b"meta version"] = 2
        info[b"file tree"] = {name: {b"": {b"length": len(DATA), b"pieces root": root}}}
        meta[b"piece layers"] = {root: layer}
    v1 = hashlib.sha1(encode(info)).digest()
    v2 = hashlib.sha256(encode(info)).digest()
    topics = []
    if kind != "v2":
        topics.append("xt=urn:btih:" + v1.hex())
    if kind != "v1":
        topics.append("xt=urn:btmh:1220" + v2.hex())
    return encode(meta), "magnet:?" + "&".join(topics), v2[:20] if kind == "v2" else v1


def read(sock, size):
    data = bytearray()
    while len(data) < size:
        part = sock.recv(size - len(data))
        if not part:
            raise EOFError("peer disconnected")
        data.extend(part)
    return bytes(data)


def frame(body):
    return struct.pack(">I", len(body)) + body


def seed(conn, swarm, corrupt):
    conn.settimeout(5)
    # Plain loopback fixture only. Decline unsupported protocol handshakes.
    hello = read(conn, 68)
    if hello[:20] != HEADER:
        return False
    assert hello[:20] == HEADER and hello[28:48] == swarm, hello.hex()
    conn.sendall(HEADER + bytes(8) + swarm + b"-PY0001-independent!" +
                 frame(b"\x05\xc0") + frame(b"\x01"))
    requested = set()
    for _ in range(24):
        length, = struct.unpack(">I", read(conn, 4))
        if length > 65536:
            raise ValueError("oversized frame")
        msg = read(conn, length)
        if msg[:1] != b"\x06":
            continue
        index, begin, count = struct.unpack(">III", msg[1:])
        assert index in (0, 1) and begin == 0 and count == SIZE
        requested.add(index)
        block = DATA[index * SIZE:(index + 1) * SIZE]
        if corrupt and index == 1:
            block = bytes([block[0] ^ 1]) + block[1:]
        conn.sendall(frame(b"\x07" + msg[1:9] + block))
        if requested == {0, 1}:
            return True
    raise RuntimeError("did not request both pieces")


def exercise(kind, folder):
    corrupt = kind == "corrupt"
    meta, magnet, swarm = metadata("hybrid" if corrupt else kind)
    path = folder / "sample.torrent"
    path.write_bytes(meta)
    report = subprocess.check_output([TOOL, "inspect", path], text=True, timeout=5)
    assert "magnet: " + magnet in report.splitlines(), report
    with socket.socket() as listener:
        listener.bind(("127.0.0.1", 0))
        listener.listen()
        listener.settimeout(22)
        args = [TOOL, "receive", path, str(listener.getsockname()[1]), kind, DIGEST]
        wrong = magnet[:-1] + ("a" if magnet[-1] != "a" else "b")
        invalid = [wrong, magnet + "&tr=bad"]
        if kind == "hybrid":
            invalid.append(magnet.split("&")[0])
        for value in [] if corrupt else invalid:
            r = subprocess.run([*args, value], cwd=folder, capture_output=True, timeout=4)
            assert r.returncode == 3 and not (folder / kind).exists(), r
        with subprocess.Popen([*args, magnet], cwd=folder) as worker:
            try:
                for _ in range(2):
                    conn, _ = listener.accept()
                    with conn:
                        if seed(conn, swarm, corrupt):
                            if corrupt:
                                # Refuse further connections after the malformed piece.
                                listener.close()
                                conn.close()
                                assert worker.wait(timeout=38) == 3
                            else:
                                assert worker.wait(timeout=8) == 0
                            break
                else:
                    raise RuntimeError("unsupported peer protocol")
            finally:
                if worker.poll() is None:
                    worker.kill()
    if corrupt:
        assert not (folder / kind).exists()
    else:
        assert (folder / kind).read_bytes() == DATA
    assert not list(folder.glob(".torrent-*"))
    print("PASS independent", kind, len(DATA), flush=True)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as root:
        for version in sys.argv[2:] or ["v1", "v2", "hybrid", "corrupt"]:
            exercise(version, Path(root))
