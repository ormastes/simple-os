"""Linux storage adapter checks. --million creates one million directory entries."""
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import time
from urllib.parse import unquote_to_bytes


def scan(root, expected=0):
    result = subprocess.run([sys.argv[1], "scan", root, "--ndjson"],
                            capture_output=True, check=False)
    assert result.returncode == expected, result
    if expected:
        assert not result.stdout
        return
    return json.loads(result.stdout)


def fixtures(root):
    assert scan(root)["largest_path_pct"] == ""
    data = root / "data"
    data.mkdir()
    sparse = data / "hole"
    with sparse.open("wb") as stream:
        stream.truncate(1 << 30)
    os.link(sparse, root / "alias")
    file = data / "x %\n\x1b[2J"
    file.write_bytes(b"x" * 65536)
    (root / "outside").symlink_to("/")
    os.mkfifo(root / "pipe")
    row = scan(root)
    assert row["entries"] == 6 and row["files"] == 2
    assert row["duplicate_links"] == 1 and row["skipped"] == 2
    assert row["logical_bytes"] == (1 << 30) + 65536
    assert row["allocated_bytes"] == (file.stat().st_blocks + sparse.stat().st_blocks) * 512
    assert row["largest_allocated_bytes"] == file.stat().st_blocks * 512
    assert unquote_to_bytes(row["largest_path_pct"]) == os.fsencode(file.relative_to(root))
    scan(root / "outside", 3)
    scan(root / "missing", 3)
    deep = root.joinpath(*(["child"] * 65))
    deep.mkdir(parents=True)
    scan(root, 4)


def million(root):
    # 100 directories each with 9999 entries, using few distinct inodes.
    for n in range(100):
        folder = root / str(n)
        folder.mkdir()
        source = folder / "source"
        source.write_bytes(b"a")
        for i in range(9998):
            os.link(source, folder / str(i))
    proc = subprocess.Popen([sys.argv[1], "scan", root], start_new_session=True,
                            stdout=subprocess.PIPE)
    time.sleep(0.1)
    os.killpg(proc.pid, signal.SIGINT)
    output, _ = proc.communicate(timeout=3)
    assert proc.returncode != 0 and not output
    start = time.monotonic()
    row = scan(root)
    print("scan seconds", time.monotonic() - start, row)
    assert row["entries"] == 1000000 and row["files"] == 100
    assert row["duplicate_links"] == 999800 and row["logical_bytes"] == 100
    (root / "extra").touch()
    scan(root, 4)


with tempfile.TemporaryDirectory() as directory:
    if "--million" in sys.argv:
        million(Path(directory))
    else:
        fixtures(Path(directory))
