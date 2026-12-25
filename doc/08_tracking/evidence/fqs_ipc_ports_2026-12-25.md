# Ports of the message system, and the system call spec: evidence, 2026-12-25

Commit tested: 00fd58e1946e0d0c2693abd2b614c2a865baeb6b. Host: arm64 Linux.
Specs: Rust seed interpreter (from ormastes/simple 25680dca932), in the folder that
`scripts/test/test_layout.shs` makes.

| What | Result |
|---|---|
| `kernel/ipc/ipc_spec` | 32 of 32 |
| `kernel/ipc/ipc_ports_per_task_spec` | 5 of 5 |
| `kernel/abi/syscall_shim_spec` | 76 of 76 |
| `kernel/abi/syscall_shim_interpreter_init_spec` | 2 of 2 |
| `kernel/ipc/spawn_binary_argv_spec` | 3 of 3 |
| `userlib/window_client_reply_port_spec` | 3 of 3 |
| `userlib/window_spec` | 4 of 4 |
| `userlib/window_client_protocol_spec` | 8 of 8 |
| `test/03_system/os/launched_program/launched_program.shs`, kernel compiled by the seed, x86_64 UEFI firmware in QEMU | PASS |

Not shown: that a booted kernel takes ports back, the window client in a guest, a physical board.
`kernel/ipc/ipc_port_destroy_spec` stays at 3 of 4: one case asks for an older rule of call 22.
