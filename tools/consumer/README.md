# Consumer tools for hosted Linux

Install with `spm install simple-os --source --install-dir="$HOME/packages"`.
Use a self-hosted Simple compiler on PATH and set SIMPLE_PROJECT_ROOT to
the absolute path of a Simple release/1.0.0 checkout containing src/runtime.
From $HOME/packages/simple-os run the following commands.

```sh
sh tools/consumer/build.sh
sh tools/consumer/smoke.sh ./consumer
./consumer snapshot
./consumer volumes
./consumer usage "$HOME"
./consumer logical "$HOME"
./consumer verify FILE EXPECTED_LOWERCASE_SHA256
```

The snapshot orders processes by resident KiB. Elapsed time is in seconds
and CPU is the lifetime average from procps. GNU coreutils supplies volume
bytes and one level of directory totals. Traversal stays on one filesystem,
counts hard links once and skips symlink targets. Logical bytes include holes.
Allocated bytes do not predict reclaimable space. Use trusted local roots.
Output is human-readable and buffered. A scan may take time and visit every
entry. No files or processes are modified.

Verification compares file bytes against a separately obtained digest.
It cannot identify a publisher. Exit codes for verification are 0 for match,
1 for mismatch, 2 for usage and 3 for a read failure. Other tools propagate
provider failure codes. This hosted build does not target a SimpleOS guest.

## Interactive monitoring

Use `./consumer watch` in an ANSI terminal with at least 80 columns and
20 rows. Each page shows up to 15 processes. Sampling targets 1 Hz including
collection and redraw. Keyboard input also requests a refresh. Type a key and press Enter.

| Key | Action |
| --- | --- |
| c / m | Sort by lifetime CPU percentage or resident memory and return to page one |
| n / p | Next or previous page. Advancing past the end wraps to page one |
| f / l | First or last page |
| q | Quit |

Use `./consumer snapshot --ndjson` for one JSON object per process with
integer pid, ppid, uid, elapsed_s and rss_kib fields. Check exit status
before accepting the snapshot. PIDs can be reused, so these records are
for observation only. Run `python3 tools/consumer/test_monitor.py ./consumer`
with pexpect to exercise the terminal and NDJSON routes.

### Replay and refresh timing

`./consumer watch --replay PATH` reads a trusted local process sample
from a file or FIFO instead of running ps. The header labels replay.
Supply one space-separated row per process in this order.

```text
PID PPID UID ELAPSED_SECONDS RSS_KIB CPU_PERCENT COMMAND
```

Omit the column header. Supply numeric fields with a decimal point for
fractional CPU. A FIFO producer must open, write and close for each frame.
Watch waits for that frame before accepting keys. Use Ctrl-C to interrupt
a blocked producer. Keep samples bounded since the collector buffers each
frame. The replay adapter uses system sort with the C locale and redirects
the input once to support sort implementations that reopen file arguments.

Run `python3 tools/consumer/test_monitor_10k.py ./consumer` with pexpect.
It writes 21 changing samples of 10,000 rows. The largest RSS is last in
the unsorted input and its PID changes each frame. The test checks that
PID and the row count, then computes the nearest-rank p95 from the start
of each FIFO write through arrival of the terminal footer. It includes
sorting, page projection and PTY output. The targets are at most 250 ms
and 0.95–1.05 samples per second without keyboard input.

On Linux x86-64 7.0.0-56-generic, Ryzen AI Max+ PRO 495, uutils sort
0.10.0, rc.85 and Simple runtime 69a8847290c0c4dccd97c0367067a2ec9939378a,
the run measured 0.999 Hz, p50 9.63 ms, p95 12.34 ms and maximum 13.19 ms.
This synthetic result excludes live OS enumeration and physical display
latency. The separate live PTY test covered NDJSON, sorting and page keys.

## Bounded storage inspection

Build with a C compiler and Linux openat2 headers. Keep the resulting
`consumer.scan` Linux filesystem adapter beside the Simple executable.
Run `./consumer scan ROOT` or `./consumer scan ROOT --ndjson`. Interrupt
with Ctrl-C. The inspector reads regular-file metadata only and highlights
the largest file by allocated bytes. Paths are relative to ROOT and
percent-encoded bytewise. An empty path means there were no regular files.

Use a stable tree. The scan rejects symlinks in ROOT and skips child links,
nested mounts and special files. It counts multiple links to an inode once.
Directory metadata is excluded from both totals, unlike du. Concurrent
renames, writes or link changes can affect observations. Never treat these
totals as a deletion preview or guaranteed recoverable space.

The descriptor-relative walk allows one million entries, 64 directory levels
below ROOT and 4095 bytes per relative path. The inode table uses a fixed
16 MiB address range and at most 256 probes per key. No partial summary is
emitted on a read error (exit 3), limit or overflow (4), or unavailable
openat2 syscall (5). NDJSON mode reports failure through status alone.

Run `python3 tools/consumer/test_scan.py ./consumer`. Add `--million`
to exercise cancellation and the entry limit on a temporary filesystem
with sufficient free space and hard-link support.

## Desktop monitor

Run `./consumer --gui` on Linux with Zenity 4 and an active graphical
session. The table shows 200 local processes per page. Use Next and
Previous to navigate, CPU or Memory to reorder from page one, Refresh for
a new sample or Storage to inspect a directory. The caption shows the
total process count, page number, page count and active sort. Each action
takes a new snapshot. As processes change, rows can move between pages.
A relative path is resolved from the launch directory. The summary uses
the same bounded metadata scan as the CLI and waits for it to finish.
The session is read-only. No process command lines are displayed.

With Xvfb, xdotool and dbus-run-session installed, run the graphical check
from the package root in a test account.

```sh
xvfb-run -a -s '-screen 0 1024x768x24' dbus-run-session -- sh tools/consumer/test_gui.sh ./consumer
```

### Files and recovery

Build the [private recovery tool](trash/README.md) with
`sh tools/consumer/trash/build.sh ./consumer-trash` alongside the monitor.
Keep consumer, consumer.scan, consumer-trash and consumer-trash.files
together. Select Storage, enter a private directory and choose Files on
the summary. Review a file before moving it to Recovery. Review it again
there to restore it. The dialog defaults to cancellation. Closing Files
returns to the process table.

The scan covers descendants. Files shows only eligible immediate regular
files under a directory you own with mode 0700. Recovery moves files inside
that directory, so it does not reclaim disk space. No permanent deletion
action is available.
