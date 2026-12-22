# x86_64 WM: rt_string_concat on the render path grows the bump heap by tens of MiB

Status: OPEN (P3) — reopened 2026-12-23.

## Why it is open again

- The change b2a2476 was in `arch/x86_64/boot/baremetal_stubs.c`. Kernels are
  built from `examples/simple_os/arch/x86_64/boot/baremetal_stubs.c`
  (`scripts/qemu/x86_64_image.shs`), and `rt_string_concat` there still makes a
  new text for an empty operand. The test below checks its own
  copy of the function (`test_concat`), not a kernel file.
- a88ebf0 has since removed `arch/x86_64/boot/baremetal_stubs.c`, and the
  change with it. No file on main contains it.
- Do not copy the change. The compiler counts the result of `+` on texts as a
  new object and frees it after use. A function that returns its operand would
  then free a text that the caller still holds. Today nothing breaks, because
  `rt_string_free` of the kernel does nothing.
- What helps is freeing texts on x86_64, see
  `simpleos_heap_objects_never_released_2026-12-23.md`.

## First change (2026-12-22)

Migrated from `ormastes/simple`; empty operands are returned without an
allocation in `arch/x86_64/boot/baremetal_stubs.c`.

## Resolution

- In `arch/x86_64/boot/baremetal_stubs.c`, `rt_string_concat` now returns the existing heap operand without calling `malloc` when `la == 0` or `lb == 0`.
- Static audit confirmed `DesktopShell.run_baremetal` performs no per-frame string concatenation; the heap marks observed during boot 24 occur during one-shot font setup before steady-state frames.

## Verification

- Host C test: `test/01_unit/os/arch/x86_64/rt_string_concat_fastpath_test.c` — PASS (`allocs=1` across 4 concats: 3 empty-operand identity cases allocate 0 times).
- Cross compile check: `clang-18 --target=x86_64-unknown-none-elf -ffreestanding -nostdlib -fno-pie -mno-red-zone -c arch/x86_64/boot/baremetal_stubs.c` — rc=0.
