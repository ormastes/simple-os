# IPC: two lost counters, one outdated case, and no limit on ports

Status: parts 1 and 3 are repaired (2026-12-25, row ipc_specs_lost_counters_and_port_limit_2026-12-23);
part 2 waits for a decision about the spec. First written by reading and on the Rust seed (lane L28).

## 1. `queued_message_count` and `queued_owned_payload_bytes` are gone

They existed in ormastes/simple, `src/os/kernel/ipc/ipc.spl`, at `0fce018eda3`. The
merge `e274cd33719` (2026-08-27) dropped them. Of the 466 functions that
`kernel/ipc` had there, these are the only two that this merge removed; function
names were compared, not bodies.

Eleven cases stop at the missing methods: nine in `ipc_spec`, one in
`ipc_endpoint_namespace_spec`, one in `ipc_port_destroy_spec`. The limits on queue
length and bytes are therefore untested on main.

Repaired: both are back unchanged from `0fce018eda3`. The earlier repair `7626e0db`
(lane L29) is on no remote branch and in no local clone any more. The tenth red case
of `ipc_spec` used a token with depth 0, which may not be passed on; it has a depth
now, and a second case shows the refusal. `ipc_spec` passes with 32 of 32 cases.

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
unchanged; its owner has to decide. `ipc_ports_per_task_spec` asks for exactly that in
the meantime.

## 3. One task could take all ports

`create_port` had no limit per task and the table has 1024 places for everybody. A
program without any right could take them all with call 22. After that no service could
start and no client got a port for its answer. L29's door
does not change this.

Repaired: `create_port_authorized_v1` gives one task at most 64 ports and then answers
-EMFILE. `ipc_ports_per_task_spec` fills one task and shows that another still gets a port.

The ports of a program that ended stayed in the table as well
(`simpleos_ports_of_ended_programs_stay_open_2026-12-24`). When a place or a name is
wanted and not free, call 22 takes back the ports whose owner has ended and tries again.
