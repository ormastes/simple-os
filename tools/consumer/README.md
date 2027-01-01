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
