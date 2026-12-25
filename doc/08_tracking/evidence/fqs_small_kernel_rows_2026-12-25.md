# Unknown signals, open files and the pages of ended programs, 2026-12-25

Host: aarch64 Linux. Tested commit: 2a7fe09b80e2692aa678b2b2005412a75c577736. Interpreter of the Rust seed of ormastes/simple 25680dca932 (sha256 c0c02d58fbd3…).

| Spec | Result | Without the change |
|---|---|---|
| `test/01_unit/os/kernel/fs/fd_stdio_always_spec.spl` | 3/3 | 1/3: one program opens 253 files |
| `test/01_unit/os/posix/fd_table_spec.spl` | 20/20 | not run here |
| `test/01_unit/os/posix/signal_compat_spec.spl` | 10/10 | 8/10: the unknown signal is sent, here and in the older case for `signal_deliver` |
| `test/01_unit/os/kernel/ipc/syscall_signal_right_spec.spl` | 6/6 | 5/6: -1 instead of -3 |
| `test/01_unit/os/kernel/ipc/syscall_file_open_flag_honesty_spec.spl` | 10/10 | 9/10: the refused open leaves an empty file |
| `test/01_unit/os/kernel/memory/fork_tables_stay_spec.spl` | 4/4 | nothing changed here |
| `test/01_unit/os/kernel/loader/x86_64_fs_exec_ring3_task_registration_spec.spl` | 6/6 | nothing changed here |

x86_64 kernel built with the same seed and started in QEMU (TCG) by UEFI firmware: `test/03_system/os/task_end/task_end.shs` PASS at 4dcd82f0.
The refusal of a fork without a free table has no test: filling 256 tables is too slow in the interpreter. One case of `test/01_unit/os/kernel_bf9/bf9_fork_exec_spawn_contract_spec.spl` fails with and without it.
