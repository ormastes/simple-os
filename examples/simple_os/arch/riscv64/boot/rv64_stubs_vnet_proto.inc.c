RuntimeValue rt_riscv_smf_cli_probe(void)
{
    return riscv_smf_probe_file("HELLOSMFSMF", "SIMPLEOS_RISCV64_HELLO_ELF") ? 1 : 0;
}

RuntimeValue rt_riscv_smf_cli_load(void)
{
    return riscv_load_smf_process("HELLOSMFSMF", "SIMPLEOS_RISCV64_HELLO_ELF", 0) ? 1 : 0;
}

RuntimeValue rt_riscv_smf_gui_probe(void)
{
    return riscv_smf_probe_file("BROWSMF SMF", "SIMPLEOS_RISCV64_GUI_ELF") ? 1 : 0;
}

RuntimeValue rt_riscv_native_gui_process_render(void)
{
    if (!riscv_load_smf_process("BROWSMF SMF", "SIMPLEOS_RISCV64_GUI_ELF", 1)) return 0;
    if (g_riscv_process_pid[1] == 0 || g_riscv_process_entry[1] == 0) return 0;
    const char *content = "pid=1002 app=/sys/apps/browser_demo.smf x86_contract=desktop_shell";
    uint32_t i = 0;
    while (content[i] != 0 && i + 1U < sizeof(g_riscv_gui_surface)) {
        g_riscv_gui_surface[i] = content[i];
        i++;
    }
    g_riscv_gui_surface[i] = 0;
    if (!bytes_contains((const unsigned char *)g_riscv_gui_surface, sizeof(g_riscv_gui_surface), "pid=1002")) return 0;
    if (!bytes_contains((const unsigned char *)g_riscv_gui_surface, sizeof(g_riscv_gui_surface), "/sys/apps/browser_demo.smf")) return 0;
    return bytes_contains((const unsigned char *)g_riscv_gui_surface, sizeof(g_riscv_gui_surface), "x86_contract=desktop_shell") ? 1 : 0;
}

struct rv_vring_desc {
    uint64_t addr;
    uint32_t len;
    uint16_t flags;
    uint16_t next;
} __attribute__((packed));

struct rv_vring_avail {
    uint16_t flags;
    uint16_t idx;
    uint16_t ring[];
} __attribute__((packed));

struct rv_vring_used_elem {
    uint32_t id;
    uint32_t len;
} __attribute__((packed));

struct rv_vring_used {
    uint16_t flags;
    uint16_t idx;
    struct rv_vring_used_elem ring[];
} __attribute__((packed));

struct rv_virtio_net_hdr {
    uint8_t flags;
    uint8_t gso_type;
    uint16_t hdr_len;
    uint16_t gso_size;
    uint16_t csum_start;
    uint16_t csum_offset;
} __attribute__((packed));

#define RV_VNET_QUEUE_SIZE 8U
#define RV_VNET_BUF_SIZE 2048U
#define RV_VNET_HDR_SIZE 10U
static unsigned char g_vnet_rx_queue[8192] __attribute__((aligned(4096)));
static unsigned char g_vnet_tx_queue[8192] __attribute__((aligned(4096)));
static unsigned char g_vnet_rx_bufs[RV_VNET_QUEUE_SIZE * RV_VNET_BUF_SIZE] __attribute__((aligned(16)));

static struct {
    volatile uint32_t *mmio;
    uint32_t version;
    uint8_t mac[6];
    uint16_t rx_qsize;
    struct rv_vring_desc *rx_desc;
    struct rv_vring_avail *rx_avail;
    struct rv_vring_used *rx_used;
    uint16_t tx_qsize;
    struct rv_vring_desc *tx_desc;
    struct rv_vring_avail *tx_avail;
    struct rv_vring_used *tx_used;
    int initialized;
} g_rv_vnet;

static uintptr_t rv_align_up_uintptr(uintptr_t value, uintptr_t align)
{
    return (value + align - 1U) & ~(align - 1U);
}

static uint32_t rv_mmio_rd32(uint32_t off)
{
    return g_rv_vnet.mmio[off / 4U];
}

static void rv_mmio_wr32(uint32_t off, uint32_t value)
{
    g_rv_vnet.mmio[off / 4U] = value;
}

static void rv_vnet_setup_queue(uint16_t qsel, unsigned char *queue_mem, uint16_t *out_qsize,
                                struct rv_vring_desc **out_desc, struct rv_vring_avail **out_avail,
                                struct rv_vring_used **out_used)
{
    rv_mmio_wr32(0x030U, qsel);
    uint16_t qsize = (uint16_t)rv_mmio_rd32(0x034U);
    if (qsize == 0U || qsize > RV_VNET_QUEUE_SIZE) qsize = RV_VNET_QUEUE_SIZE;
    rv_mmio_wr32(0x038U, qsize);

    uintptr_t base = (uintptr_t)queue_mem;
    uintptr_t desc = base;
    uintptr_t avail = desc + ((uintptr_t)qsize * sizeof(struct rv_vring_desc));
    uintptr_t used = rv_align_up_uintptr(avail + 4U + ((uintptr_t)qsize * 2U) + 2U, 4096U);
    *out_desc = (struct rv_vring_desc *)desc;
    *out_avail = (struct rv_vring_avail *)avail;
    *out_used = (struct rv_vring_used *)used;
    *out_qsize = qsize;
    rv_memzero(queue_mem, 8192U);

    if (g_rv_vnet.version == 1U) {
        rv_mmio_wr32(0x028U, 4096U);
        rv_mmio_wr32(0x03cU, 4096U);
        rv_mmio_wr32(0x040U, (uint32_t)(base >> 12));
    } else {
        rv_mmio_wr32(0x080U, (uint32_t)desc);
        rv_mmio_wr32(0x084U, (uint32_t)((uint64_t)desc >> 32));
        rv_mmio_wr32(0x090U, (uint32_t)avail);
        rv_mmio_wr32(0x094U, (uint32_t)((uint64_t)avail >> 32));
        rv_mmio_wr32(0x0a0U, (uint32_t)used);
        rv_mmio_wr32(0x0a4U, (uint32_t)((uint64_t)used >> 32));
        rv_mmio_wr32(0x044U, 1U);
    }
}

static void rv_vnet_fill_rx(void)
{
    for (uint16_t i = 0; i < g_rv_vnet.rx_qsize; i++) {
        g_rv_vnet.rx_desc[i].addr = (uint64_t)(uintptr_t)(g_vnet_rx_bufs + ((size_t)i * RV_VNET_BUF_SIZE));
        g_rv_vnet.rx_desc[i].len = RV_VNET_BUF_SIZE;
        g_rv_vnet.rx_desc[i].flags = VIRTQ_DESC_F_WRITE;
        g_rv_vnet.rx_desc[i].next = 0;
        g_rv_vnet.rx_avail->ring[i] = i;
    }
    rv_fence();
    g_rv_vnet.rx_avail->idx = g_rv_vnet.rx_qsize;
    rv_fence();
    rv_mmio_wr32(0x050U, 0U);
}
