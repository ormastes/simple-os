# Specs that no run had found, 2026-12-25

Host: aarch64 Linux. Tested commit: fc80ef339e2d9656bfe980ea5cbbe97c932f084a. Interpreter of the Rust seed of ormastes/simple
25680dca932 (sha256 c0c02d58fbd3…).

| Spec | Result | Before |
|---|---|---|
| `test/01_unit/os/kernel/fs/fat32_capsule_mount_owner_v1_spec.spl` | 5/5 | 4/5 |
| `test/01_unit/os/kernel/fs/block_backend_capsule_owner_v1_spec.spl` | 5/5 | 5/5 |
| `test/01_unit/os/kernel/scheduler/architecture_switch_completion_owner_v1_spec.spl` | 8/8 | 7/8 |
| `test/01_unit/os/kernel/scheduler/architecture_kernel_root_identity_owner_v1_spec.spl` | 4/4 | 4/4 |
| `test/01_unit/os/kernel/loader/x86_64_server_first_dispatch_spec.spl` | 5/5 | 4/5 |
| `test/01_unit/os/kernel/loader/x86_64_fs_server_launcher_spec.spl` | 3/3 | 2/3 |

Two causes together made the last two fail: the case had no simulated memory, and the kernel refused two tasks
with the same generation.

After the review, at 036042bb77cd2907aab99230ffa39cdc69c7788b: `test/01_unit/os/kernel/fs/fd_table_descriptor_owner_lifecycle_spec.spl` 4/4; before, one case
failed and the run did not end.

Not run: a kernel in QEMU with these changes, and the specs on an x86_64 machine.
