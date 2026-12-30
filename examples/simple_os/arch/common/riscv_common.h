/* riscv_common.h — Width-independent helpers shared by riscv32 and riscv64
 * baremetal_stubs.c.
 *
 * Prerequisites (must be defined/declared by the including file before this
 * header is included):
 *   - RuntimeValue, HeapHeader, RuntimeString typedefs
 *   - ENCODE_PTR, DECODE_PTR, IS_HEAP, NIL_VALUE macros
 *   - HEAP_STRING, SIFIVE_TEST_BASE macros
 *   - VIRTIO_MMIO_BASE, VIRTIO_MMIO_STRIDE, VIRTIO_MMIO_SLOTS, VIRTIO_MAGIC,
 *     VIRTIO_DEV_BLK, VIRTQ_DESC_F_NEXT, VIRTQ_DESC_F_WRITE,
 *     VIRTIO_STATUS_* macros
 *   - rv_alloc() from baremetal_bump_heap.h (included before this header)
 *   - uart_putc() / uart_puts() from baremetal_16550_serial.h
 *   - Globals: g_heap[], g_heap_off, g_virtq[], g_dma[], g_riscv_file_buf[],
 *     g_riscv_process_arena[][], g_riscv_process_entry[], g_riscv_process_pid[],
 *     g_riscv_process_count, g_blk_mmio, g_last_used_idx
 *
 * Width-dependent functions kept per-arch (NOT here):
 *   - riscv_load_elf_process()  — ELF32 vs ELF64 header offsets differ
 *   - rt_string_new()           — zero-length guard differs between rv32/rv64
 *   - rt_riscv_smf_cli_probe/load, rt_riscv_smf_gui_probe — marker strings differ
 *   - rt_riscv_native_gui_process_render — content string differs
 *   - Any harden/canary, probe-store, _start functions
 */

#ifndef RISCV_COMMON_H
#define RISCV_COMMON_H

/* Forward declaration: arch-specific ELF loader (body in each per-arch file) */
static int riscv_load_elf_process(const unsigned char *elf, uint32_t elf_size,
                                   uint32_t slot, const char *marker);

/* --------------------------------------------------------------------------
 * Low-level memory / fence helpers
 * -------------------------------------------------------------------------- */

static void rv_memzero(void *ptr, uintptr_t len)
{
    volatile unsigned char *p = (volatile unsigned char *)ptr;
    uintptr_t wsize = sizeof(uintptr_t);
    uintptr_t wmask = wsize - 1U;
    if (len >= wsize) {
        while (((uintptr_t)p & wmask) != 0U) {
            *p++ = 0;
            len--;
        }
        while (len >= wsize) {
            *(volatile uintptr_t *)p = 0;
            p += wsize;
            len -= wsize;
        }
    }
    while (len > 0U) {
        *p++ = 0;
        len--;
    }
}

static void rv_fence(void)
{
    __asm__ volatile("fence rw, rw" ::: "memory");
}

/* --------------------------------------------------------------------------
 * Little-endian I/O helpers
 * -------------------------------------------------------------------------- */

static void le16(volatile unsigned char *p, uint16_t v)
{
    p[0] = (unsigned char)(v & 0xffU);
    p[1] = (unsigned char)((v >> 8) & 0xffU);
}

static void le32(volatile unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)(v & 0xffU);
    p[1] = (unsigned char)((v >> 8) & 0xffU);
    p[2] = (unsigned char)((v >> 16) & 0xffU);
    p[3] = (unsigned char)((v >> 24) & 0xffU);
}

static uint16_t rd16(const unsigned char *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t rd32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t rd64(const unsigned char *p)
{
    return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32);
}

static int mem_eq(const unsigned char *p, const char *s, uint32_t len)
{
    for (uint32_t i = 0; i < len; i++) {
        if (p[i] != (unsigned char)s[i]) return 0;
    }
    return 1;
}

/* --------------------------------------------------------------------------
 * VirtIO block device
 * -------------------------------------------------------------------------- */

static int virtio_blk_init(void)
{
    for (uint32_t slot = 0; slot < VIRTIO_MMIO_SLOTS; slot++) {
        volatile uint32_t *mmio = (volatile uint32_t *)(VIRTIO_MMIO_BASE + ((uintptr_t)slot * VIRTIO_MMIO_STRIDE));
        if (mmio[0x000 / 4] == VIRTIO_MAGIC && mmio[0x008 / 4] == VIRTIO_DEV_BLK) {
            g_blk_mmio = mmio;
            break;
        }
    }
    if (!g_blk_mmio) return 0;

    volatile uint32_t *mmio = g_blk_mmio;
    uint32_t version = mmio[0x004 / 4];
    rv_memzero(g_virtq, sizeof(g_virtq));
    mmio[0x070 / 4] = 0;
    mmio[0x070 / 4] = VIRTIO_STATUS_ACKNOWLEDGE;
    mmio[0x070 / 4] = VIRTIO_STATUS_ACKNOWLEDGE | VIRTIO_STATUS_DRIVER;
    mmio[0x024 / 4] = 0;
    mmio[0x020 / 4] = 0;
    mmio[0x070 / 4] = VIRTIO_STATUS_ACKNOWLEDGE | VIRTIO_STATUS_DRIVER | VIRTIO_STATUS_FEATURES_OK;
    if ((mmio[0x070 / 4] & VIRTIO_STATUS_FEATURES_OK) == 0) return 0;
    mmio[0x030 / 4] = 0;
    mmio[0x038 / 4] = 8;
    uintptr_t q = (uintptr_t)g_virtq;
    if (version == 1) {
        mmio[0x028 / 4] = 4096;
        mmio[0x03c / 4] = 4096;
        mmio[0x040 / 4] = (uint32_t)(q >> 12);
    } else {
        mmio[0x080 / 4] = (uint32_t)q;
        mmio[0x084 / 4] = (uint32_t)((uint64_t)q >> 32);
        mmio[0x090 / 4] = (uint32_t)(q + 2048U);
        mmio[0x094 / 4] = (uint32_t)((uint64_t)(q + 2048U) >> 32);
        mmio[0x0a0 / 4] = (uint32_t)(q + 4096U);
        mmio[0x0a4 / 4] = (uint32_t)((uint64_t)(q + 4096U) >> 32);
        mmio[0x044 / 4] = 1;
    }
    g_last_used_idx = 0;
    mmio[0x070 / 4] = VIRTIO_STATUS_ACKNOWLEDGE | VIRTIO_STATUS_DRIVER | VIRTIO_STATUS_FEATURES_OK | VIRTIO_STATUS_DRIVER_OK;
    rv_fence();
    return 1;
}

static int virtio_blk_read_sector(uint32_t lba)
{
    if (!g_blk_mmio && !virtio_blk_init()) return 0;
    rv_memzero(g_dma, sizeof(g_dma));
    uintptr_t dma = (uintptr_t)g_dma;
    le32(g_dma + 0, 0);
    le32(g_dma + 4, 0);
    le32(g_dma + 8, lba);
    le32(g_dma + 12, 0);
    g_dma[528] = 0xffU;

    volatile unsigned char *desc = (volatile unsigned char *)g_virtq;
    le32(desc + 0, (uint32_t)dma);
    le32(desc + 4, (uint32_t)((uint64_t)dma >> 32));
    le32(desc + 8, 16);
    le16(desc + 12, VIRTQ_DESC_F_NEXT);
    le16(desc + 14, 1);

    le32(desc + 16, (uint32_t)(dma + 16U));
    le32(desc + 20, (uint32_t)((uint64_t)(dma + 16U) >> 32));
    le32(desc + 24, 512);
    le16(desc + 28, VIRTQ_DESC_F_NEXT | VIRTQ_DESC_F_WRITE);
    le16(desc + 30, 2);

    le32(desc + 32, (uint32_t)(dma + 528U));
    le32(desc + 36, (uint32_t)((uint64_t)(dma + 528U) >> 32));
    le32(desc + 40, 1);
    le16(desc + 44, VIRTQ_DESC_F_WRITE);
    le16(desc + 46, 0);

    volatile uint16_t *avail = (volatile uint16_t *)(g_virtq + 2048U);
    volatile uint16_t *used = (volatile uint16_t *)(g_virtq + 4096U);
    uint16_t idx = avail[1];
    avail[2 + (idx % 8U)] = 0;
    rv_fence();
    avail[1] = (uint16_t)(idx + 1U);
    rv_fence();
    g_blk_mmio[0x050 / 4] = 0;
    rv_fence();
    for (uint32_t spin = 0; spin < 50000000U; spin++) {
        rv_fence();
        if (used[1] != g_last_used_idx) {
            g_last_used_idx = used[1];
            return g_dma[528] == 0;
        }
    }
    return 0;
}

/* --------------------------------------------------------------------------
 * FAT32 driver
 * -------------------------------------------------------------------------- */

typedef struct {
    uint32_t spc;
    uint32_t reserved;
    uint32_t fats;
    uint32_t fat_size;
    uint32_t root_cluster;
    uint32_t data_start;
    uint32_t data_clusters;
} Fat32Probe;

static unsigned char *sector_data(void)
{
    return g_dma + 16U;
}

static uint32_t fat_cluster_sector(const Fat32Probe *fat, uint32_t cluster)
{
    return fat->data_start + ((cluster - 2U) * fat->spc);
}

static int fat32_probe_bpb(Fat32Probe *fat)
{
    if (!virtio_blk_read_sector(0)) return 0;
    const unsigned char *b = sector_data();
    if (rd16(b + 11U) != 512U) return 0;
    fat->spc = b[13U];
    fat->reserved = rd16(b + 14U);
    fat->fats = b[16U];
    fat->fat_size = rd32(b + 36U);
    fat->root_cluster = rd32(b + 44U);
    if (fat->spc == 0 || fat->reserved == 0 || fat->fats == 0 || fat->fat_size == 0 || fat->root_cluster < 2U) return 0;
    fat->data_start = fat->reserved + (fat->fats * fat->fat_size);
    uint32_t total_sectors = rd16(b + 19U);
    if (total_sectors == 0U) total_sectors = rd32(b + 32U);
    if (total_sectors <= fat->data_start) return 0;
    fat->data_clusters = (total_sectors - fat->data_start) / fat->spc;
    if (fat->data_clusters == 0U) return 0;
    return 1;
}

static uint32_t fat32_next_cluster(const Fat32Probe *fat, uint32_t cluster)
{
    uint32_t fat_offset = cluster * 4U;
    uint32_t sector = fat->reserved + (fat_offset / 512U);
    uint32_t offset = fat_offset % 512U;
    if (!virtio_blk_read_sector(sector)) return 0x0fffffffu;
    return rd32(sector_data() + offset) & 0x0fffffffu;
}

static uint32_t fat32_find_entry_cluster(const Fat32Probe *fat, uint32_t dir_cluster, const char *name11, uint32_t want_dir, uint32_t *size_out)
{
    uint32_t cluster = dir_cluster;
    uint32_t hops = 0;
    while (cluster >= 2U && cluster < 0x0ffffff8U &&
           cluster - 2U < fat->data_clusters && hops++ < fat->data_clusters) {
        uint32_t first_sector = fat_cluster_sector(fat, cluster);
        for (uint32_t sec = 0; sec < fat->spc; sec++) {
            if (!virtio_blk_read_sector(first_sector + sec)) return 0;
            const unsigned char *data = sector_data();
            for (uint32_t off = 0; off < 512U; off += 32U) {
                const unsigned char *e = data + off;
                if (e[0] == 0x00U) return 0;
                if (e[0] == 0xe5U || e[11] == 0x0fU) continue;
                if (!mem_eq(e, name11, 11U)) continue;
                uint32_t is_dir = (e[11] & 0x10U) != 0;
                if (is_dir != want_dir) continue;
                if (size_out) *size_out = rd32(e + 28U);
                return ((uint32_t)rd16(e + 20U) << 16) | rd16(e + 26U);
            }
        }
        uint32_t next = fat32_next_cluster(fat, cluster);
        if (next >= 0x0ffffff8U) return 0;
        if (next < 2U || next >= 0x0ffffff0U || next - 2U >= fat->data_clusters) return 0;
        cluster = next;
    }
    return 0;
}

static int fat32_read_first_sector(const Fat32Probe *fat, uint32_t cluster)
{
    if (cluster < 2U || cluster >= 0x0ffffff8U) return 0;
    return virtio_blk_read_sector(fat_cluster_sector(fat, cluster));
}

static int sector_contains(const char *needle)
{
    uint32_t len = 0;
    while (needle[len]) len++;
    if (len == 0 || len >= 512U) return 0;
    for (uint32_t i = 16; i + len < 528U; i++) {
        uint32_t ok = 1;
        for (uint32_t j = 0; j < len; j++) {
            if (g_dma[i + j] != (unsigned char)needle[j]) {
                ok = 0;
                break;
            }
        }
        if (ok) return 1;
    }
    return 0;
}

static uint32_t fat32_find_sys_apps_file(const Fat32Probe *fat, const char *name11, uint32_t *size_out)
{
    uint32_t sys_cluster = fat32_find_entry_cluster(fat, fat->root_cluster, "SYS        ", 1, 0);
    if (sys_cluster < 2U) return 0;
    uint32_t apps_cluster = fat32_find_entry_cluster(fat, sys_cluster, "APPS       ", 1, 0);
    if (apps_cluster < 2U) return 0;
    return fat32_find_entry_cluster(fat, apps_cluster, name11, 0, size_out);
}

static void fat32_serial_name83(const unsigned char *entry)
{
    uint32_t base_end = 8U;
    uint32_t ext_end = 11U;
    while (base_end > 0U && entry[base_end - 1U] == ' ') base_end--;
    while (ext_end > 8U && entry[ext_end - 1U] == ' ') ext_end--;
    for (uint32_t i = 0; i < base_end; ++i) uart_putc((char)entry[i]);
    if (ext_end > 8U) {
        uart_putc('.');
        for (uint32_t i = 8U; i < ext_end; ++i) uart_putc((char)entry[i]);
    }
}

RuntimeValue rt_riscv_fs_ls_sys_apps(void)
{
    Fat32Probe fat;
    if (!fat32_probe_bpb(&fat)) return 0;
    uint32_t sys = fat32_find_entry_cluster(
        &fat, fat.root_cluster, "SYS        ", 1, 0);
    if (sys < 2U) return 0;
    uint32_t apps = fat32_find_entry_cluster(&fat, sys, "APPS       ", 1, 0);
    if (apps < 2U) return 0;

    const char begin[] = "FS_LS_BEGIN path=/SYS/APPS\n";
    for (uint32_t i = 0; begin[i]; ++i) uart_putc(begin[i]);
    uint32_t cluster = apps;
    uint32_t entries = 0;
    uint32_t cluster_budget = 128U;
    while (cluster >= 2U && cluster < 0x0ffffff8U && cluster_budget-- > 0U) {
        uint32_t first = fat_cluster_sector(&fat, cluster);
        for (uint32_t sec = 0; sec < fat.spc; ++sec) {
            if (!virtio_blk_read_sector(first + sec)) return 0;
            const unsigned char *data = sector_data();
            for (uint32_t off = 0; off < 512U; off += 32U) {
                const unsigned char *e = data + off;
                if (e[0] == 0x00U) goto listing_complete;
                if (e[0] == 0xe5U || e[11] == 0x0fU ||
                    (e[11] & 0x08U) != 0U || e[0] == '.') continue;
                const char prefix[] = "FS_LS_ENTRY name=";
                for (uint32_t i = 0; prefix[i]; ++i) uart_putc(prefix[i]);
                fat32_serial_name83(e);
                uart_putc('\n');
                entries++;
                if (entries >= 256U) goto listing_complete;
            }
        }
        cluster = fat32_next_cluster(&fat, cluster);
    }
    if (cluster_budget == 0U && cluster < 0x0ffffff8U) return 0;
listing_complete:
    if (entries == 0U) return 0;
    const char end[] = "FS_LS_END status=pass\n";
    for (uint32_t i = 0; end[i]; ++i) uart_putc(end[i]);
    return 1;
}

static uint32_t fat32_read_file_into(const Fat32Probe *fat, uint32_t cluster, uint32_t file_size, unsigned char *out, uint32_t cap)
{
    if (cluster < 2U || file_size == 0 || file_size > cap) return 0;
    uint32_t copied = 0;
    uint32_t cur = cluster;
    while (cur >= 2U && cur < 0x0ffffff8U && copied < file_size) {
        uint32_t first_sector = fat_cluster_sector(fat, cur);
        for (uint32_t sec = 0; sec < fat->spc && copied < file_size; sec++) {
            if (!virtio_blk_read_sector(first_sector + sec)) return 0;
            const unsigned char *src = sector_data();
            for (uint32_t i = 0; i < 512U && copied < file_size; i++) {
                out[copied++] = src[i];
            }
        }
        if (copied >= file_size) break;
        cur = fat32_next_cluster(fat, cur);
    }
    return copied;
}

RuntimeValue rt_qemu_nonce_echo(void)
{
    static const char name11[] = "QEMUNONCTXT";
    static const char prefix[] = "SIMPLEOS_QEMU_NONCE=";
    Fat32Probe fat;
    unsigned char nonce_bytes[128];
    uint32_t file_size = 0;
    uint32_t line_size = 0;
    if (!fat32_probe_bpb(&fat)) return 0;
    uint32_t cluster = fat32_find_entry_cluster(
        &fat, fat.root_cluster, name11, 0, &file_size);
    if (cluster < 2U || file_size <= sizeof(prefix) - 1U || file_size > 118U)
        return 0;
    if (fat32_read_file_into(&fat, cluster, file_size,
                             nonce_bytes, sizeof(nonce_bytes)) != file_size)
        return 0;
    for (uint32_t i = 0; i < sizeof(prefix) - 1U; ++i)
        if (nonce_bytes[i] != (unsigned char)prefix[i]) return 0;
    /* QEMUNONC.TXT is a fixed 118-byte FAT slot.  The per-run writer replaces
     * its first line and deliberately leaves the remainder NUL padded, so the
     * logical record ends at the first newline rather than at file_size. */
    for (uint32_t i = sizeof(prefix) - 1U; i < file_size; ++i) {
        if (nonce_bytes[i] == '\n') {
            line_size = i + 1U;
            break;
        }
    }
    if (line_size == 0U) return 0;
    for (uint32_t i = sizeof(prefix) - 1U; i + 1U < line_size; ++i) {
        unsigned char c = nonce_bytes[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '.' || c == '_' ||
              c == ':' || c == '-')) return 0;
    }
    for (uint32_t i = line_size; i < file_size; ++i)
        if (nonce_bytes[i] != 0U) return 0;
    for (uint32_t i = 0; i < line_size; ++i) uart_putc((char)nonce_bytes[i]);
    return 1;
}

/* --------------------------------------------------------------------------
 * SMF / ELF process helpers
 * -------------------------------------------------------------------------- */

static int bytes_contains(const unsigned char *data, uint32_t len, const char *needle)
{
    uint32_t n = 0;
    while (needle[n]) n++;
    if (n == 0 || n > len) return 0;
    for (uint32_t i = 0; i + n <= len; i++) {
        uint32_t ok = 1;
        for (uint32_t j = 0; j < n; j++) {
            if (data[i + j] != (unsigned char)needle[j]) {
                ok = 0;
                break;
            }
        }
        if (ok) return 1;
    }
    return 0;
}

static uint32_t riscv_unwrap_smf(const unsigned char *file, uint32_t file_size, const unsigned char **elf_out)
{
    if (file_size < 132U) return 0;
    const unsigned char *footer = file + file_size - 128U;
    if (!mem_eq(footer, "SMF", 3U) || footer[3] != 0) return 0;
    uint32_t payload_len = rd32(footer + 52U);
    if (payload_len == 0 || payload_len > file_size - 128U) return 0;
    *elf_out = file;
    return payload_len;
}

static int riscv_smf_probe_file(const char *name11, const char *marker)
{
    Fat32Probe fat;
    if (!fat32_probe_bpb(&fat)) return 0;
    uint32_t file_size = 0;
    uint32_t cluster = fat32_find_sys_apps_file(&fat, name11, &file_size);
    if (cluster < 2U || file_size == 0) return 0;
    if (!fat32_read_first_sector(&fat, cluster)) return 0;
    return sector_contains("SMF") && sector_contains(marker);
}

static int riscv_load_smf_process(const char *name11, const char *marker, uint32_t slot)
{
    Fat32Probe fat;
    if (!fat32_probe_bpb(&fat)) return 0;
    uint32_t file_size = 0;
    uint32_t cluster = fat32_find_sys_apps_file(&fat, name11, &file_size);
    if (cluster < 2U || file_size == 0 || file_size > sizeof(g_riscv_file_buf)) return 0;
    uint32_t read = fat32_read_file_into(&fat, cluster, file_size, g_riscv_file_buf, sizeof(g_riscv_file_buf));
    if (read != file_size) return 0;
    const unsigned char *elf = 0;
    uint32_t elf_size = riscv_unwrap_smf(g_riscv_file_buf, file_size, &elf);
    if (elf_size == 0) return 0;
    return riscv_load_elf_process(elf, elf_size, slot, marker);
}

/* --------------------------------------------------------------------------
 * Runtime API helpers
 * -------------------------------------------------------------------------- */

#ifdef SIMPLE_LLVM_CSTR_ABI
RuntimeValue serial_println(const char *value)
{
    if (value) uart_puts(value);
#else
#if __riscv_xlen == 64
static void rv64_serial_text(RuntimeValue value); /* rv64_llvm_text.inc.h */
#endif
RuntimeValue serial_println(RuntimeValue value)
{
#if __riscv_xlen == 64
    /* LLVM code passes a C string here, other code a tagged text. */
    rv64_serial_text(value);
#else
    if (IS_HEAP(value)) {
        RuntimeString *s = (RuntimeString *)DECODE_PTR(value);
        if (s && s->hdr.type == HEAP_STRING && s->len < 4096U) {
            for (uint32_t i = 0; i < s->len; i++) uart_putc(s->data[i]);
        }
    }
#endif
#endif
    uart_putc('\r');
    uart_putc('\n');
    return NIL_VALUE;
}

RuntimeValue rt_qemu_exit_success(void)
{
    *(volatile uint32_t *)SIFIVE_TEST_BASE = 0x5555U;
    return NIL_VALUE;
}

/* Text equality must compare CONTENT. A heap string (e.g. a file read back
 * from NVFS, unwrapped from Option<text>) vs a raw untagged char* literal
 * used to compare by address and was always "not equal". Port of the arm64
 * fix (arch/arm64/boot/baremetal_stubs.c rt_native_eq, bug 2026-08-11) with
 * the same safety rules: a raw word is only read as char* when the OTHER side
 * is a proven HEAP_STRING, small words are rejected, and the scan is bounded
 * by the heap string's own length plus its terminating NUL. */
static int riscv_plausible_raw_text(RuntimeValue raw);
static int riscv_text_eq_heap_vs_raw(const RuntimeString *s, RuntimeValue raw)
{
    if (!riscv_plausible_raw_text(raw)) return 0;
    const char *p = (const char *)(uintptr_t)raw;
    for (uint64_t i = 0; i < (uint64_t)s->len; i++) {
        if (p[i] == '\0' || p[i] != s->data[i]) return 0;
    }
    return p[s->len] == '\0';
}

/* A TAG_HEAP word is only dereferenced when it points inside the loaded kernel
 * image + bss/stack/heap (linker_riscv_common.ld: _start .. _kernel_end),
 * where every runtime object lives. Raw untagged integers that merely carry
 * the heap tag bit (e.g. 0x61) must not be read as headers. */
extern void _start(void);
extern char _kernel_end[];
static int riscv_plausible_heap_ref(RuntimeValue v)
{
    if (!IS_HEAP(v)) return 0;
    uintptr_t p = (uintptr_t)DECODE_PTR(v);
    return p >= (uintptr_t)_start && p <= (uintptr_t)_kernel_end - 16U; /* p + 16U can wrap */
}

/* Raw (untagged) char* literals live in the image's .rodata; anything outside
 * the image (small ints, MMIO addresses) is never read as text. */
static int riscv_plausible_raw_text(RuntimeValue raw)
{
    if (((uint64_t)raw & TAG_MASK) == TAG_HEAP) return 0;
    uintptr_t p = (uintptr_t)raw;
    return p >= (uintptr_t)_start && p < (uintptr_t)_kernel_end;
}

static const RuntimeString *riscv_heap_string(RuntimeValue v)
{
    if (!riscv_plausible_heap_ref(v)) return 0;
    const RuntimeString *s = (const RuntimeString *)DECODE_PTR(v);
    return (s && s->hdr.type == HEAP_STRING) ? s : 0;
}

RuntimeValue rt_native_eq(RuntimeValue a, RuntimeValue b)
{
    if (a == b) return 1;
    const RuntimeString *sa = riscv_heap_string(a);
    const RuntimeString *sb = riscv_heap_string(b);
    if (sa && sb) {
        if (sa->len != sb->len) return 0;
        for (uint64_t i = 0; i < (uint64_t)sa->len; i++) {
            if (sa->data[i] != sb->data[i]) return 0;
        }
        return 1;
    }
    if (sa && !IS_HEAP(b)) return riscv_text_eq_heap_vs_raw(sa, b) ? 1 : 0;
    if (sb && !IS_HEAP(a)) return riscv_text_eq_heap_vs_raw(sb, a) ? 1 : 0;
    if (!riscv_plausible_heap_ref(a) || !riscv_plausible_heap_ref(b)) return 0;
#if defined(HEAP_ENUM)
    /* Enums are heap objects here (rt_enum_new allocates per construction),
     * so `provider != ParserProviderV1.LegacyReference` compared two fresh
     * allocations by address and was always true. Compare structurally like
     * the hosted rt_core_enum_eq: same discriminant, compatible id (0 is the
     * untyped Result/Option lane), equal payload. */
    if (IS_HEAP(a) && IS_HEAP(b)) {
        const RuntimeEnum *ea = (const RuntimeEnum *)DECODE_PTR(a);
        const RuntimeEnum *eb = (const RuntimeEnum *)DECODE_PTR(b);
        if (ea && eb && ea->hdr.type == HEAP_ENUM && eb->hdr.type == HEAP_ENUM) {
            if (ea->discriminant != eb->discriminant) return 0;
            if (ea->enum_id != 0U && eb->enum_id != 0U && ea->enum_id != eb->enum_id) return 0;
            return rt_native_eq(ea->payload, eb->payload);
        }
    }
#endif
    return 0;
}

RuntimeValue rt_native_neq(RuntimeValue a, RuntimeValue b)
{
    return rt_native_eq(a, b) ? 0 : 1;
}

/* Representation-aware typed text equality, required by the MIR lowering of
 * statically typed String ==/!= (commit 060926039bc routes both through
 * rt_text_eq_any on every backend, replacing the old inline path). Without
 * this definition the freestanding riscv64/32 link dies with an undefined
 * symbol; every other freestanding lane now carries the same port.
 *
 * Semantics mirror the hosted implementation (runtime_native.c): nil sentinel
 * aware (nil == nil, nil vs any real string is NOT equal), heap-vs-raw via
 * riscv_text_eq_heap_vs_raw under the same plausibility guards as
 * rt_native_eq, and raw-vs-raw by bounded content compare — a bare "" literal
 * is an untagged char* global, so two distinct raw literals must never be
 * compared by address. The hosted twin additionally covers RtCoreString STR1
 * strings; no STR1 producer exists on this lane. */
static int riscv_text_eq_raw_raw(RuntimeValue left, RuntimeValue right)
{
    /* Equal addresses mean equal CONTENT only when the value is actually a
     * plausible raw string; two equal non-string words (small ints, equal
     * heap handles) must answer NOT-EQUAL here, matching the hosted twin's
     * rt_interp_cstr(int) -> NULL path (independent review 2026-11-05). */
    if (left == right && riscv_plausible_raw_text(left)) return 1;
    if (!riscv_plausible_raw_text(left) || !riscv_plausible_raw_text(right)) return 0;
    const char *a = (const char *)(uintptr_t)left;
    const char *b = (const char *)(uintptr_t)right;
    for (;;) {
        if (*a != *b) return 0;
        if (*a == '\0') return 1;
        a++;
        b++;
    }
}

RuntimeValue rt_text_eq_any(RuntimeValue left, RuntimeValue right)
{
    if (left == NIL_VALUE || right == NIL_VALUE) return left == right ? 1 : 0;
    const RuntimeString *sl = riscv_heap_string(left);
    const RuntimeString *sr = riscv_heap_string(right);
    if (sl || sr) {
        if (sl && sr) {
            if (sl->len != sr->len) return 0;
            for (uint64_t i = 0; i < (uint64_t)sl->len; i++) {
                if (sl->data[i] != sr->data[i]) return 0;
            }
            return 1;
        }
        if (sl) return riscv_text_eq_heap_vs_raw(sl, right) ? 1 : 0;
        return riscv_text_eq_heap_vs_raw(sr, left) ? 1 : 0;
    }
    return riscv_text_eq_raw_raw(left, right) ? 1 : 0;
}

/* --------------------------------------------------------------------------
 * NVFS probe (identical between rv32 and rv64)
 * -------------------------------------------------------------------------- */

RuntimeValue rt_riscv_nvfs_probe(void)
{
    Fat32Probe fat;
    if (!fat32_probe_bpb(&fat)) return 0;
    uint32_t sys_cluster = fat32_find_entry_cluster(&fat, fat.root_cluster, "SYS        ", 1, 0);
    if (sys_cluster < 2U) return 0;
    uint32_t file_size = 0;
    uint32_t nvfs_cluster = fat32_find_entry_cluster(&fat, sys_cluster, "NVFSVER TXT", 0, &file_size);
    if (nvfs_cluster < 2U || file_size == 0) return 0;
    if (!fat32_read_first_sector(&fat, nvfs_cluster)) return 0;
    const char needle[] = "nvfs-image-version=";
    for (uint32_t i = 16; i + sizeof(needle) - 1U < 528U; i++) {
        uint32_t ok = 1;
        for (uint32_t j = 0; j < sizeof(needle) - 1U; j++) {
            if (g_dma[i + j] != (unsigned char)needle[j]) {
                ok = 0;
                break;
            }
        }
        if (ok) return 1;
    }
    return 0;
}

#endif /* RISCV_COMMON_H */
