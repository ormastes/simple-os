# The riscv64 boot reader does not stop at the length limit of the SSH version line

**Date:** 2026-12-23
**Status:** open
**Severity:** P3 (only the kernel-image server on riscv64 uses it, and that server is retired; the receive buffer is the limit that is left)

- `rt_boot_tcp_take_version_bytes` in `kernel/arch/riscv64/boot/freestanding_runtime.c`
  copies a line of any length that fits into `g_boot_tcp_rx_buf`. The limit
  `RT_BOOT_TCP_SSH_IDENT_MAX_WIRE_BYTES` (255) is defined and never used.
- `test/01_unit/os/apps/sshd/rv64_ssh_identification_reader_bound_spec.spl` is red
  because of it, and was red before the new SSH server.
- The new SSH server does not use this reader: its session reads the
  line from its own bounded input (`sshd_event_session_spec.spl`, "refuses a version
  line that is too long or not SSH 2.0").

**Wanted:** the limit in the reader, or the reader removed with the old server.
