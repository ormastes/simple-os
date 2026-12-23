# Two hosted kernel specs read guest memory and crash the test process

Status: open.

| Spec | Address read | Result |
|------|--------------|--------|
| `test/01_unit/os/kernel/ipc/syscall_spec.spl` | 0x12000000 | signal 11 in the first example |
| `test/01_unit/os/kernel/memory/vmm_copyin_spec.spl` | 0x120000 | signal 11 |

Both run on the host without `mmio_reset_for_test()`, so `mmio_read64` reads the
real address (`rt_volatile_read_u64`). No example gives a result. The runner
prints `Results: 0 total, 0 passed, 0 failed` with `reason=child-died-by-signal`
and ends with code 5, so a script that looks only for "0 failed" counts them as
passed.

Tried for `syscall_spec`: a `before_each` with `mmio_reset_for_test()`,
`pmm_init_identity_range(0x4000000, 0x100000, 0x200000)` and
`vmm_init_sparse_for_test(pmm_get_manager(), 0)`. The crash is gone. What is left:

- The first example maps user pages at 0x12000000 in the kernel's root. The
  kernel now refuses that (`x86_kernel_root_map_refused`), so the addresses of
  the spec are out of date.
- "launches built-in service binaries through spawn_binary" stops with "cannot
  cast str to u64" at line 232.
- The file does not finish in the 900 s of the runner. Five examples for fork,
  wait and kill alone do not finish in 560 s. Cause not known.

Until this is fixed, the fork, wait, exec and spawn system calls have no working
hosted test in this file.
