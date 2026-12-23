# x86_64 kernel: `true` stored in `process_queue_active` reads back as false

Status: open. Found by lane L24 on a booted kernel (UEFI, Limine); the image was
built with the Rust seed from 204b30c plus a probe.

After `process_queue_init()` and `process_queue_create(2, 16, 0)` (answer 0):

| read | answer | wanted |
|------|--------|--------|
| `process_queue_active[0]` | false | true |
| `process_queue_capacity[0]` after `= 5` (`[u64; 64]`) | 5 | 5 |
| `process_queue_capacity.len()` | 64 | 64 |

So `_process_queue_valid` refuses every handle, and queue_send, queue_recv and
queue_poll answer -9 (EBADF): process queues do not work in a booted kernel. The
specs do not show it, because the interpreter keeps the value.

Not known: whether other `[bool; N]` globals behave the same (only this one was
read), whether the store or the load is wrong, and whether a self-hosted
compiler does the same.

When it is fixed, add the queue_recv checks of
`test/01_unit/os/kernel/ipc/queue_recv_user_pointer_spec.spl` to
`examples/simple_os/arch/x86_64/file_limit_probe_entry.spl`: the check of the
program's addresses in queue_recv has not run in a booted kernel yet.
