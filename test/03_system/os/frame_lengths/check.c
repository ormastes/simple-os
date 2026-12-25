/* Frames whose headers name lengths that the frame does not have. Runs the network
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
    return 0;
}

void frame_lengths_start(void)
{
    __asm__ volatile("andq $-16, %rsp");
    __asm__ volatile("syscall" : : "a"(60L), "D"((long)check()));
    for (;;) {}
}
