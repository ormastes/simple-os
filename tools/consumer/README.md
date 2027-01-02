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
20 rows. Each page shows up to 15 processes. The view waits one second
between samples or refreshes on input. Type a key and press Enter.

| Key | Action |
| --- | --- |
| c / m | Sort by lifetime CPU percentage or resident memory and return to page one |
| n / p | Next or previous page. Advancing past the end wraps to page one |
| q | Quit |

Use `./consumer snapshot --ndjson` for one JSON object per process with
integer pid, ppid, uid, elapsed_s and rss_kib fields. Check exit status
before accepting the snapshot. PIDs can be reused, so these records are
for observation only. Run `python3 tools/consumer/test_monitor.py ./consumer`
with pexpect to exercise the terminal and NDJSON routes.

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
session. The table shows up to 200 local processes. Select CPU or Memory
to reorder, Refresh for a new sample, or Storage to inspect a directory.
A relative path is resolved from the launch directory. The summary uses
the same bounded metadata scan as the CLI and waits for it to finish.
The session is read-only. No process command lines are displayed.

With Xvfb, xdotool and dbus-run-session installed, run the graphical check
from the package root in a test account.

```sh
xvfb-run -a -s '-screen 0 1024x768x24' dbus-run-session -- sh tools/consumer/test_gui.sh ./consumer
```
