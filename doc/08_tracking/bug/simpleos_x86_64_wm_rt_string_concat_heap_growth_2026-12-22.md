# x86_64 WM: rt_string_concat on the render path grows the bump heap by tens of MiB

Status: CLOSED (P3) — 2026-12-22: Migrated from `ormastes/simple` and added zero-alloc empty-operand identity fast paths in `arch/x86_64/boot/baremetal_stubs.c` (`rt_string_concat`).

## Resolution

- In `arch/x86_64/boot/baremetal_stubs.c`, `rt_string_concat` now returns the existing heap operand without calling `malloc` when `la == 0` or `lb == 0`.
- Static audit confirmed `DesktopShell.run_baremetal` performs no per-frame string concatenation; the heap marks observed during boot 24 occur during one-shot font setup before steady-state frames.

## Verification

- Host C test: `test/01_unit/os/arch/x86_64/rt_string_concat_fastpath_test.c` — PASS (`allocs=1` across 4 concats: 3 empty-operand identity cases allocate 0 times).
- Cross compile check: `clang-18 --target=x86_64-unknown-none-elf -ffreestanding -nostdlib -fno-pie -mno-red-zone -c arch/x86_64/boot/baremetal_stubs.c` — rc=0.
