/* Frames whose headers name lengths that the frame does not have, and a stream that
 * comes faster than it is read. Runs the network
 * functions of the x86_64 kernel; SOURCE is its baremetal_stubs.c without port I/O.
 * Exit 0 pass, else the number of the first wrong case. */
#include SOURCE

static uint8_t memory[16384];       /* the frame, and what lies behind it */

static void put16(uint8_t *at, int value) { at[0] = (uint8_t)(value >> 8); at[1] = (uint8_t)value; }

/* A frame of `size` bytes with these header lengths and flags. */
static void arrive(int protocol, int size, int ip_header, int total, int tcp_header, int flags)
{
    __builtin_memset(memory, 0xEE, sizeof memory);
    __builtin_memset(memory, 0, (size_t)size);
    put16(memory + 12, ETH_P_IP);
    uint8_t *ip = memory + 14, *data = ip + 20;
    ip[0] = (uint8_t)(0x40 | ip_header / 4);
    put16(ip + 2, total);
    ip[9] = (uint8_t)protocol;
    ip[12] = 10; ip[14] = 2; ip[15] = 2;
    __builtin_memcpy(ip + 16, _vnet.our_ip, 4);
    if (protocol == 1) data[0] = ICMP_ECHO_REQ;
    else {
        put16(data, 4000); put16(data + 2, 22);
        data[12] = (uint8_t)(tcp_header / 4 << 4); data[13] = (uint8_t)flags;
    }
    _vnet_handle_frame(memory, (uint16_t)size);
}

/* The bytes that a connection has got from such a segment, 1000 more when it was closed. */
static int bytes(int size, int ip_header, int total, int tcp_header, int flags)
{
    __builtin_memset(&_sockets[0], 0, sizeof _sockets[0]);
    _sockets[0].in_use = 1; _sockets[0].state = TCP_ESTABLISHED;
    _sockets[0].local_port = 22; _sockets[0].remote_port = 4000;
    arrive(6, size, ip_header, total, tcp_header, flags);
    return (int)_tcp_rx_available(0) + (_sockets[0].state == TCP_ESTABLISHED ? 0 : 1000);
}

static int answered(int size, int total)
{
    uint32_t before = _vnet.icmp_replies;
    arrive(1, size, 20, total, 0, 0);
    return (int)(_vnet.icmp_replies - before);
}

/* ---- a stream: what the segments that this host sends say about it ---- */

static uint8_t sent[8 * VIRTIO_NET_BUF_SIZE];
static struct vring_desc sent_desc[8];
static uint8_t sent_avail[64], sent_used[128];
static uint32_t segments;           /* sent since the last look */

/* The last segment sent: its acknowledgement and its window. */
static uint32_t acked, window;
static void look(void)
{
    segments = (uint16_t)(_vnet.tx_avail->idx - _vnet.tx_used->idx);
    _vnet.tx_used->idx = _vnet.tx_avail->idx;       /* the device has sent them */
    if (segments == 0) return;
    const uint8_t *tcp = sent + (size_t)((_vnet.tx_avail->idx - 1) % 8) * VIRTIO_NET_BUF_SIZE + VIRTIO_NET_HDR_SIZE + 34;
    acked = _net_ntohl(*(const uint32_t *)(tcp + 8));
    window = _net_ntohs(*(const uint16_t *)(tcp + 14));
}

/* Byte n of the stream is n * 7. Its number is also its sequence number. */
static void segment(uint32_t from, int length, int flags)
{
    __builtin_memset(memory, 0, sizeof memory);
    put16(memory + 12, ETH_P_IP);
    uint8_t *ip = memory + 14, *tcp = ip + 20;
    ip[0] = 0x45; put16(ip + 2, 40 + length); ip[9] = 6; ip[12] = 10; ip[14] = 2; ip[15] = 2;
    __builtin_memcpy(ip + 16, _vnet.our_ip, 4);
    put16(tcp, 4000); put16(tcp + 2, 22);
    *(uint32_t *)(tcp + 4) = _net_htonl(from);
    tcp[12] = 0x50; tcp[13] = (uint8_t)(TCP_ACK | flags);
    for (int i = 0; i < length; i++) tcp[20 + i] = (uint8_t)((from + (uint32_t)i) * 7);
    _vnet_handle_frame(memory, (uint16_t)(54 + length));
    look();
}

/* Reads `count` bytes and compares them with the stream from `from` on. */
static int same(uint32_t from, uint32_t count)
{
    static uint8_t got[TCP_RXBUF_SIZE];
    if (_tcp_rx_read(0, got, count) != count) return 0;
    look();
    for (uint32_t i = 0; i < count; i++) if (got[i] != (uint8_t)((from + i) * 7)) return 0;
    return 1;
}

static int stream(void)
{
    uint32_t all = TCP_RXBUF_SIZE - 1, at = 0xFFFFF000;      /* the numbers start again at 0 */
    __builtin_memset(&_sockets[0], 0, sizeof _sockets[0]);
    _sockets[0].in_use = 1; _sockets[0].state = TCP_ESTABLISHED;
    _sockets[0].local_port = 22; _sockets[0].remote_port = 4000; _sockets[0].rcv_nxt = at;
    _vnet.tx_qsize = 8; _vnet.tx_desc = sent_desc; _vnet.tx_buffers = sent; _vnet.initialized = 1;
    _vnet.tx_avail = (void *)sent_avail; _vnet.tx_used = (void *)sent_used;
    segment(at, 1460, 0);
    if (segments != 1 || acked != at + 1460 || window != all - 1460) return 12;     /* the window is the room */
    segment(at + 1000, 1460, 0);                            /* 460 again, 1000 new */
    if (acked != at + 2460 || _tcp_rx_available(0) != 2460) return 13;
    segment(at, 1460, 0);                                   /* nothing new */
    if (segments != 1 || acked != at + 2460 || _tcp_rx_available(0) != 2460) return 14;
    segment(at + 4000, 100, TCP_FIN);                       /* something before it is missing */
    if (acked != at + 2460 || _tcp_rx_available(0) != 2460 || _sockets[0].state != TCP_ESTABLISHED) return 15;
    for (int i = 0; i < 3; i++) segment(at + 2460 + 1460 * i, 1460, 0);
    segment(at + 6840, 1460, TCP_FIN);                      /* 1351 fit */
    if (acked != at + all || window != 0) return 16;        /* only what is stored */
    if (_sockets[0].state != TCP_ESTABLISHED) return 17;    /* its end is not here yet */
    segment(at + all - 1, 0, 0);                            /* Linux asks a closed window with an old, empty segment */
    if (segments != 1 || acked != at + all || window != 0) return 22;
    segment(at + all - 1, 0, TCP_RST);                      /* a reset gets no answer */
    if (segments != 0) return 23;
    segment(at + all + 500, 0, 0);                          /* nor an empty one ahead of the stream: two such hosts would answer each other for ever */
    if (segments != 0) return 24;
    if (!same(at, 100) || segments != 0) return 18;         /* no segment for a little room */
    if (!same(at + 100, all - 100)) return 19;
    if (segments != 1 || acked != at + all || window != all) return 20;             /* there is room again */
    segment(at + all, 109, TCP_FIN);
    if (acked != at + 8301 || _sockets[0].state != TCP_CLOSE_WAIT || !same(at + all, 109)) return 21;
    return 0;
}

static int check(void)
{
    _vnet.our_ip[0] = 10; _vnet.our_ip[2] = 2; _vnet.our_ip[3] = 15;
    if (bytes(60, 20, 44, 20, TCP_ACK) != 4) return 1;                      /* right, and padded */
    if (bytes(1514, 20, 1500, 20, TCP_ACK) != 1460) return 2;               /* right, and full */
    if (bytes(60, 20, 9000, 20, TCP_ACK) != 0) return 3;                    /* more than it has */
    if (bytes(60, 20, 47, 20, TCP_ACK) != 0) return 4;                      /* one byte more */
    if (bytes(60, 16, 44, 20, TCP_ACK) != 0) return 5;                      /* a short IP header */
    if (bytes(60, 20, 44, 16, TCP_ACK) != 0) return 6;                      /* a short TCP header */
    if (bytes(60, 20, 44, 28, TCP_ACK | TCP_FIN) != 0) return 7;            /* headers longer than the total */
    if (bytes(60, 20, 19, 20, TCP_ACK | TCP_FIN) != 0) return 8;            /* a total below its header */
    if (answered(60, 46) != 1) return 9;
    if (answered(60, 1400) != 0) return 10;
    if (answered(60, 24) != 0) return 11;
    return stream();
}

void frame_lengths_start(void)
{
    __asm__ volatile("andq $-16, %rsp");
    __asm__ volatile("syscall" : : "a"(60L), "D"((long)check()));
    for (;;) {}
}
