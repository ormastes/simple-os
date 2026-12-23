# One metadata-only message stops call 133 on a port for good

Status: REPAIRED on `work/ipc-empty-message-20261223`, test runs outstanding (P1, denial
of service). Lane L28.

Call 20 without the tag of copied messages (`args.arg4 != IPC_COPIED_SERVICE_TAG`,
`_handle_ipc_send_state` in `kernel/ipc/syscall_ipc.spl`) queues a message without
bytes at any port. It checks neither the sender's port nor any right.

Call 133 (`_handle_ipc_recv_owned_v1_state`) then finds it at the head:
`peek_owned_payload_len` says 0, `peek_owned` says `MetadataOnly`, the call
answers -EIO and leaves the message where it is. Every later call does the same.
A program can so stop `vfs`, `http` and `net` with one call. The service cannot
help itself: call 21, which would take the message, is refused for programs.

## Repair

Call 133 first discards the messages without bytes at the head of the queue
(`discard_metadata_heads`, `kernel/ipc/ipc.spl`), only for the owner of the port
and at most 64, one queue length, per call. A queue holds no more, so one call
empties a flood; it then ends with -EAGAIN and the next call goes on.
Cases: `test/01_unit/os/kernel/ipc/ipc_owned_syscall_v1_spec.spl`.

Not at the sender: the device registry, the PCI manager, the driver supervisor and
the driver runtime use this form of call 20 as it is, for ports that receive
through call 21. The sender does not say, and the kernel does not know, which call
the owner of the port receives with.

## Still open

A program without any right can still keep the queue of a port full, so that
proper requests get -EAGAIN until the owner receives again. That needs a check of
the right to reach the port in call 20, after its old users have moved to call 132.

## Readers that depend on a flat nil

In compiled code `None == nil` is false. The slots of `ports` and `reply_permits`
and `MessageQueue.peek`/`pop` are Options, but every producer in
`kernel/ipc/ipc.spl` and `ipc_queue.spl` writes `nil`, so these readers are right
today and wrong as soon as one yields `None`. Not changed here:

- `ipc.spl`: all other readers of `ports[..]` and `reply_permits[..]` (`== nil`,
  `!= nil`), and `message == nil` / `msg != nil` in `peek_owned`, `recv_owned`, `recv`.
- `ipc_queue.spl`: `pop`, `peek_owned_payload_len`.
- `syscall_ipc.spl`: the three readers of `get_first_waiter`, `copied_name == nil`
  (says so itself) and `port != nil` after `connect`.
- `ipc.spl`, `recv`: the only producer of `None` (replay has diverged). Nothing in
  the kernel calls it.

`discard_metadata_heads` uses `if val` and accepts both.
