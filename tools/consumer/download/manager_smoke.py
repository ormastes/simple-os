"""Queue controls exercised against the native executable from smoke.py."""
import os
from pathlib import Path
import re
import subprocess
import time


def exercise(tool, root, cert, host, payload, digest, gui):
    settings = dict(cwd=root, env=dict(os.environ, SSL_CERT_FILE=str(cert)), text=True)

    def call(*args, lines=""):
        return subprocess.check_output([tool, *args], input=lines, timeout=20, **settings)

    url = host + "/binary"
    if gui:
        job = call("submit", url, "desktop.bin", digest).strip()

        def window(title):
            win = subprocess.check_output(["xdotool", "search", "--onlyvisible", "--sync",
                                           "--name", "^" + title + "$"], timeout=6, text=True).splitlines()[0]
            time.sleep(.3)
            return win

        def keys(win, *sequence):
            subprocess.run(["xdotool", "windowfocus", win, "key", *sequence], check=True)

        with subprocess.Popen([tool, "--gui"], **settings) as app:
            try:
                win = window("Download Manager")
                pid = subprocess.check_output(["xdotool", "getwindowpid", win], text=True).strip()
                args = Path("/proc", pid, "cmdline").read_bytes().split(b"\0")
                assert job.encode() in args and b"queued" in args and url.encode() not in args
                keys(win, "Home", "Return")
                actions = window("Download actions")
                keys(actions, "Home", "Down", "Return")
                win = window("Download Manager")
                assert call("status", job).strip() == "paused"
                keys(win, "Escape")
                assert app.wait(timeout=5) == 0
            finally:
                if app.poll() is None:
                    app.terminate()
        print("PASS GUI queue selection and pause")
        return
    view = call("--tui", lines=f"Add\n{url}\nfirst.bin\n{digest}\nq\n")
    assert url not in view and "first.bin" in view, view
    job = re.search(r"([0-9a-f]{32})  queued", view)[1]
    other = call("submit", url, "second.bin", digest).strip()
    third = call("submit", url, "third.bin", digest).strip()
    view = call("--tui", lines=f"pause {job}\ncancel {third}\nq\n")
    assert "paused" in view and "cancelled" in view
    assert call("drain").strip() == other + " exit 0"
    assert (root / "second.bin").read_bytes() == payload
    assert not (root / "first.bin").exists() and not (root / "third.bin").exists()
    call("--tui", lines=f"resume {job}\nrun {job}\nq\n")
    assert (root / "first.bin").read_bytes() == payload
    assert call("list").count("published") == 2
    assert not call("drain")
    print("PASS TUI add, pause, cancel, drain, resume, publish and replay")
