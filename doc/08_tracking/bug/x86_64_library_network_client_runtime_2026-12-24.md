# x86_64: what a network client of the library needs from the kernel

Status: PARTLY FIXED (P1). Lane L28.

Fixed with the kernel client (`kernel/net/virtio_net_pci_start.spl`, `event_loop_shim.spl`, `tcp_shim.spl`):

- The Simple stack got no frames on x86_64: `net_boot_init` runs the C driver there.
- `rt_time_now_nanos` halted the machine (`S0` in `baremetal_stubs.c`). arm32, arm64 and x86_32 still have that stand-in.
- The seven `rt_event_loop_*` calls, `rt_io_tcp_socket_create`, `rt_io_tcp_set_nonblocking`, `rt_io_tcp_write_bytes` and the two heap counters did not exist.
- `rt_io_tcp_read` answered "nothing yet", the end and a reset alike; an accepted socket had no peer address; the connect time became the read time.
- The first boot showed two more. The receive buffers had their flags in the field `next`, so the card might not write to them (QEMU: "receive queue contains no in buffers"); the C driver had hidden that. And a waiting program used up the heap in about two minutes: `VirtioNetDriver.frame_waiting` was a `fn`, compiled code gives a `fn` a copy of the whole struct, and `rt_free` of the x86_64 kernel does nothing.

Open:

- P2, UDP: `rt_io_udp_recv_from` and `rt_io_udp_send_to` are refused, so the library's name resolver does not work in the kernel. Clients connect by address; that is enough for the first version. UDP comes after the pure TCP/IP files have moved to the library (`doc/08_tracking/todo/netstack_pure_files_to_library_2026-12-24.md`), so that it is written there once.
- P2, files by handle: ten calls of the library's I/O driver are refused (`kernel/net/io_driver_refusals.spl`). They are there only because one library object holds sockets and files. No client needs them: the terminal gets its files through a reader that its host passes in.
- P2, arm64: `recv_frame_poll` has no branch for the MMIO card and answers an error (read, not run).
