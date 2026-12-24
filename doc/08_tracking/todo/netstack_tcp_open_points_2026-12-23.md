# TCP of the network service: open points

Status: OPEN. Found in the review of the reused connection slots, 2026-12-23.

- P1, guessable initial sequence numbers: FIXED. RFC 6528 with SipHash-2-4 and 16 bytes from `crypto_entropy_bytes`; without them TCP neither listens nor connects nor answers. Targets: x86_64, riscv64 and arm64 (RNDR) have `rt_entropy_fill`. x86_32, arm32 and riscv32 have none, and no kernel of theirs links this service.
- P2, forged SYNs close a listener: FIXED. Half-open connections have no buffers and 512 places of their own; the oldest gives way after a second, until then the answer is a SYN cookie. Beside 10,000 forged SYNs a second: 0 of 500 logins with the first remedy alone, 500 of 500 with both; one forged SYN costs 23 microseconds of `TcpTable` in a compiled host program. The driver's way to it (one frame for each poll) is not measured.
- An honest peer slower than 1 s can lose its handshake in a flood. With all 512 half-open places taken, the oldest gives way after `HALF_OPEN_MIN_MS` = 1000; its late acknowledgment is no cookie and gets a reset. At 10,000 forged SYNs a second about 512 of 10,000 SYNs (5 %) get a place and run that risk; the others get a cookie, valid 65 to 131 s. Without a flood a place stays until the retries end.
- A first segment that is played again can open its connection a second time while the cookie holds: 65.5 to 131 s (`COOKIE_PERIOD_MS`, this period and the one before), only while cookies are given and for 131 s after the last one, only from someone who saw the segment, and only when the peer closed first (else TIME_WAIT is in the way). The program then gets the first data, at most one segment, twice.
- arm64 without RNDR has no TCP: `rt_entropy_fill` has no other source there, and QEMU's cortex-a72 and cortex-a57 lack RNDR. Needed before the arm64 proof; proposed source: virtio-rng (`drivers/virtio/virtio_rng_mmio.spl`). Decision of the owner of `rt_entropy_fill` (lane L20).
- P3, lookup walks all connections, now over 32-bit numbers. Not measured with 4096.
- Send and receive buffers are exchanged between their two uses (`unused_rings`). That is right only while `TCP_SEND_BUFFER_CAP` equals `TCP_RECV_BUFFER_CAP`.
- Not shown in a boot: the load tests run as compiled host programs (`tcp_native.shs`), not on the SimpleOS kernel.
- **P1, any host on the network can use up the memory: OPEN, blocks a service that listens to the outside.** Each packet allocates (the copy of the frame, the parsed headers, the answer), and not only with a listener: for a stranger's segment that belongs to nothing, `input_bytes` parses it and `_refuse` builds a reset wherever the stack is polled, also in a program that is only a client. The TCP before this one did the same. Inside the kernel nothing is given back; in ring 3 the service opens no event scope either. "No growth" is shown only for the tables and the packet path inside a scope that the test opens. To measure in the HTTP boot, in bytes for each packet: a request that is answered; a SYN to a closed port; a UDP datagram to a closed port; a broadcast (ARP and IPv4); a wrong IPv4, TCP or UDP checksum; a frame that is too short; an unknown EtherType; and an idle step. Then repair until no kind grows.
- **P1, before a desktop program connects: OPEN.** From the security review of b553a81a (by reading), all three for one commit, red cases first:
  - The port of an outgoing connect can be guessed: `_free_port` counts up from 49152. Start at `siphash24_words(secret, remote address, remote port, 2) % TCP_EPHEMERAL_COUNT` (RFC 6056).
  - `net_tcp_connect` and `net_tcp_accept_timeout` end only by the clock, and on riscv64 `rt_time_now_unix_micros` returns 0: they never end there. Take the monotonic clock and keep a limit of rounds beside it.
  - A new SYN in TIME_WAIT takes the place of the old connection, and with it data that an open descriptor has not read. Only when the connection has no descriptor or its receive buffer is empty.
  - `rt_io_tcp_read` answers nil for "nothing came in time" and for a failed connection. The C runtime does the same on Linux (`read` below 0 is nil), and `TcpStream.read` calls every nil a reset. A program on the event loop is not hit: it reads only when the socket is ready, so nil is a failure there. Needed: `TcpStream.read` tells data, end, time-out and failure with its error number apart, on Linux first (library client lane, after the client has landed). Then the kernel answers the same way, in a commit of its own, with a red case for a reset.
  - `rt_io_tcp_set_write_timeout`: `rt_io_tcp_write` waits at most this long, but no case shows it. Needed: a peer that does not read, and a write that ends at the limit.
  - `rt_io_tcp_set_nodelay`: the stack has no Nagle algorithm, so true is right when it is switched on. It stays; needed: a comment and one case.
- **P1, before a desktop program connects: OPEN.** Measured in the kernel on 2026-12-24 (QEMU without KVM):
  - 1 MiB sent and echoed back takes about 60 MB of heap, never given back; the heap has 512 MB. Each segment leaves about nine byte arrays behind, and the library's I/O driver cuts a new copy of the whole requested range on every write attempt (`io/driver.spl`, `_write_send_bytes`). Needed: frames built and read in place, and the calls `rt_io_tcp_read_span` and `rt_io_tcp_write_span`, agreed with the library.
  - The same echo takes 32 to 34 s, about 33 KB/s each way. Not known yet: how much is waiting and how much is computing.
- **P1, before a SimpleOS service listens: OPEN.** Same review.
  - A peer that keeps its window at zero sets `retries` back for ever; 256 of them hold every place with buffers. A zero window needs a hard limit in time.
  - Any program may bind any port. Decided: a task binds only the ports that its signed manifest names, and ports below 1024 never without that. It comes with the admission of system calls, not here.
- The repair of the card driver `2f62c5db` (a failed start frees its DMA memory, polling without an interrupt line) is neither tested nor landed.
- `net_tcp_read_chunk` gives nothing for "not yet", end and reset alike (`net_tcp_receive` tells them apart), `net_tcp_write` -1 for full and for broken.
- No keepalive: 256 peers that are gone fill the host for good.
- `net_tcp_connect` holds its caller for up to 30 seconds; the stack goes on, and `net_tcp_connect_start` does not wait.
- `recover` in `output_and_timers.spl` goes stale after 2^31 bytes without a loss.
- An exact reset ends TIME_WAIT (RFC 1337).
- SYNs from a broadcast, multicast or our own address are answered.
- The clock of riscv64 returns 0 (`baremetal_runtime_core.inc.c:2617`): no timer runs there.
- The queue of a bound UDP port has no limit.
