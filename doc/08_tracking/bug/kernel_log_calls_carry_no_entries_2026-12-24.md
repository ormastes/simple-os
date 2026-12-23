# Calls 90 and 91: a program can neither write nor read a kernel log message

Status: open. Severity: medium. Found by reading the code while the log viewer's
level names were repaired; not run on a booted kernel.

| place | fault |
|---|---|
| `kernel/ipc/syscall_log_time_sysinfo.spl`, `_handle_log_write` (90) | takes the message's address and length and stores an empty text |
| same file, `_handle_log_read` (91) | answers how many entries match; it never writes one to the caller's buffer and ignores the buffer's address and size (arg 3 and 4) |
| `kernel/log/klog.spl`, `KernelLog.read` | skips `entry.level < min_level`, but 0 is the most urgent level, so asking for Debug (7) gives only the Debug entries |
| `userlib/log.spl`, `read_log` | calls `KLogEntry.from_bytes`, which does not exist |
| `tools/log/journal.spl`, `JournalReader.refresh` | calls `read_log` with one argument of three; it also takes a sequence number that `KLogEntry` does not have for the next offset |

So the log viewer and the shell's log command cannot show an entry.

A repair needs one fixed record per entry (time, level, facility, pid, sequence,
length, message bytes), the checked copies in both directions in the two
handlers, the decoder in `userlib`, and the comparison turned round. The spec
must write a message through call 90 and get the same message back through 91.
