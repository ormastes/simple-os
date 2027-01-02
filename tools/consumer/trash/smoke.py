"""Exercise only private temporary fixtures, including stale identity checks."""
import fcntl
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

tool = Path(sys.argv[1]).resolve()


def call(*args, rc=0):
    result = subprocess.run([tool, *args], cwd=root, timeout=5, text=True, capture_output=True)
    if result.returncode != rc:
        raise RuntimeError((args, result.returncode, result.stdout, result.stderr))
    return result.stdout


def preview(path):
    report = call("preview", path.name)
    token = report.splitlines()[1].split()[0]
    if not re.fullmatch("[0-9a-f]{64}", token) or f'"{path.name}"' not in report:
        raise RuntimeError(report)
    return token


with tempfile.TemporaryDirectory() as folder:
    parent = Path(folder)
    root = parent / "private"
    root.mkdir(mode=0o700)
    item = root / "a fixture"
    data = bytes(range(256))
    item.write_bytes(data)
    store = root / ".simple-trash"
    token = preview(item)
    if store.exists():
        raise RuntimeError("preview modified root")
    call("preview", "../private/a fixture", rc=2)
    call("preview", str(item), rc=2)
    call("preview", ".", rc=2)
    call("restore", "../../unsafe", rc=2)
    call("delete", item.name, rc=2)
    root.chmod(0o755)
    call("preview", item.name, rc=3)
    root.chmod(0o700)

    # Replace the name with another file containing the exact same bytes.
    old = root / "original"
    item.rename(old)
    item.write_bytes(data)
    call("move", item.name, token, rc=4)
    if item.read_bytes() != data or old.read_bytes() != data:
        raise RuntimeError("stale identity modified a file")
    token = preview(item)
    before = item.stat()
    item.write_bytes(data[::-1])
    os.utime(item, ns=(before.st_atime_ns, before.st_mtime_ns))
    call("move", item.name, token, rc=4)

    alias = root / "alias"
    alias.symlink_to(item)
    call("preview", alias.name, rc=3)
    alias.unlink()
    os.link(item, alias)
    call("preview", item.name, rc=3)
    alias.unlink()
    os.mkfifo(root / "pipe")
    call("preview", "pipe", rc=3)
    token = preview(item)
    store.symlink_to(parent)
    call("move", item.name, token, rc=3)
    store.unlink()
    if not item.is_file() or (parent / token).exists():
        raise RuntimeError("escaped root")
    lock = os.open(root, os.O_RDONLY | os.O_DIRECTORY)
    fcntl.flock(lock, fcntl.LOCK_EX)
    call("move", item.name, token, rc=7)
    os.close(lock)
    call("move", item.name, token)
    payload = store / token / item.name
    if item.exists() or payload.read_bytes() != data[::-1] or token not in call("list"):
        raise RuntimeError("trash did not preserve file")
    item.write_bytes(b"collision")
    call("restore", token, rc=5)
    if item.read_bytes() != b"collision" or payload.read_bytes() != data[::-1]:
        raise RuntimeError("restore replaced occupied name")
    item.rename(root / "conflict")
    call("restore", token)
    if item.stat().st_ino != before.st_ino or item.read_bytes() != data[::-1] or token in call("list"):
        raise RuntimeError("restore changed bytes or identity")
    call("move", item.name, token, rc=4)
    new_token = preview(item)
    call("move", item.name, new_token)
    payload = store / new_token / item.name
    payload.rename(root / "saved")
    payload.write_bytes(data[::-1])
    call("restore", new_token, rc=4)
    if item.exists() or not payload.exists() or not (root / "saved").exists():
        raise RuntimeError("swapped recovery item moved")
    print("PASS private root, stale ID, edits, links, FIFO, lock, trash, conflict, restore, replay, swap")
