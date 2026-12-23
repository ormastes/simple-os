# IPC: two lost counters, one outdated case, and no limit on ports

Status: OPEN. Lane L28. Read, and run on the Rust seed; nothing was booted.

## 1. `queued_message_count` and `queued_owned_payload_bytes` are gone

They existed in ormastes/simple, `src/os/kernel/ipc/ipc.spl`, at `0fce018eda3`. The
merge `e274cd33719` (2026-08-27) dropped them. Of the 466 functions that
`kernel/ipc` had there, these are the only two that this merge removed; function
names were compared, not bodies.

Eleven cases stop at the missing methods: nine in `ipc_spec`, one in
`ipc_endpoint_namespace_spec`, one in `ipc_port_destroy_spec`. The limits on queue
length and bytes are therefore untested on main.

Repair: `7626e0db` (lane L29) restores both unchanged. It is in eleven open branches
and not on main. It should land as it is, not be written a second time. The tenth red
case of `ipc_spec` (a grant with depth 0) is corrected on L29's branch.

## 2. Is a port without a name refused to a task without rights?

`ipc_port_destroy_spec`, "keeps IPC operations 20 through 23 capability-gated",
expects -1 for call 22 without a name.

- Until 2026-09-27 the checked dispatcher refused it. The live x86_64 path did not:
  `spl_handle_ipc_create_port` called the handler directly, which checked nothing,
  not even a name.
- Since `c8a73cbe467` ("authenticate live named IPC endpoints") both paths allow a
  port without a name on purpose and demand `IpcListen(name)` for a name.
- L29's door (`1bd49955`) does not refuse it either, on purpose: its rules spec
  expects success ("a private port does not make the caller a service").

Allowing it is right: every client needs such a port for its answers. It gives no
authority: it cannot be found by name, call 132 refuses requests to it from other
tasks, and only its owner receives from it. The case is outdated for call 22, not the
kernel. What it should ask is that a NAME is refused without the right. The spec is
unchanged; its owner has to decide.

## 3. Open hole: one task can take all ports

`create_port` has no limit per task and the table has 1024 places for everybody. A
program without any right can take them all with call 22. After that no service can
start and no client gets a port for its answer, until that program ends. L29's door
does not change this.

Repair: a limit per task in `create_port_authorized_v1`, with a case in which one task
reaches it and another still gets a port.
