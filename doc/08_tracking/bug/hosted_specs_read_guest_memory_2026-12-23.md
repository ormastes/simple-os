# Hosted kernel specs read program addresses on the host

Status: verification pending. Fixed 2026-12-23.

- `syscall_spec.spl` and `vmm_copyin_spec.spl` died with a signal and reported `0 total`. `syscall_process.spl` read program memory with `rt_copy_user_byte`, which on the host reads an unmapped address.
- The simulated memory in `kernel/boot/mmio.spl` was twelve module-level hash arrays that every kernel carried, one set per access width: a 64-bit read did not see bytes written one at a time.
- Fix: one table for all widths, allocated by the first `mmio_reset_for_test()`. The system call code reaches it through `caller_copyin_bytes` (#158).
- `poll`, `waitpid`, the task list and task info check the range and then use the program's own address, which is right with the program's page table loaded. Simulated memory has no MMU, so their examples look at that address.
- `fd_table_init` no longer clears 65,536 context slots one at a time; a test covers that no old context is left.
- `syscall_spec.spl` took 440 s against a limit of 500 s, so its 47 examples are now in four files: `syscall_spec`, `syscall_spawn_spec`, `syscall_wait_spec` and `syscall_exec_spec` (164 s at most). The slow part is the descriptor table copy on a task switch.
- Tests: those four, `vmm_copyin_spec.spl` and `mmio_simulated_memory_spec.spl`.
- Specs that used to time out now finish and show failures of their own, not examined yet: `syscall_fd_spec` (dies with a signal), `scheduler_spec` 64/69, `execve_spec` 7/8 (used to time out), `fd_table_spec` 19/20 (expects the port where the function returns the slot), `virtio_split_ring_spec` 9/10, `socket_port_provenance_spec` 6/7, `socket_endpoint_provenance_spec` 5/6, `arm64_file_boundary_contract_spec` 2/4.
