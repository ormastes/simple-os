# Network: two TCP stacks on x86_64, no share per client, a wait inside the kernel

Status: OPEN. Lane L28. Read on 2026-12-23, not measured.

1. **Two TCP stacks on x86_64 (P2).** System calls 70 to 76 are answered by the C stack inside the kernel (`_ipc_send_handler` in `examples/simple_os/arch/x86_64/boot/baremetal_stubs.c`, through `kernel/ipc/socket_compat.spl`). It knows no connect. The network service (`services/netstack`) is the second one. On arm64 the same calls go to `services/netstack` inside the kernel (`netstack_init.spl`). The C stack is to go when the service runs in ring 3 and calls 70 to 76 are passed on to it.
2. **No limit on sockets and no share per client (P2).** `SocketTable` grows with every socket request. The connections have a limit (4096, of which 256 with buffers), but one client may take all of them, and then nobody else gets one. The owner of a socket is known now, so a count per owner is possible.
3. **A wait inside the kernel (P2).** `net_tcp_connect` in `services/netstack/netstack_init.spl` waits up to 30 seconds for the handshake while it runs in the kernel. Nothing else runs meanwhile. It has to become a state that the caller asks for, as in the service.
