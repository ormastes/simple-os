"""Run with Zenity 4 on an isolated Xvfb display, default scale and no WM."""
from pathlib import Path
import subprocess
import sys
import tempfile

tool = Path(sys.argv[1]).resolve()


def xdo(*args):
    return subprocess.check_output(["xdotool", *args], timeout=6, text=True).strip()


def window(title):
    return xdo("search", "--onlyvisible", "--sync", "--name", f"^{title}$").splitlines()[0]


def click(title, x):
    win = window(title)
    geometry = dict(row.split("=", 1) for row in xdo("getwindowgeometry", "--shell", win).splitlines())
    y = int(geometry["HEIGHT"]) - 51
    xdo("mousemove", "--window", win, str(x), str(y), "click", "1")


def dismiss(title):
    xdo("windowfocus", window(title), "key", "Escape")


def check_text(title, text):
    pid = xdo("getwindowpid", window(title))
    if text.encode() not in Path(f"/proc/{pid}/cmdline").read_bytes():
        raise RuntimeError((title, text))


with tempfile.TemporaryDirectory() as folder:
    cwd = Path(folder)
    root = cwd / "selected"
    root.mkdir(mode=0o700)
    file = root / "A fixture"
    data = bytes(range(256))
    file.write_bytes(data)
    outside = cwd / file.name
    outside.write_bytes(b"outside")
    app = subprocess.Popen([tool, "--gui"], cwd=cwd)
    try:
        click("Simple System Monitor", 625)
        xdo("windowfocus", window("Scan storage"), "key", "ctrl+a")
        xdo("type", "selected")
        xdo("key", "Return")
        click("Storage summary", 220)
        click("Files", 325)
        check_text("Review file", str(root))
        check_text("Review file", "Move to trash")
        xdo("windowfocus", window("Review file"), "key", "Return")
        window("Files")
        if not file.exists() or (root / ".simple-trash").exists():
            raise RuntimeError("default action did not cancel")
        click("Files", 325)
        window("Review file")
        file.rename(cwd / "kept")
        file.write_bytes(data)
        click("Review file", 540)
        check_text("Files unavailable", "changed after preview")
        dismiss("Files unavailable")
        window("Files")
        identity = file.stat().st_ino
        click("Files", 325)
        click("Review file", 540)
        check_text("Recovery", "Moved to Recovery")
        if file.exists():
            raise RuntimeError("file still present")
        click("Recovery", 325)
        check_text("Review file", "Restore file")
        file.write_bytes(b"collision")
        click("Review file", 540)
        check_text("Files unavailable", "Nothing was overwritten")
        dismiss("Files unavailable")
        window("Recovery")
        if file.read_bytes() != b"collision":
            raise RuntimeError("occupied name overwritten")
        file.rename(cwd / "collision")
        click("Recovery", 325)
        click("Review file", 540)
        check_text("Files", "Restored to the original directory")
        if file.stat().st_ino != identity or file.read_bytes() != data or outside.read_bytes() != b"outside":
            raise RuntimeError("identity, contents or root changed")
        dismiss("Files")
        dismiss("Simple System Monitor")
        if app.wait(timeout=5):
            raise RuntimeError("monitor exit")
    finally:
        if app.poll() is None:
            app.terminate()
            app.wait(timeout=5)
    print("PASS monitor, chosen directory, preview, cancel, stale swap, trash, conflict and restore")
