# sshd keeps memory for every connection, refused logins included

**Status:** open on SimpleOS. On Linux the server in the connection pump of the
library keeps its level (below).

Compiled code does not free what it drops. The host build of 2026-12-23 (one
session after the other, rc.78, stock OpenSSH 9.6 as the client) kept:

| connection | memory kept |
|---|---|
| password login, one of five wrong | 1,448 KiB |
| key login | 1,171 to 1,250 KiB |
| key login with ten rekeys | 5,033 KiB (about 390 KiB for each exchange) |

Refused logins alone were not measured then. They go through the same key
exchange, so nobody needs an account to use up the memory of the server. That
is a denial of service.

`host_sshd` must not listen on an open network until 1,000 logins, refused
logins and 100 rekeys leave the memory level.

## Linux, after the repair (host_openssh.shs, one run on 2026-12-23)

| what | memory of the server before and after |
|---|---|
| 1,000 key logins | 172,032 and 172,444 KiB: 421 bytes each |
| 100 key logins with ten rekeys each | 171,820 and 172,032 KiB: 2 KiB each |
| 100 password checks | 172,176 and 172,192 KiB |

## SimpleOS: nothing is freed

The kernels keep the scratch memory of every signature and key exchange:

- x86_64: `rt_transient_array_scope_begin` and `_end` in `boot/baremetal_stubs.c`
  answer 0, so `ssh_scratch_begin` is always false.
- arm64: `kernel/arch/arm64/text_runtime_shims.spl` answers 0, too.
- riscv64: `boot/baremetal_runtime_core.inc.c` answers 1, but frees nothing.

So a booted server loses memory with each login and each rekey, by reading: no
kernel has served a login with this code. This has to be solved before a kernel image
accepts logins. See `simpleos_heap_objects_never_released_2026-12-23.md`.
