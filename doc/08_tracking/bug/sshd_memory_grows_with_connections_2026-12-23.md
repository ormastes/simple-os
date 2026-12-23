# sshd keeps memory for every connection, refused logins included

**Status:** open. On Linux the server in the connection pump of the library keeps
1.3 to 1.6 KB for each login instead of more than 1 MB; on SimpleOS nothing is freed.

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

## Linux, after the repair (runs of 2026-12-23 and 2026-12-24)

host_openssh.shs, one login after the other, each from another address:

| what | memory of the server before and after |
|---|---|
| 1,000 key logins | 172,032 and 172,444 KiB: 421 bytes each |
| 100 key logins with ten rekeys each | 171,820 and 172,032 KiB: 2 KiB each |
| 100 password checks | 172,176 and 172,192 KiB |

host_load.shs, four logins at once, each from another address. The second run is on the
server with the repaired queue for passwords (commit 29554d89):

| what | first run | second run |
|---|---|---|
| 1,000 key logins | 130,512 to 132,048 KiB: 1,572 bytes each | 130,568 to 131,824 KiB: 1,286 bytes each |
| 1,000 refused keys | 132,148 to 132,996 KiB: 868 bytes each | 131,924 to 132,616 KiB: 708 bytes each |
| 100 refused passwords | 133,480 to 133,528 KiB, 97 of 100 checked | 133,148 KiB before and after |
| 204 rekeys on one connection | not measured in that run | 132,696 and 132,684 KiB |

After every 200 logins, second run: 130,568, 130,820, 131,136, 131,392, 131,668,
131,824 KiB. The growth does not flatten: a million logins would keep 1.3 to 1.6 GB.
It is within the limit of the test (2 MiB for 1,000), but the server has to run for
months. Refused keys cost memory, too, and need no account.

To do: find what keeps it (audit log, table of accounts or addresses, session list,
allocator). It belongs to the first follow-up, with the program that starts the server.

## SimpleOS: nothing is freed

The kernels keep the scratch memory of every signature and key exchange:

- x86_64: `rt_transient_array_scope_begin` and `_end` in `boot/baremetal_stubs.c`
  answer 0, so `ssh_scratch_begin` is always false.
- arm64: `kernel/arch/arm64/text_runtime_shims.spl` answers 0, too.
- riscv64: `boot/baremetal_runtime_core.inc.c` answers 1, but frees nothing.

So a booted server loses memory with each login and each rekey, by reading: no
kernel has served a login with this code. This has to be solved before a kernel image
accepts logins. See `simpleos_heap_objects_never_released_2026-12-23.md`.
