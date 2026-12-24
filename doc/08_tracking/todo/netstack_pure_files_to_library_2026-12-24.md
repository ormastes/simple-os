# The TCP/IP files without I/O move to the Simple library

Status: OPEN, P1. Next work of lane L28 after the boot proof of the network clients, before sockets, ports and admission.
Plan: ormastes/simple `doc/03_plan/os/services/network_in_library_plan_2026-12-23.md`, step 3.

Two pull requests, moved from the reviewed sha on main; only import lines change in the move.

1. ormastes/simple: 18 files with their host specs to `std.common.net.{ip,tcp}`.
   - ip: `ethernet`, `arp`, `ipv4`, `ipv6`, `icmp`, `icmpv6`, `udp`
   - tcp: `tcp`, `tcp_connection`, `tcp_ring`, `tcp_table`, `tcp_state_machine`, `socket`, and in `_TcpConnection/`
     `connection_struct`, `data_and_segments`, `output_and_timers`, `state_helpers`, `state_machine`
2. simple-os: these files go, the service files (`_NetstackService/`, `netstack_init`, `netstack_service`, `net_service_*`) import them from the library.

Three imports to clear first:

- `tcp_table` -> `os.crypto.siphash.{siphash24_words}`: the keyed hash moves with it.
- `_TcpConnection/data_and_segments` -> `os.kernel.errno.{EMSGSIZE}`: a value of the library, turned into the errno by the service.
- `tcp_state_machine` -> `std.io_runtime`: no I/O in these files.

Until then no `os.*` import is added to them. `dccp`, `sctp`, `igmp`, `mld` and `dhcpv6` were never proven and are not part of this.

`tcp_state_machine` has no importer in this repository (`grep -rn tcp_state_machine --include=*.spl`): check whether it moves or goes.
