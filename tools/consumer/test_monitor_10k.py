"""Feed the installed watch command 10,000 changing records per PTY frame."""
import math
import os
from pathlib import Path
import signal
import statistics
import sys
import tempfile
import time

import pexpect


def feed(channel, view, frame):
    # Largest resident set comes last in the unsorted stream. Each sample
    # changes the top PID, so a stale or truncated table cannot pass.
    rows = "".join(f"{index:7d}       1  1000 {frame:7d} {index:7d}  0.1 worker\n"
                   for index in range(1, 10000))
    top = 90000 + frame
    rows += f"{top:7d}       1  1000 {frame:7d}   50000  0.0 leader\n"
    payload = rows.encode("ascii")
    with open(channel, "wb", buffering=0) as stream:
        # Writer and reader rendezvous here. Include the entire pipe write,
        # numeric ordering and rendering through receipt of the PTY footer.
        started = time.monotonic_ns()
        if stream.write(payload) != len(payload):
            raise RuntimeError("short write")
    view.expect_exact("q quit + Enter")
    end = time.monotonic_ns()
    if "Replay   10000 processes   sort -rss   page 1" not in view.before:
        raise RuntimeError(view.before[:200])
    if f"{top:7d} " not in view.before or "leader" not in view.before:
        raise RuntimeError("stale or incomplete page")
    return started, (end - started) / 1e6


with tempfile.TemporaryDirectory() as folder:
    channel = Path(folder) / "rows"
    os.mkfifo(channel)
    signal.alarm(45)
    with pexpect.spawn(sys.argv[1], ["watch", "--replay", str(channel)],
                       dimensions=(24, 100), encoding="utf-8", timeout=3) as view:
        measurements = [feed(channel, view, n) for n in range(21)]
        view.sendline("q")
        view.expect(pexpect.EOF)
    signal.alarm(0)
    if view.exitstatus != 0:
        raise RuntimeError(view.exitstatus)
    starts, times = zip(*measurements)
    p95 = sorted(times)[math.ceil(0.95 * len(times)) - 1]
    hz = (len(times) - 1) * 1e9 / (starts[-1] - starts[0])
    print(f"records=10000 samples={len(times)} rate_hz={hz:.3f} "
          f"p50_ms={statistics.median(times):.2f} p95_ms={p95:.2f} max_ms={max(times):.2f}")
    if p95 > 250 or not 0.95 <= hz <= 1.05:
        raise RuntimeError("refresh target missed")
