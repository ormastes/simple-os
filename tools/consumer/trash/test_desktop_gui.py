"""Exercise explicit desktop consent on a dedicated Xvfb display with temporary HOME."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

from gui_controls import check_text, click, dismiss, window, xdo


def start(tool, cwd, env):
    return subprocess.Popen(["dbus-run-session", "--", tool, "--gui", "selected"], cwd=cwd, env=env)


def default_cancel(title):
    xdo("windowfocus", window(title), "key", "Return")


def exercise(home):
    tool = Path(sys.argv[1]).resolve()
    root = home / "selected"
    root.mkdir(mode=0o700)
    file = root / "example bytes"
    data = bytes(range(256))
    file.write_bytes(data)
    inode = file.stat().st_ino
    env = {"HOME": str(home), "PATH": os.environ["PATH"], "LANG": "C.UTF-8",
           "DISPLAY": os.environ["DISPLAY"], "GDK_BACKEND": "x11",
           "GSK_RENDERER": "cairo", "GTK_A11Y": "none"}
    for key in ("XAUTHORITY", "LD_LIBRARY_PATH"):
        if key in os.environ:
            env[key] = os.environ[key]
    for key in ("DATA_HOME", "RUNTIME_DIR", "CONFIG_HOME", "CACHE_HOME"):
        path = home / key.split("_")[0].lower()
        path.mkdir(mode=0o700)
        env["XDG_" + key] = str(path)
    payload = home / "data" / "Trash" / "files" / file.name
    app = start(tool, home, env)
    try:
        check_text("Files", "Private Recovery")
        click("Files", 420)
        check_text("Allow Desktop Trash", "permanently remove")
        default_cancel("Allow Desktop Trash")
        check_text("Files", "Private Recovery")
        if not file.exists() or payload.exists():
            raise RuntimeError("consent denial mutated a file")
        click("Files", 420)
        click("Allow Desktop Trash", 520)
        check_text("Desktop files", "Desktop cleanup policies apply")
        click("Desktop files", 260)
        check_text("Review file", "Move to Desktop Trash")
        default_cancel("Review file")
        window("Desktop files")
        if not file.exists() or payload.exists():
            raise RuntimeError("review cancel mutated a file")
        click("Desktop files", 260)
        click("Review file", 540)
        check_text("Desktop Trash", "Moved to Desktop Trash")
        if file.exists() or payload.read_bytes() != data or (root / ".simple-trash").exists():
            raise RuntimeError("wrong recovery store")
        click("Desktop Trash", 260)
        check_text("Review file", "Restore from Desktop Trash")
        file.write_bytes(b"occupied")
        click("Review file", 540)
        check_text("Files unavailable", "Nothing was overwritten")
        dismiss("Files unavailable")
        window("Desktop Trash")
        if file.read_bytes() != b"occupied":
            raise RuntimeError("overwrote destination")
        file.rename(home / "collision")
        click("Desktop Trash", 260)
        click("Review file", 540)
        check_text("Desktop files", "Restored to the original directory")
        if file.stat().st_ino != inode or file.read_bytes() != data or payload.exists():
            raise RuntimeError("wrong restored identity or bytes")
        click("Desktop files", 420)
        check_text("Files", "Private Recovery")
        click("Files", 420)
        dismiss("Allow Desktop Trash")
        dismiss("Files")
        if app.wait(timeout=8):
            raise RuntimeError("unexpected exit")
    finally:
        if app.poll() is None:
            app.terminate()
            app.wait(timeout=5)
    app = start(tool, home, dict(env, GIO_USE_VFS="local"))
    click("Files", 420)
    click("Allow Desktop Trash", 520)
    check_text("Files unavailable", "Desktop Trash unavailable")
    dismiss("Files unavailable")
    if app.wait(timeout=8) != 9 or not file.exists() or (root / ".simple-trash").exists():
        raise RuntimeError("unsupported provider fallback")
    print("PASS default private, consent, cancel, desktop move, conflict, restore, mode switch and denial")


with tempfile.TemporaryDirectory() as folder:
    exercise(Path(folder).resolve())
