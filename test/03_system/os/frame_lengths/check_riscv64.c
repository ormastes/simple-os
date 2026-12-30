/* The TCP of the riscv64 boot runtime tells a client that has left from one that is
 * silent, a client that filled the buffer hears when there is room again, and nobody else
 * takes part in its connection. Runs as a user program: the serial port is plain memory, nothing is sent. */
#include SOURCE

/* In a kernel these come from kernel/arch/riscv64/freestanding_policy.spl. */
spl_u16 rt_be16(const spl_u8 *p) { return (spl_u16)(p[0] << 8 | p[1]); }
spl_u32 rt_be32(const spl_u8 *p) { return (spl_u32)rt_be16(p) << 16 | rt_be16(p + 2); }
void rt_put_be16(spl_u8 *p, spl_u16 v) { p[0] = (spl_u8)(v >> 8); p[1] = (spl_u8)v; }
void rt_put_be32(spl_u8 *p, spl_u32 v) { rt_put_be16(p, (spl_u16)(v >> 16)); rt_put_be16(p + 2, (spl_u16)v); }
spl_u32 rt_checksum_add(spl_u32 sum, const spl_u8 *data, spl_u64 len) { (void)data; (void)len; return sum; }
spl_u16 rt_checksum_finish(spl_u32 sum) { return (spl_u16)sum; }

static spl_i64 call(spl_i64 number, spl_i64 a, spl_i64 b, spl_i64 c, spl_i64 d, spl_i64 e)
{
    register spl_i64 a7 __asm__("a7") = number, a0 __asm__("a0") = a, a1 __asm__("a1") = b, a2 __asm__("a2") = c,
        a3 __asm__("a3") = d, a4 __asm__("a4") = e, a5 __asm__("a5") = 0;
    __asm__ volatile("ecall" : "+r"(a0) : "r"(a7), "r"(a1), "r"(a2), "r"(a3), "r"(a4), "r"(a5) : "memory");
    return a0;
}

static spl_u32 host = 0x0a000202U;
static int port_of_host = 4000;

/* The client, or another host, sends `length` bytes from `from` on. */
static void segment(spl_u32 from, int length, spl_u8 flags)
{
    static spl_u8 frame[1600];
    frame[12] = 8; frame[14] = 0x45; rt_put_be16(frame + 16, (spl_u16)(40 + length)); frame[23] = 6;
    rt_put_be32(frame + 26, host); frame[11] = (spl_u8)host;
    rt_put_be16(frame + 34, (spl_u16)port_of_host); rt_put_be16(frame + 36, 22); rt_put_be32(frame + 38, from);
    frame[46] = 0x50; frame[47] = flags;
    rt_process_rx_frame(frame, 54ULL + (spl_u64)length);
}

static int check(void)
{
    g_boot_tcp_listen_port = 22;
    spl_i64 fd = rt_boot_tcp_registry_allocate(RT_BOOT_TCP_REGISTRY_CLIENT, 0, 0);
    segment(99, 0, 0x02U);
    if (g_boot_tcp_recv_next != 100U || rt_boot_tcp_registry_read_ended(fd)) return 1;  /* silent, not gone */
    segment(200, 50, 0x11U);                                                            /* something before it is missing */
    segment(250, 0, 0x11U);
    if (g_boot_tcp_recv_next != 100U || rt_boot_tcp_registry_read_ended(fd)) return 2;
    segment(100, 50, 0x11U);                                                            /* the end comes with the last bytes */
    if (g_boot_tcp_recv_next != 151U || g_boot_tcp_rx_len != 50ULL) return 3;
    if (rt_boot_tcp_registry_read_ended(fd)) return 4;                                  /* they are still unread */
    g_boot_tcp_rx_off = g_boot_tcp_rx_len;
    if (!rt_boot_tcp_registry_read_ended(fd)) return 5;
    segment(100, 50, 0x11U);                                                            /* the end again */
    if (g_boot_tcp_recv_next != 151U) return 6;
    g_boot_tcp_client_open = 0;
    segment(299, 0, 0x02U);                                                             /* the next client */
    if (rt_boot_tcp_registry_read_ended(fd)) return 7;
    segment(200, 0, 0x04U);                                                             /* a reset that is not from this stream */
    if (rt_boot_tcp_registry_read_ended(fd)) return 8;
    segment(300, 0, 0x04U);
    if (!rt_boot_tcp_registry_read_ended(fd)) return 9;
    g_boot_tcp_client_open = 0;
    segment(999, 0, 0x02U);
    segment(1000, 1460, 0x10U); segment(2460, 1460, 0x10U); segment(3920, 1176, 0x10U);
    if (g_boot_tcp_rx_len != 4096ULL || g_boot_tcp_told_end != 5096U) return 10;        /* full, and the client knows */
    rt_boot_tcp_registry_read_bytes(fd, 100);
    if (g_boot_tcp_told_end != 5096U) return 11;                                        /* no segment for a little room */
    rt_boot_tcp_registry_read_bytes(fd, 4096);
    if (g_boot_tcp_told_end != 5096U + 4096U) return 12;                                /* there is room again */
    g_boot_tcp_told_end = 0;
    segment(5095, 0, 0x10U);                                                            /* that was lost: the client asks */
    if (g_boot_tcp_told_end != 5096U + 4096U) return 13;
    g_boot_tcp_told_end = 0;
    segment(5096, 0, 0x10U);
    segment(5196, 0, 0x10U);
    if (g_boot_tcp_told_end != 0U) return 14;                                           /* no answer to an acknowledgement, nor to one ahead */
    for (int other = 0; other < 2; other++) {                                           /* another host, another port */
        if (other == 0) host = 0x0a000209U; else port_of_host = 4001;
        segment(5096, 0, 0x10U); segment(5096, 50, 0x18U); segment(5096, 0, 0x11U); segment(5096, 0, 0x04U);
        if (g_boot_tcp_peer_ip != 0x0a000202U || g_boot_tcp_peer_port != 4000 || g_boot_tcp_peer_mac[5] != 2) return 16;
        if (g_boot_tcp_recv_next != 5096U || g_boot_tcp_rx_len != 0ULL || rt_boot_tcp_registry_read_ended(fd)) return 17;
        host = 0x0a000202U; port_of_host = 4000;
    }
    segment(5096, 50, 0x18U);
    if (g_boot_tcp_recv_next != 5146U) return 18;                                       /* the client goes on */
    g_boot_tcp_recv_next = 0x10U;                                                       /* the numbers have started again at 0 */
    segment(0xFFFFFFF0U, 100, 0x18U);                                                   /* 32 old bytes, 68 new */
    if (g_boot_tcp_recv_next != 0x54U) return 19;
    if (g_boot_tcp_end_sent || rt_boot_tcp_registry_close(fd) != 0 || !g_boot_tcp_end_sent) return 15; /* closing tells the client */
    return 0;
}

void check_start(void)
{
    spl_u8 *port = (spl_u8 *)RT_RISCV_UART_BASE;
    int rc = 99;
    /* mmap at a fixed place: the serial port and the start of the heap. */
    if (call(222, (spl_i64)port, 4096, 3, 0x32, -1) == (spl_i64)port &&
        call(222, 0x87000000, 1 << 20, 3, 0x32, -1) == 0x87000000) {
        for (int i = 0; i < 16; i++) port[i] = 0xff;
        rc = check();
    }
    call(93, rc, 0, 0, 0, 0);
    for (;;) {}
}
