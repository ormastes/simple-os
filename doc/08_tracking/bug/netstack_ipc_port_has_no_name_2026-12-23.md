# Network service: its IPC port has no name, so the right to listen is not checked

Status: PARTLY REPAIRED (P1, security): the service's side is; the kernel's check at every port of the service (`_is_net_service_port`) waits in branch `work/ring3-sockets-land-20261223` (`7d19d010`). Not booted. Lane L28. Read in main `b078aa2b` and in the branch
`ca53f05e`, which are the same here; nothing was booted.

`test/01_unit/os/services/netstack/netstack_service_owned_ipc_contract_spec.spl`
is red (0 of 2). It looks for source text, but what it asks for is right and
missing. It must not be deleted or weakened; behaviour cases should join it.

## Case 1: "creates only its named endpoint and receives copied records"

Meant: only the task with `IpcListen("net")` is the network service, clients find
it by that name, and a request is a copy that its sender cannot change later.

- The copy holds: the kernel queues its own bytes and checks who owns the source
  port (`_handle_ipc_send_state`, `kernel/ipc/syscall_ipc.spl`;
  `ipc_owned_syscall_v1_spec.spl`).
- The name does NOT hold: `start()` and `init_port()` in
  `services/netstack/_NetstackService/frame_processing.spl` create a port with an
  empty name. Two consequences:
  1. Clients that look for `net` (`services/web/http_service_main.spl`, PID 1) do
     not find the service.
  2. `owned_net_listen_broker_allows` checks `NetListen(port)` only for an endpoint
     named `net`. A bind or listen request that call 20 brings to the port without
     a name passes unchecked. The live x86_64 path of call 20
     (`spl_handle_ipc_send`) checks no capability either, so guessing the port
     number is enough. Call 132 refuses a destination without a name.

## Case 2: "uses authenticated copied replies instead of legacy raw sends"

Meant: only the task that asked gets the answer, once, and it can tell a reply
from a request of somebody else.

- The addressee holds: the answer goes to the source port of the request, which
  the kernel checked (`_dispatch_ipc`; `net_service_requests_spec.spl` expects the
  answer at the client's port).
- The rest does NOT hold: `_ipc_send_raw` uses call 20. It uses up no reply permit
  and sets no reply flag, and `http_service_main.spl` refuses a reply without that
  flag. From a port without a name the kernel also takes the first four bytes, the
  status, as the method. And the data address assumes a 16-byte array header; on
  x86_64 the items start at 24.

## Reach today

Requests between tasks only. The network code inside the kernel is called
directly and does not use this port.

## Repair

- The only port is `ipc_create_named_port("net")`. Without it `running` stays
  false and `net_service_main` ends with 3.
- NOT HERE YET, see Status: the kernel (`_is_net_service_port`, `kernel/ipc/syscall_ipc.spl`) checks
  `NetListen(port)` at the port named `net` and at every port of a task that
  holds `IpcListen("net")`, whatever that port is called.
- Requests come through call 133. One without the mark of call 132 is dropped:
  call 20 checks no right to reach the service and gives none to answer.
- Answers go through `ipc_reply_owned_v1`, once a request.

Cases: `net_service_requests_spec.spl`; those of the kernel's check come with it.
It is red against the old code; the contract spec was 0 of 2 there.
Repaired separately: `ipc_metadata_message_blocks_owned_receive_2026-12-23.md`.
