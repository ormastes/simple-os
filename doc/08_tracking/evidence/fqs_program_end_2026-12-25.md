# End of a job, shared segment pages, memory check of grants, 2026-12-25

Host: aarch64 Linux. Tested commit: d5f58f4962f5d78718c1e4562d89fe031da27d8d; its kernel sources are those of
f9f2a02d6e8939ed2199bf8f091e83aa762c35d0. Interpreter of the Rust seed of ormastes/simple 25680dca932 (sha256
c0c02d58fbd3…).

| Spec | Result | Without the kernel change |
|---|---|---|
| `test/01_unit/os/kernel/scheduler/job_end_descriptors_spec.spl` | 3/3 | 2/3 |
| `test/01_unit/os/services/container/container_runtime_spec.spl` | 5/5 | 5/5 |
| `test/01_unit/os/kernel/loader/segment_mapper_spec.spl` | 14/14 | 12/14, with only the constant of the range check repaired |
| `test/01_unit/os/kernel/loader/root_service_catalog_spec.spl` | 8/8 | 8/8 |
| `test/01_unit/os/kernel/ipc/ipc_grants_spec.spl` | 23/23 | 21/23 |
| `test/01_unit/os/kernel/scheduler/ended_task_grants_spec.spl` | 3/3 | 3/3 |

x86_64 kernels built with the same seed and started in QEMU by UEFI, at f9f2a02d:
`test/03_system/os/desktop_slices/desktop_slices.shs` PASS, 35 cases;
`test/03_system/os/working_directory/working_directory.shs` PASS, 8 answers.

Programs linked with `simpleos_user.ld` and `simpleos_user_a64.ld` that have thread-local data do have two segments
in one page; checked in their program headers.

Not run: a program with such a page in a booted kernel, the end of a job in a booted kernel, the count of free
frames after a refused signed launch on x86_64, and a machine with more than 4 GiB.
