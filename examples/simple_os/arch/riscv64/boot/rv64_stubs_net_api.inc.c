int64_t rt_net_init(void)
{
    if (g_rv_vnet.initialized) return 0;
    rv_memzero(&g_rv_vnet, sizeof(g_rv_vnet));
    for (uint32_t slot = 0; slot < VIRTIO_MMIO_SLOTS; slot++) {
        volatile uint32_t *mmio = (volatile uint32_t *)(VIRTIO_MMIO_BASE + ((uintptr_t)slot * VIRTIO_MMIO_STRIDE));
        if (mmio[0x000U / 4U] == VIRTIO_MAGIC && mmio[0x008U / 4U] == VIRTIO_DEV_NET) {
            g_rv_vnet.mmio = mmio;
            break;
        }
    }
    if (!g_rv_vnet.mmio) return -19;
    g_rv_vnet.version = rv_mmio_rd32(0x004U);
    rv_mmio_wr32(0x070U, 0U);
    rv_mmio_wr32(0x070U, VIRTIO_STATUS_ACKNOWLEDGE);
    rv_mmio_wr32(0x070U, VIRTIO_STATUS_ACKNOWLEDGE | VIRTIO_STATUS_DRIVER);
    rv_mmio_wr32(0x014U, 0U);
    (void)rv_mmio_rd32(0x010U);
    rv_mmio_wr32(0x024U, 0U);
    rv_mmio_wr32(0x020U, 0U);
    rv_mmio_wr32(0x070U, VIRTIO_STATUS_ACKNOWLEDGE | VIRTIO_STATUS_DRIVER | VIRTIO_STATUS_FEATURES_OK);
    if ((rv_mmio_rd32(0x070U) & VIRTIO_STATUS_FEATURES_OK) == 0U) return -19;
    for (int i = 0; i < 6; i++) {
        volatile uint8_t *cfg = (volatile uint8_t *)((uintptr_t)g_rv_vnet.mmio + 0x100U);
        g_rv_vnet.mac[i] = cfg[i];
    }
    g_rv_vnet.our_ip[0] = 10U;
    g_rv_vnet.our_ip[1] = 0U;
    g_rv_vnet.our_ip[2] = 2U;
    g_rv_vnet.our_ip[3] = 15U;
    rv_vnet_setup_queue(0U, g_vnet_rx_queue, &g_rv_vnet.rx_qsize, &g_rv_vnet.rx_desc, &g_rv_vnet.rx_avail, &g_rv_vnet.rx_used);
    rv_vnet_setup_queue(1U, g_vnet_tx_queue, &g_rv_vnet.tx_qsize, &g_rv_vnet.tx_desc, &g_rv_vnet.tx_avail, &g_rv_vnet.tx_used);
    rv_mmio_wr32(0x070U, VIRTIO_STATUS_ACKNOWLEDGE | VIRTIO_STATUS_DRIVER | VIRTIO_STATUS_FEATURES_OK | VIRTIO_STATUS_DRIVER_OK);
    g_rv_vnet.tx_next_desc = 0U;
    g_rv_vnet.tx_last_used = 0U;
    rv_vnet_fill_rx();
    g_rv_vnet.initialized = 1;
    return 0;
}

int64_t rt_net_tx_test(void)
{
    return g_rv_vnet.initialized ? 0 : -19;
}

int64_t rt_net_stats(void)
{
    return g_rv_vnet.initialized ? (int64_t)g_rv_vnet.tx_count : -19;
}

int64_t rt_net_socket(int64_t proto)
{
    (void)proto;
    for (int i = 0; i < RV_MAX_SOCKETS; i++) {
        if (!g_rv_sockets[i].in_use) {
            rv_memzero(&g_rv_sockets[i], sizeof(g_rv_sockets[i]));
            g_rv_sockets[i].in_use = 1;
            g_rv_sockets[i].state = RV_TCP_CLOSED;
            g_rv_sockets[i].rcv_wnd = RV_TCP_RXBUF_SIZE;
            return ENCODE_INT(i);
        }
    }
    return ENCODE_INT(-24);
}

int64_t rt_net_bind(int64_t sock_fd, int64_t port_num)
{
    int fd = (int)sock_fd;
    if (fd < 0 || fd >= RV_MAX_SOCKETS || !g_rv_sockets[fd].in_use) return ENCODE_INT(-9);
    g_rv_sockets[fd].local_port = (uint16_t)port_num;
    return ENCODE_INT(0);
}

int64_t rt_net_listen(int64_t sock_fd, int64_t backlog)
{
    int fd = (int)sock_fd;
    if (fd < 0 || fd >= RV_MAX_SOCKETS || !g_rv_sockets[fd].in_use) return ENCODE_INT(-9);
    g_rv_sockets[fd].state = RV_TCP_LISTEN;
    g_rv_sockets[fd].backlog = (int)backlog;
    g_rv_sockets[fd].aq_head = 0;
    g_rv_sockets[fd].aq_tail = 0;
    g_rv_sockets[fd].aq_count = 0;
    return ENCODE_INT(0);
}

int64_t rt_net_accept(int64_t sock_fd)
{
    int fd = (int)sock_fd;
    if (fd < 0 || fd >= RV_MAX_SOCKETS || !g_rv_sockets[fd].in_use || g_rv_sockets[fd].state != RV_TCP_LISTEN) {
        return ENCODE_INT(-9);
    }
    struct rv_tcp_socket *ls = &g_rv_sockets[fd];
    int timeout = 0;
    while (ls->aq_count == 0 && timeout < 50000) {
        rv_vnet_poll();
        timeout++;
        rv_vnet_delay();
    }
    if (ls->aq_count == 0) return ENCODE_INT(-11);
    int accepted_sid = ls->accept_queue[ls->aq_head];
    ls->aq_head = (ls->aq_head + 1) % RV_TCP_ACCEPT_QUEUE;
    ls->aq_count--;
    return ENCODE_INT(accepted_sid);
}

int64_t rt_net_close(int64_t sock_fd)
{
    int fd = (int)sock_fd;
    if (fd < 0 || fd >= RV_MAX_SOCKETS || !g_rv_sockets[fd].in_use) return ENCODE_INT(-9);
    if (g_rv_sockets[fd].state == RV_TCP_ESTABLISHED) {
        rv_tcp_send_segment(fd, RV_TCP_FIN | RV_TCP_ACK, NULL, 0);
    }
    rv_memzero(&g_rv_sockets[fd], sizeof(g_rv_sockets[fd]));
    return ENCODE_INT(0);
}

int64_t rt_net_send_bytes(int64_t sock_fd, RuntimeValue data_rv)
{
    int fd = (int)sock_fd;
    if (fd < 0 || fd >= RV_MAX_SOCKETS || !g_rv_sockets[fd].in_use || g_rv_sockets[fd].state != RV_TCP_ESTABLISHED) {
        return ENCODE_INT(-9);
    }
    if (!IS_HEAP(data_rv)) return ENCODE_INT(-22);
    RuntimeArray *arr = (RuntimeArray *)DECODE_PTR(data_rv);
    if (!arr || arr->hdr.type != HEAP_ARRAY) return ENCODE_INT(-22);
    uint32_t len = (uint32_t)arr->len;
    if (len == 0U) return ENCODE_INT(0);
    unsigned char *buf = (unsigned char *)rv_alloc(len);
    if (!buf) return ENCODE_INT(-12);
    RuntimeValue *items = runtime_array_items(arr);
    for (uint32_t i = 0; i < len; i++) buf[i] = (uint8_t)DECODE_INT(items[i]);
    uint32_t sent = 0;
    while (sent < len) {
        uint16_t chunk = (uint16_t)((len - sent) > 1200U ? 1200U : (len - sent));
        rv_tcp_send_segment(fd, RV_TCP_ACK | RV_TCP_PSH, buf + sent, chunk);
        sent += chunk;
    }
    return ENCODE_INT((int64_t)sent);
}

RuntimeValue rt_net_recv_version_text(int64_t sock_fd)
{
    int fd = (int)sock_fd;
    if (fd < 0 || fd >= RV_MAX_SOCKETS || !g_rv_sockets[fd].in_use) return rt_string_from_cstr("");
    struct rv_tcp_socket *s = &g_rv_sockets[fd];
    int timeout = 0;
    while (rv_tcp_rx_available(fd) == 0U && s->state == RV_TCP_ESTABLISHED && timeout < 50000) {
        rv_vnet_poll();
        timeout++;
        rv_vnet_delay();
    }
    uint32_t avail = rv_tcp_rx_available(fd);
    if (avail == 0U) return rt_string_from_cstr("");
    char line[256];
    uint32_t copied = 0;
    while (copied + 1U < sizeof(line) && s->rx_tail != s->rx_head) {
        uint8_t byte = s->rxbuf[s->rx_tail];
        s->rx_tail = (s->rx_tail + 1U) % RV_TCP_RXBUF_SIZE;
        if (byte == '\n') break;
        if (byte == '\r') continue;
        line[copied++] = (char)byte;
    }
    line[copied] = 0;
    return rt_string_from_cstr(line);
}

