# Calls 90 and 91: a program can neither write nor read a kernel log message

Status: open. Severity: medium (P2). Found by reading the code while the log viewer's
level names were repaired; not run on a booted kernel.

| place | fault |
|---|---|
| `kernel/ipc/syscall_log_time_sysinfo.spl`, `_handle_log_write` (90) | takes the message's address and length and stores an empty text |
| same file, `_handle_log_read` (91) | answers how many entries match; it never writes one to the caller's buffer and ignores the buffer's address and size (arg 3 and 4) |
| `kernel/log/klog.spl`, `KernelLog.read` | skips `entry.level < min_level`, but 0 is the most urgent level, so asking for Debug (7) gives only the Debug entries |
| `kernel/abi/syscall_shim_time_log_sysinfo.spl` | on x86_64 both calls run without the check for SystemPrivilege that `kernel/ipc/syscall.spl` has |

Without the right a program on x86_64 learns only the number of entries, never
text. It can write 256 empty entries with call 90 and so push the kernel's own
lines, such as "process grant denied", out of the ring of 256.

`read_log` in `userlib` now answers code -38 until the kernel hands out entries;
it called a decoder that does not exist. So the log viewer and the shell's log command cannot show an entry.

A repair needs one fixed record per entry (time, level, facility, pid, sequence,
length, message bytes), the checked copies in both directions in the two
handlers, the decoder in `userlib`, and the comparison turned round. The spec
must write a message through call 90 and get the same message back through 91.

## Conditions for the repair (coordinator, 2026-12-24; after M)

1. The right (SystemPrivilege) is checked on every way into calls 90 and 91,
   for programs with and without a task, before call 91 hands out any text.
2. The kernel's own lines have a ring of their own. No program, with or without
   the right, can push out a security message.
3. `log` in `userlib/log.spl` sends `level as u64` and `facility as u64`. With the
   seed of 2026-12-16 `as` gives a wrong number for an enum (0 in the interpreter,
   an address in JIT code). The call must send the right numbers, by a `match` as
   in `tools/log/journal.spl` or with a repaired compiler.
