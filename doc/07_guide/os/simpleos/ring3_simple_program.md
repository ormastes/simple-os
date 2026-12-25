# A Simple program in ring 3 of x86_64 SimpleOS

Link a folder with a `main.spl` against the real Simple runtime and this repository's libc:

```bash
sh scripts/qemu/ring3_program.shs --simple <checkout of ormastes/simple> --rev <commit> \
   --compiler <simple> --source <folder> --out <dir>        # -> <dir>/program.elf
```

- It is also the link test: it fails when the runtime starts to use a function the libc does not have, and lists all of them.
- The program lies at 0x40000000, above the kernel image (0x08000000 up to about 0x2a400000). Until the kernel is fixed, a program linked lower runs in ring 0 after a system call. This base keeps our own programs right; it is no protection against a foreign ELF: `doc/08_tracking/bug/x86_64_syscall_returns_in_ring0_by_address_2026-12-23.md`.
- The runtime is built with `-femulated-tls`: nothing sets the FS base of a program, and a program has one thread.
- A wrong or double `free` ends the program with `malloc: ...` and exit code 134. `malloc` answers NULL at the memory limit. Freed memory stays with the program.
- Of all programs only the ring-3 proof has been booted with this malloc. In-guest clang and the Rust programs have not: `doc/08_tracking/todo/libc_new_malloc_existing_programs_2026-12-23.md`.
- Not there yet: child processes with captured output (`rt_process_*` answer exit code -1 and the reason), paths below a directory descriptor (ENOSYS), sockets in bare-exec mode (ENOSYS).

- The library's network client and servers belong in ring 3: only there does the runtime free what a round of them allocated. The x86_64 kernel keeps everything, measured on 2026-12-24 about 141 KB for a connect, a write and a read. A client linked into a kernel is therefore allowed only as a boot test that states its number of connections (`doc/08_tracking/todo/netstack_tcp_open_points_2026-12-23.md`).
- In the kernel make a buffer in one block, `[0u8; n]`: compiled code reserves 1,024 bytes for an empty `[u8]` that a loop fills by `push`, and they stay beside the data once it outgrows them (two for each TCP connection, until 2026-12-25).
- Give every connect, read, write and wait a time limit. Without one a program can wait for ever: when the other side goes silent (switched off, cable out), nothing tells it. The stack sends no keepalive, which RFC 9293 3.8.4 wants off until a program asks for it; there is no call for asking yet.

Boot it and read its answers: `test/03_system/os/ring3_proof/ring3_proof.shs` does this for `examples/simple_os/userspace/ring3_proof` (ring, struct equality, Ed25519, event scopes, memory limit, a privileged instruction).
