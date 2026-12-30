# Find runtime functions that a kernel does not have before a new compiler calls them

**Date:** 2026-12-31. **State:** open.

Nothing compares the `rt_*` functions that a compiler can call with those that the boot
files of each kernel define, so `rt_array_clone` was missing on five of them until a
kernel was built. Add that comparison to `scripts/check`, or run
`test/01_unit/os/kernel/arch/core_runtime_32bit/run.shs` in CI for riscv32, x86_32 and arm32.

The CI job has to wait for 1.0.0-rc.92: rc.87, which CI uses, does not compile the riscv32
and arm32 test kernels and does not call `rt_array_clone`.
