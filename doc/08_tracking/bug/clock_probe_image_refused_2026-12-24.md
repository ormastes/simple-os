# test/03_system/os/clock/clock.shs builds no image

Status: OPEN (P2), 2026-12-24.

`scripts/qemu/x86_64_image.shs build` ends with "no system call entry in the disassembly" for `clock_probe_entry.spl`: since fde0926e it wants `sysretq` in every kernel, and this small one (50 KB) links none. So the clock test checks nothing. Seen on the tree of the kernel network client; main has the same entry and the same check.

A way out: the check is there to notice an empty disassembly; ask for `iretq` or for any code instead, or let the entry link the system call entry.
