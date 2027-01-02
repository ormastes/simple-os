"""Exercise the installed Linux CLI. Run with Python 3 and pexpect."""
import json
import os
import subprocess
import sys

import pexpect


def check(tool):
    rows = subprocess.check_output([tool, "snapshot", "--ndjson"], text=True)
    records = [json.loads(row) for row in rows.splitlines()]
    own = next(record for record in records if record["pid"] == os.getpid())
    assert own["uid"] == os.getuid() and own["ppid"] == os.getppid()
    assert own["rss_kib"] > 0 and own["elapsed_s"] >= 0
    assert subprocess.run([tool, "watch"], capture_output=True).returncode == 2

    with pexpect.spawn(tool, ["watch"], encoding="utf-8", timeout=5) as monitor:
        monitor.expect_exact("sort -rss   page 1")
        monitor.expect_exact("sort -rss   page 1")  # automatic refresh
        monitor.sendline("c")
        monitor.expect_exact("sort -pcpu   page 1")
        if len(records) > 15:
            monitor.sendline("n")
            monitor.expect_exact("sort -pcpu   page 2")
            monitor.sendline("p")
            monitor.expect_exact("sort -pcpu   page 1")
            monitor.sendline("l")
            monitor.expect(r"sort -pcpu   page ([0-9]+)")
            assert int(monitor.match.group(1)) >= 2
            monitor.sendline("f")
            monitor.expect_exact("sort -pcpu   page 1")
        monitor.sendline("m")
        monitor.expect_exact("sort -rss   page 1")
        monitor.sendline("q")
        monitor.expect(pexpect.EOF)
    assert monitor.exitstatus == 0


if __name__ == "__main__":
    check(sys.argv[1])
