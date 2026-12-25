# Opened files keep their access mode, 2026-12-25

Commit tested: 6d71761a14d4e7f17702036d215348ba0b3b706d. Host: arm64 Linux.
Specs: Rust seed interpreter (from ormastes/simple 25680dca932), in the folder that
`scripts/test/test_layout.shs` makes. Kernels: compiled by the same seed.

| What | Result |
|---|---|
| `kernel/ipc/syscall_file_open_flag_honesty` spec | 10 of 10 |
| `kernel/abi/arm64_file_boundary_contract` spec | 4 of 4 |
| `kernel/fs/fat32_fd_table` spec | 15 of 15 |
| `kernel/ipc/shared_dataset`, `process_queue`, `syscall_sosix_share` specs | 7 of 7, 9 of 9, 10 of 10 |
| `kernel/ipc/syscall_mmap`, `execve`, `kernel/memory/vmm_munmap` specs | 17 of 17, 8 of 8, 6 of 6 |
| `kernel/fs/arm64_open_truncate` spec: C boot file in a small arm64 kernel, UEFI in QEMU | 1 of 1 |
| `kernel/loader/program_bounds` spec: arm64 loader, old bytes after a segment | 1 of 1; red before the change |
| `kernel/memory/arm64_big_program` spec: 6 checks, 2 boots through UEFI in QEMU | 1 of 1 |
| `test/03_system/os/working_directory/working_directory.shs`: x86_64 kernel and user program, UEFI in QEMU | 12 of 12 answers |
| `test/03_system/os/oom_stop/boot_file_limit.shs`: x86_64 kernel, UEFI in QEMU | 83 of 83 answers |

Not run: a physical board, and a whole arm64 Simple kernel with a user program for these calls.
