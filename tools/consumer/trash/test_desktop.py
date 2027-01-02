"""Only operate under a fresh HOME, XDG data directory and D-Bus session."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile


def exercise(tool, home):
    data = home / "data"
    root = home / "fixture"
    if (not (home / "test-only").is_file() or Path.home() != home or
            os.environ["XDG_DATA_HOME"] != str(data) or not os.environ.get("DBUS_SESSION_BUS_ADDRESS")):
        raise RuntimeError("isolation unavailable")
    root.mkdir(mode=0o700)
    item = root / "example bytes"
    payload = bytes(range(256))
    item.write_bytes(payload)

    def run(*args, rc=0, directory=root, env=None):
        result = subprocess.run([tool, *args], cwd=directory, env=env,
                                timeout=10, text=True, capture_output=True)
        if result.returncode != rc:
            raise RuntimeError((args, result.returncode, result.stdout, result.stderr))
        return result.stdout

    def preview():
        token = run("desktop-preview", item.name).splitlines()[1].split()[0]
        if not re.fullmatch("[0-9a-f]{64}", token):
            raise RuntimeError("invalid preview")
        return token

    store = data / "Trash"
    store.symlink_to(root)
    run("desktop-preview", item.name, rc=9)
    store.unlink()
    run("desktop-preview", item.name, rc=9, env=dict(os.environ, GIO_USE_VFS="local"))
    private = run("preview", item.name).splitlines()[1].split()[0]
    run("desktop-move", item.name, private, rc=4)
    token = preview()
    item.rename(home / "kept")
    item.write_bytes(payload)
    run("desktop-move", item.name, token, rc=4)
    identity = item.stat().st_ino
    token = preview()
    result = run("desktop-move", item.name, token).split()
    recovery = result[1]
    if result[0] != "Trashed" or not re.fullmatch("[0-9a-f]{64}", recovery):
        raise RuntimeError("invalid receipt")
    if item.exists() or recovery not in run("desktop-list") or (root / ".simple-trash").exists():
        raise RuntimeError("wrong store")
    peer = subprocess.check_output(["/usr/bin/gio", "trash", "--list"], text=True)
    if str(item) not in peer or str(item) not in (store / "info" / (item.name + ".trashinfo")).read_text().replace("%20", " "):
        raise RuntimeError("desktop did not record the original path")
    elsewhere = home / "elsewhere"
    elsewhere.mkdir(mode=0o700)
    if recovery in run("desktop-list", directory=elsewhere):
        raise RuntimeError("cross-directory disclosure")
    run("desktop-restore", recovery, rc=4, directory=elsewhere)
    item.write_bytes(b"occupied")
    run("desktop-restore", recovery, rc=5)
    if item.read_bytes() != b"occupied":
        raise RuntimeError("occupied name replaced")
    item.rename(root / "occupied")
    run("desktop-restore", recovery)
    if item.stat().st_ino != identity or item.read_bytes() != payload:
        raise RuntimeError("restored object changed")
    run("desktop-restore", recovery, rc=4)
    print("PASS isolated desktop Trash, symlink and provider denial, swapped ID, conflict, restore, replay")


if __name__ == "__main__":
    tool = Path(sys.argv[1]).resolve()
    if len(sys.argv) == 3:
        exercise(tool, Path(sys.argv[2]))
    else:
        with tempfile.TemporaryDirectory() as folder:
            home = Path(folder).resolve()
            (home / "test-only").touch()
            env = {"HOME": str(home), "PATH": "/usr/bin:/bin", "LANG": "C.UTF-8"}
            for key in ["DATA_HOME", "RUNTIME_DIR", "CONFIG_HOME", "CACHE_HOME"]:
                path = home / key.split("_")[0].lower()
                path.mkdir(mode=0o700)
                env["XDG_" + key] = str(path)
            subprocess.run(["dbus-run-session", "--", sys.executable,
                            Path(__file__).resolve(), tool, home], env=env, check=True, timeout=40)
