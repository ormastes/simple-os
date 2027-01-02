"""Zenity 4 controls for an isolated 1024x768 X11 test display."""
from pathlib import Path
import subprocess


def xdo(*args):
    # GTK can destroy the previous dialog while xdotool enumerates XIDs.
    # Retry only this read-only search race, never a key or click.
    for attempt in range(3):
        result = subprocess.run(["xdotool", *args], timeout=6, text=True, capture_output=True)
        if result.returncode == 0:
            return result.stdout.strip()
        if args[0] != "search" or "BadWindow" not in result.stderr or attempt == 2:
            raise RuntimeError((args, result.stderr))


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
