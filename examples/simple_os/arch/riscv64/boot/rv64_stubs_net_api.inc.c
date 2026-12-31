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
    rv_vnet_setup_queue(0U, g_vnet_rx_queue, &g_rv_vnet.rx_qsize, &g_rv_vnet.rx_desc, &g_rv_vnet.rx_avail, &g_rv_vnet.rx_used);
    rv_vnet_setup_queue(1U, g_vnet_tx_queue, &g_rv_vnet.tx_qsize, &g_rv_vnet.tx_desc, &g_rv_vnet.tx_avail, &g_rv_vnet.tx_used);
    rv_mmio_wr32(0x070U, VIRTIO_STATUS_ACKNOWLEDGE | VIRTIO_STATUS_DRIVER | VIRTIO_STATUS_FEATURES_OK | VIRTIO_STATUS_DRIVER_OK);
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
    return g_rv_vnet.initialized ? 0 : -19;
}

/* This file has no TCP. Only ssh_live_entry opens a port, and it links
 * kernel/arch/riscv64/boot/freestanding_runtime.c. Without these answers the seed's
 * linker would put in functions that return 0, which reads as success. */
#define RV_NET_NOT_AVAILABLE ENCODE_INT(-95)

int64_t rt_net_socket(int64_t proto) { (void)proto; return RV_NET_NOT_AVAILABLE; }
int64_t rt_net_bind(int64_t sock_fd, int64_t port_num) { (void)sock_fd; (void)port_num; return RV_NET_NOT_AVAILABLE; }
int64_t rt_net_listen(int64_t sock_fd, int64_t backlog) { (void)sock_fd; (void)backlog; return RV_NET_NOT_AVAILABLE; }
int64_t rt_net_accept(int64_t sock_fd) { (void)sock_fd; return RV_NET_NOT_AVAILABLE; }
int64_t rt_net_close(int64_t sock_fd) { (void)sock_fd; return RV_NET_NOT_AVAILABLE; }
int64_t rt_net_send_bytes(int64_t sock_fd, RuntimeValue data_rv) { (void)sock_fd; (void)data_rv; return RV_NET_NOT_AVAILABLE; }
RuntimeValue rt_net_recv_version_text(int64_t sock_fd) { (void)sock_fd; return rt_string_from_cstr(""); }
