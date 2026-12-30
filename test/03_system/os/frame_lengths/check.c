/* Frames whose headers name lengths that the frame does not have, and a stream that
 * comes faster than it is read, and connections that are not finished. Runs the network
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
    _sockets[0].local_port = 22; _sockets[0].remote_port = 4000; __builtin_memcpy(_sockets[0].remote_ip, "\12\0\2\2", 4);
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

/* The last segment sent: its acknowledgement, its window and its flags. */
static uint32_t acked, window, sent_flags;
static void look(void)
{
    segments = (uint16_t)(_vnet.tx_avail->idx - _vnet.tx_used->idx);
    _vnet.tx_used->idx = _vnet.tx_avail->idx;       /* the device has sent them */
    if (segments == 0) return;
    const uint8_t *tcp = sent + (size_t)((_vnet.tx_avail->idx - 1) % 8) * VIRTIO_NET_BUF_SIZE + VIRTIO_NET_HDR_SIZE + 34;
    acked = _net_ntohl(*(const uint32_t *)(tcp + 8));
    window = _net_ntohs(*(const uint16_t *)(tcp + 14));
    sent_flags = tcp[13];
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
    _sockets[0].local_port = 22; _sockets[0].remote_port = 4000; __builtin_memcpy(_sockets[0].remote_ip, "\12\0\2\2", 4); _sockets[0].rcv_nxt = at;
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
    if (rt_net_read_ended(0)) return 25;                    /* 109 bytes are still unread */
    if (acked != at + 8301 || _sockets[0].state != TCP_CLOSE_WAIT || !same(at + all, 109)) return 21;
    if (!rt_net_read_ended(0)) return 26;
    segment(at + all, 109, TCP_FIN);                        /* our answer was lost */
    if (segments != 1 || acked != at + 8301 || !rt_net_read_ended(0)) return 27;
    _sockets[0].state = TCP_ESTABLISHED;
    if (rt_net_read_ended(0)) return 28;                    /* silent, not gone */
    segment(at, 0, TCP_RST);                                /* a reset that is not from this stream */
    if (_sockets[0].state != TCP_ESTABLISHED) return 29;
    segment(at + 8301, 0, TCP_RST);
    if (!rt_net_read_ended(0)) return 30;
    rt_net_close(0); look();
    if (segments != 0) return 31;                           /* nobody is there to hear it */
    _sockets[0].in_use = 1; _sockets[0].state = TCP_CLOSE_WAIT;
    rt_net_close(0); look();
    if (segments != 1 || !(sent_flags & TCP_FIN)) return 32;    /* the peer that ended first waits for our end */
    return 0;
}

/* ---- connections that are begun and not finished ---- */

/* A segment without data from port `port` of host 10.0.2.`host`. */
static void from(int host, int port, int flags, uint32_t seq, uint32_t ack)
{
    __builtin_memset(memory, 0, sizeof memory);
    put16(memory + 12, ETH_P_IP);
    uint8_t *ip = memory + 14, *tcp = ip + 20;
    ip[0] = 0x45; put16(ip + 2, 40); ip[9] = 6; ip[12] = 10; ip[14] = 2; ip[15] = (uint8_t)host;
    __builtin_memcpy(ip + 16, _vnet.our_ip, 4);
    put16(tcp, port); put16(tcp + 2, 22);
    *(uint32_t *)(tcp + 4) = _net_htonl(seq); *(uint32_t *)(tcp + 8) = _net_htonl(ack);
    tcp[12] = 0x50; tcp[13] = (uint8_t)flags;
    _vnet_handle_frame(memory, 60);
    look();
}

/* The number that the last segment sent carries, and its flags. */
static uint32_t number(void)
{
    const uint8_t *tcp = sent + (size_t)((_vnet.tx_avail->idx - 1) % 8) * VIRTIO_NET_BUF_SIZE + VIRTIO_NET_HDR_SIZE + 34;
    return tcp[13] == (TCP_SYN | TCP_ACK) ? _net_ntohl(*(const uint32_t *)(tcp + 4)) : 0;
}

static int used(void)
{
    int count = 0;
    for (int i = 0; i < MAX_SOCKETS; i++) count += _sockets[i].in_use != 0;
    return count;
}

static void wait_ms(uint32_t ms)
{
    for (; ms >= 100; ms -= 100) { now_us += 100000; _virtio_net_poll(); }
    look();
}

/* A connection that this host opens, from port 22 to port 80 of 10.0.2.2. */
static int opened(void)
{
    __builtin_memset(_sockets, 0, sizeof _sockets);
    struct tcp_socket *s = &_sockets[0];
    s->in_use = 1; s->state = TCP_SYN_SENT; s->local_port = 22; s->remote_port = 80; __builtin_memcpy(s->remote_ip, "\12\0\2\2", 4);
    s->snd_una = 0xFFFFFFFF; s->snd_nxt = 0;                /* the start number is the last one there is */
    from(2, 80, TCP_SYN | TCP_ACK, 500, 1); from(2, 80, TCP_SYN | TCP_ACK, 500, 0xFFFFFFFF);
    if (s->state != TCP_SYN_SENT || s->rcv_nxt != 0 || segments != 0) return 33;        /* not the answer to what was sent */
    from(2, 80, TCP_RST | TCP_ACK, 0, 1); from(2, 80, TCP_RST, 0, 0);
    if (s->state != TCP_SYN_SENT) return 34;
    from(2, 80, TCP_SYN | TCP_ACK, 0xFFFFFFFF, 0);
    if (s->state != TCP_ESTABLISHED || s->rcv_nxt != 0 || segments != 1) return 35;
    s->state = TCP_SYN_SENT;
    from(2, 80, TCP_RST | TCP_ACK, 0, 0);
    return s->state == TCP_CLOSED ? 0 : 36;                 /* refused */
}

static int unfinished(void)
{
    static uint8_t arrived[256], free_buffers[256];
    _vnet.rx_used = (void *)arrived; _vnet.rx_avail = (void *)free_buffers; _vnet.rx_qsize = 8;
    __builtin_memset(_sockets, 0, sizeof _sockets);
    now_us = 5000000;
    int listener = (int)DECODE_INT(rt_net_socket(6));
    rt_net_bind(listener, 22); rt_net_listen(listener, 4);
    struct tcp_socket *l = &_sockets[listener];

    from(9, 5000, TCP_SYN, 700, 0);
    uint32_t mine = number();
    if (used() != 2 || acked != 701 || mine == 0) return 40;
    from(9, 5000, TCP_SYN, 700, 0);                         /* it did not hear the answer */
    if (used() != 2 || segments != 1 || number() != mine || acked != 701) return 41;
    from(8, 5000, TCP_SYN, 300, 0);                         /* the same port of another host */
    if (used() != 3 || acked != 301) return 42;
    from(9, 5000, TCP_RST, 700, 0); from(9, 5000, TCP_RST | TCP_ACK, 702, mine + 1); from(7, 5000, TCP_RST, 701, 0);
    if (used() != 3 || l->aq_count != 0) return 43;         /* wrong number, wrong host */
    from(8, 5000, TCP_RST, 301, 0);
    if (used() != 2) return 44;
    from(9, 5000, TCP_ACK, 701, mine);                      /* not the answer to what was sent */
    if (l->aq_count != 0) return 45;
    from(9, 5000, TCP_ACK, 701, mine + 1);
    if (l->aq_count != 1 || used() != 2) return 46;

    from(9, 5001, TCP_SYN, 700, 0);
    mine = number();
    uint32_t repeats = 0;
    for (int i = 0; i < 20; i++) { wait_ms(1000); if (segments != 0) { repeats++; if (number() != mine) return 47; } }
    if (repeats < 2 || repeats > 5) return 48;
    wait_ms(20000);
    if (used() != 2) return 49;                             /* it is given up, the finished one stays */

    for (int i = 0; i < 40; i++) { now_us += 1000; from(6, 6000 + i, TCP_SYN, 900, 0); }
    if (used() != MAX_SOCKETS || number() == 0 || acked != 901) return 50;      /* the last one has an answer */
    for (int i = 0; i < MAX_SOCKETS; i++)
        if (_sockets[i].state == TCP_SYN_RECEIVED && _sockets[i].remote_port < 6040 - (MAX_SOCKETS - 2)) return 58;     /* the oldest go */
    if (l->state != TCP_LISTEN || l->aq_count != 1 || _sockets[l->accept_queue[l->aq_head]].remote_port != 5000) return 51;
    now_us += 1000; from(9, 5002, TCP_SYN, 700, 0); mine = number(); from(9, 5002, TCP_ACK, 701, mine + 1);
    if (l->aq_count != 2) return 52;
    int own = (int)DECODE_INT(rt_net_socket(6));            /* a program needs one */
    if (own < 0 || own == listener || _sockets[own].state != TCP_CLOSED) return 53;
    rt_net_close(own);
    wait_ms(40000);
    if (used() != 3) return 54;

    for (int i = 0; i < 4; i++) { from(9, 5010 + i, TCP_SYN, 700, 0); mine = number(); from(9, 5010 + i, TCP_ACK, 701, mine + 1); }
    if (l->aq_count != TCP_ACCEPT_QUEUE) return 55;
    wait_ms(40000);
    if (used() != 1 + TCP_ACCEPT_QUEUE) return 56;          /* none that nobody will ever accept */
    uint32_t starts[8];
    for (int i = 0; i < 8; i++) {                           /* one start number says nothing about the next */
        now_us += 1000; from(5, 7000 + i, TCP_SYN, 700, 0); starts[i] = number();
        for (int k = 0; k < i; k++) if (starts[i] - starts[k] + 1000 < 2000) return 59;
    }
    wait_ms(40000);
    rt_net_close(listener);
    if (used() != 0) return 57;                             /* nor behind a closed listener */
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
    int rc = stream();
    if (rc == 0) rc = opened();
    return rc != 0 ? rc : unfinished();
}

void frame_lengths_start(void)
{
    __asm__ volatile("andq $-16, %rsp");
    __asm__ volatile("syscall" : : "a"(60L), "D"((long)check()));
    for (;;) {}
}
