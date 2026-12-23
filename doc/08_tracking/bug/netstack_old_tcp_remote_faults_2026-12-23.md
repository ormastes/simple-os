# The TCP of the network service on main can be attacked from the network

Status: OPEN. Read in the code of main `d4481535`, not tried.

**Do not put a SimpleOS system with this service on an open network until the new TCP has landed**
(branch `work/ring3-sockets-20261223`; its files then come from `std.common.net.tcp`).

All in `services/netstack/_TcpConnection/state_machine.spl` unless named otherwise.

1. A reset ends a connection whatever its sequence number (`process_segment`). Whoever knows or guesses
   addresses and ports can cut it with one packet. RFC 9293 3.10.7.4 and RFC 5961 3 ask for the exact number.
2. The first sequence number is computed from the two ports alone, with constants (`new_client`,
   `_handle_listen`). A stranger can finish a handshake under a foreign address without seeing the answer.
   RFC 6528 asks for a secret.
3. No limit on connections: each SYN to an open port adds one to `tcp_connections`
   (`_NetstackService/frame_processing.spl`, `_handle_incoming_syn`), and every packet walks that list.
4. No limit on received data: `_process_data` appends whatever is next in sequence; the window it
   announced is not checked. A peer that ignores it fills the memory.

The new TCP has a case for each in `tcp_rfc_spec.spl` or `tcp_tables_spec.spl`. Main gets no repair of the
old one: it is replaced as a whole. To be decided again if that takes longer than until 2026-12-25.
