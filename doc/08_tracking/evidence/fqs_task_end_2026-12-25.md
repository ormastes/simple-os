# What a program leaves behind when it ends, 2026-12-25

Host: aarch64 Linux. Tested commit: 3c61c7ea4b068896f4adc3e9630ca2e9d4d976e3. Interpreter of the Rust seed of ormastes/simple 25680dca932 (sha256
c0c02d58fbd3…).

| Spec | Result | Without the kernel change |
|---|---|---|
| `test/01_unit/os/kernel/scheduler/orphan_tasks_spec.spl` | 5/5 | the function did not exist |
| `test/01_unit/os/kernel/ipc/syscall_signal_right_spec.spl` | 5/5 | 4/5: the killed task kept its port |
| `test/01_unit/os/kernel/ipc/killed_task_capabilities_spec.spl` | 3/3 | not run here |
| `test/01_unit/os/kernel/arch/riscv64_ipc_destroy_port_spec.spl` | 3/3 | 2/3 |
| `test/01_unit/os/kernel/ipc/ipc_grants_spec.spl` | 24/24 | 23/25 of an earlier form |
| `test/01_unit/os/kernel/ipc/memory_grant_grantor_spec.spl` | 7/7 | not run here |
| `test/01_unit/os/kernel/ipc/memory_grant_exec_spec.spl` | 2/2 | not run here |
| `test/01_unit/os/kernel/scheduler/ended_task_grants_spec.spl` | 4/4 | 2/4 |
| `test/01_unit/os/kernel/ipc/syscall_mmap_spec.spl` | 18/18 | the new case fails |
| `test/01_unit/os/kernel/lifecycle/task_cleanup_kinds_spec.spl` | 6/6 | not run here |
| `test/02_integration/os/memory_swap_frame_clear_spec.spl` | 1/1 | 0/1: 90 instead of 0 |
| `test/01_unit/os/memory_swap_block_spec.spl` | 2/2 | 2/2 |
| `test/01_unit/os/kernel/lifecycle/task_exit_teardown_spec.spl` | 1/1 | not run here |
| `test/01_unit/os/kernel/scheduler/scheduler_spec.spl` | 71/71 | 71/71 |

x86_64 kernel built with the same seed and started in QEMU (TCG) by UEFI firmware:
`test/03_system/os/task_end/task_end.shs` PASS, 118 checks. An ended program whose starter ended first gives back all
20 frames, both when the starter is collected and when the next program starts.

arm64 kernel built with the self-hosted compiler (Stage 2) and started in QEMU by UEFI firmware:
`test/03_system/os/arm64_image_copy/arm64_image_copy.shs` PASS at 00d5c138, whose loaders are the same. With the old loader the same check finds 12280 bytes
of an earlier program in the memory of the new one.

Not run: a riscv64 kernel with the change to its call 0, a board, a memory grant or a swap in a booted kernel, more than one processor.
