RuntimeValue rt_riscv_fs_exec_malformed_selftest(void)
{
    if (!rt_riscv_fs_exec_probe()) return 0;
    uint64_t ignored = 0;
    uint64_t *clean_root = rv64_fs_address_space();
    if (!clean_root || !rv64_fs_map_user_elf(clean_root, g_rv64_fs_exec_file_size, &ignored)) return 0;
    for (uint32_t i = 0; i < sizeof(g_rv64_fs_exec_elf); i++)
        g_rv64_fs_exec_elf_backup[i] = g_rv64_fs_exec_elf[i];
    const uint32_t identity_offsets[] = {4U, 5U, 6U, 16U, 18U, 20U, 52U};
    for (uint32_t i = 0; i < sizeof(identity_offsets) / sizeof(identity_offsets[0]); i++) {
        uint32_t at = identity_offsets[i];
        g_rv64_fs_exec_elf[at] ^= 0x7fU;
        if (rv64_fs_elf_header_valid(g_rv64_fs_exec_elf)) return 0;
        memcpy(g_rv64_fs_exec_elf, g_rv64_fs_exec_elf_backup, sizeof(g_rv64_fs_exec_elf));
    }
    uint64_t original_phoff = rv64_elf_u64(g_rv64_fs_exec_elf + 32U);
    uint16_t phentsize = rd16(g_rv64_fs_exec_elf + 54U), phnum = rd16(g_rv64_fs_exec_elf + 56U);
    unsigned char *first = 0, *second = 0;
    for (uint16_t i = 0; i < phnum; i++) {
        unsigned char *ph = g_rv64_fs_exec_elf + original_phoff + (uint64_t)i * phentsize;
        if (rd32(ph) == 1U) { if (!first) first = ph; else if (!second) second = ph; }
    }
    if (!first || !second) return 0;
    rv64_elf_put_u64(g_rv64_fs_exec_elf + 32U, ~(uint64_t)0);
    if (rv64_fs_map_user_elf(rv64_fs_address_space(), g_rv64_fs_exec_file_size, &ignored)) return 0;
    memcpy(g_rv64_fs_exec_elf, g_rv64_fs_exec_elf_backup, sizeof(g_rv64_fs_exec_elf));
    /* Locate afresh after restore; pointers above referred to the same base. */
    first = second = 0;
    for (uint16_t i = 0; i < phnum; i++) {
        unsigned char *ph = g_rv64_fs_exec_elf + original_phoff + (uint64_t)i * phentsize;
        if (rd32(ph) == 1U) { if (!first) first = ph; else if (!second) second = ph; }
    }
    rv64_elf_put_u64(first + 40U, 0U);
    if (rv64_fs_map_user_elf(rv64_fs_address_space(), g_rv64_fs_exec_file_size, &ignored)) return 0;
    memcpy(g_rv64_fs_exec_elf, g_rv64_fs_exec_elf_backup, sizeof(g_rv64_fs_exec_elf));
    /* Reject W+X independently of the segment's original permissions. */
    for (uint16_t i = 0; i < phnum; i++) {
        unsigned char *ph = g_rv64_fs_exec_elf + original_phoff + (uint64_t)i * phentsize;
        if (rd32(ph) == 1U) { first = ph; break; }
    }
    rv64_elf_put_u32(first + 4U, rd32(first + 4U) | 3U);
    if (rv64_fs_map_user_elf(rv64_fs_address_space(), g_rv64_fs_exec_file_size, &ignored)) return 0;
    memcpy(g_rv64_fs_exec_elf, g_rv64_fs_exec_elf_backup, sizeof(g_rv64_fs_exec_elf));
    rv64_elf_put_u64(g_rv64_fs_exec_elf + 24U, 0U);
    if (rv64_fs_map_user_elf(rv64_fs_address_space(), g_rv64_fs_exec_file_size, &ignored)) return 0;
    memcpy(g_rv64_fs_exec_elf, g_rv64_fs_exec_elf_backup, sizeof(g_rv64_fs_exec_elf));
    for (uint16_t i = 0; i < phnum; i++) {
        unsigned char *ph = g_rv64_fs_exec_elf + original_phoff + (uint64_t)i * phentsize;
        if (rd32(ph) == 1U) { rv64_elf_put_u64(ph + 48U, 3U); break; }
    }
    if (rv64_fs_map_user_elf(rv64_fs_address_space(), g_rv64_fs_exec_file_size, &ignored)) return 0;
    memcpy(g_rv64_fs_exec_elf, g_rv64_fs_exec_elf_backup, sizeof(g_rv64_fs_exec_elf));
    first = second = 0;
    for (uint16_t i = 0; i < phnum; i++) {
        unsigned char *ph = g_rv64_fs_exec_elf + original_phoff + (uint64_t)i * phentsize;
        if (rd32(ph) == 1U) { if (!first) first = ph; else if (!second) second = ph; }
    }
    rv64_elf_put_u64(second + 16U, rv64_elf_u64(first + 16U));
    rv64_elf_put_u64(second + 48U, 1U);
    if (rv64_fs_map_user_elf(rv64_fs_address_space(), g_rv64_fs_exec_file_size, &ignored)) return 0;
    memcpy(g_rv64_fs_exec_elf, g_rv64_fs_exec_elf_backup, sizeof(g_rv64_fs_exec_elf));
    for (uint16_t i = 0; i < phnum; i++) {
        unsigned char *ph = g_rv64_fs_exec_elf + original_phoff + (uint64_t)i * phentsize;
        if (rd32(ph) == 1U) { rv64_elf_put_u64(ph + 16U, 0x80000000ULL); break; }
    }
    rv64_elf_put_u64(g_rv64_fs_exec_elf + 24U, 0x80000000ULL);
    if (rv64_fs_map_user_elf(rv64_fs_address_space(), g_rv64_fs_exec_file_size, &ignored)) return 0;
    memcpy(g_rv64_fs_exec_elf, g_rv64_fs_exec_elf_backup, sizeof(g_rv64_fs_exec_elf));
    for (uint16_t i = 0; i < phnum; i++) {
        unsigned char *ph = g_rv64_fs_exec_elf + original_phoff + (uint64_t)i * phentsize;
        if (rd32(ph) == 1U) { rv64_elf_put_u64(ph + 16U, UART_BASE); break; }
    }
    rv64_elf_put_u64(g_rv64_fs_exec_elf + 24U, UART_BASE);
    if (rv64_fs_map_user_elf(rv64_fs_address_space(), g_rv64_fs_exec_file_size, &ignored)) return 0;
    memcpy(g_rv64_fs_exec_elf, g_rv64_fs_exec_elf_backup, sizeof(g_rv64_fs_exec_elf));
    uint64_t *leaf_root = rv64_fs_address_space();
    if (!leaf_root) return 0;
    leaf_root[0] = rv64_pt_pte(0, 1U | 2U | 8U);
    if (rv64_pt_map_4k(leaf_root, 0x1000U,
                       (uint64_t)(uintptr_t)g_rv64_fs_exec_stack, 16U | 2U)) return 0;
    return 1;
}

RuntimeValue rt_riscv_fs_exec_privilege_selftest(void)
{
    uint64_t *root = rv64_fs_address_space();
    if (!root || !rv64_pt_map_4k(root, 0x40000000ULL,
            (uint64_t)(uintptr_t)g_rv64_fs_exec_stack, 16U | 2U | 4U)) return 0;
    uint64_t probe_pa = (uint64_t)(uintptr_t)rv64_fs_exec_user_write_probe;
    uint64_t probe_va = 0x50000000ULL + (probe_pa & 0xfffU);
    if (!rv64_pt_map_4k(root, 0x50000000ULL, probe_pa & ~0xfffULL,
                        16U | 2U | 8U)) return 0;
    uint64_t satp = (8ULL << 60) | ((uint64_t)(uintptr_t)root >> 12);
    g_rv64_fs_exec_status = -1;
    g_rv64_fs_exec_trap_cause = 0;
    g_rv64_fs_exec_trap_sepc = 0;
    g_rv64_fs_exec_trap_stval = 0;
    g_rv64_fs_active_generation = 0;
    g_rv64_fs_active_token = 0x5256363450524f42ULL;
    g_rv64_fs_task_state = 1;
    uint64_t satp_before, stvec_before, sscratch_before, sstatus_before, sepc_before;
    uint64_t saved_gp, saved_tp;
    __asm__ volatile("mv %0, gp" : "=r"(saved_gp));
    __asm__ volatile("mv %0, tp" : "=r"(saved_tp));
    __asm__ volatile("csrr %0, satp" : "=r"(satp_before));
    __asm__ volatile("csrr %0, stvec" : "=r"(stvec_before));
    __asm__ volatile("csrr %0, sscratch" : "=r"(sscratch_before));
    __asm__ volatile("csrr %0, sstatus" : "=r"(sstatus_before));
    __asm__ volatile("csrr %0, sepc" : "=r"(sepc_before));
    __asm__ volatile("fence.i" ::: "memory");
    rv64_fs_exec_enter(probe_va, 0x40001000ULL, satp);
    uint64_t satp_after, stvec_after, sscratch_after, sstatus_after, sepc_after;
    uint64_t gp_after, tp_after;
    __asm__ volatile("mv %0, gp" : "=r"(gp_after));
    __asm__ volatile("mv %0, tp" : "=r"(tp_after));
    __asm__ volatile("csrr %0, satp" : "=r"(satp_after));
    __asm__ volatile("csrr %0, stvec" : "=r"(stvec_after));
    __asm__ volatile("csrr %0, sscratch" : "=r"(sscratch_after));
    __asm__ volatile("csrr %0, sstatus" : "=r"(sstatus_after));
    __asm__ volatile("csrr %0, sepc" : "=r"(sepc_after));
    uint64_t fault_va = 0x50000000ULL +
        ((uint64_t)(uintptr_t)rv64_fs_exec_user_write_fault & 0xfffU);
    int valid = g_rv64_fs_exec_trap_cause == 15U && g_rv64_fs_exec_trap_sepc == fault_va &&
        g_rv64_fs_exec_trap_stval == 0x80200000ULL && satp_after == satp_before &&
        stvec_after == stvec_before && sscratch_after == sscratch_before &&
        sstatus_after == sstatus_before && sepc_after == sepc_before &&
        gp_after == saved_gp && tp_after == saved_tp && g_rv64_fs_task_state == 2U &&
        g_rv64_fs_completed_generation == 0 &&
        g_rv64_fs_completed_token == 0x5256363450524f42ULL;
    g_rv64_fs_task_state = 0;
    g_rv64_fs_completed_generation = 0;
    g_rv64_fs_completed_token = 0;
    return valid;
}

RuntimeValue rt_riscv_fs_reaped_generation(void)
{
    return (RuntimeValue)g_rv64_fs_reaped_generation;
}

RuntimeValue rt_riscv_fs_reap_auth_ok(void)
{
    return (RuntimeValue)g_rv64_fs_reap_auth_ok;
}

RuntimeValue rt_riscv_fs_last_trap_cause(void)
{
    return (RuntimeValue)g_rv64_fs_exec_trap_cause;
}
RuntimeValue rt_riscv_fs_last_trap_sepc(void) { return (RuntimeValue)g_rv64_fs_exec_trap_sepc; }
RuntimeValue rt_riscv_fs_last_trap_stval(void) { return (RuntimeValue)g_rv64_fs_exec_trap_stval; }

static int rv64_fs_reap(uint64_t generation, uint64_t token, int64_t *status)
{
    if (g_rv64_fs_task_state != 2U || g_rv64_fs_completed_generation != generation ||
        g_rv64_fs_completed_token != token || g_rv64_fs_reaped_generation == generation) return 0;
    *status = g_rv64_fs_exec_status;
    g_rv64_fs_task_state = 0;
    g_rv64_fs_completed_generation = 0;
    g_rv64_fs_completed_token = 0;
    g_rv64_fs_reaped_generation = generation;
    return 1;
}

RuntimeValue rt_riscv_fs_exec_run(void)
{
    if (g_rv64_fs_task_state != 0U) return (RuntimeValue)-1;
    if (!rt_riscv_fs_exec_probe()) return (RuntimeValue)-1;
    uint64_t *root = rv64_fs_address_space();
    uint64_t entry = 0;
    if (!root || !rv64_fs_map_user_elf(root, g_rv64_fs_exec_file_size, &entry)) return (RuntimeValue)-1;
    uint64_t satp = (8ULL << 60) | ((uint64_t)(uintptr_t)root >> 12);
    uint64_t generation = ++g_rv64_fs_task_generation;
    uint64_t token = generation ^ 0x525636345441534bULL;
    g_rv64_fs_active_generation = generation;
    g_rv64_fs_active_token = token;
    g_rv64_fs_task_state = 1;
    g_rv64_fs_exec_status = -1;
    g_rv64_fs_exec_trap_cause = 0;
    __asm__ volatile("fence.i" ::: "memory");
    rv64_fs_exec_enter(entry, 0x40001000ULL, satp);
    int64_t status = -1;
    g_rv64_fs_reap_auth_ok = 0;
    if (rv64_fs_reap(generation, token ^ 1U, &status)) return (RuntimeValue)-1;
    if (!rv64_fs_reap(generation, token, &status)) return (RuntimeValue)-1;
    int64_t duplicate_status = -1;
    if (rv64_fs_reap(generation, token, &duplicate_status)) return (RuntimeValue)-1;
    g_rv64_fs_reap_auth_ok = 1;
    return (RuntimeValue)status;
}

/* ---- Lane BR64: in-guest Simple toolchain staging gate --------------------
 * Probes the REAL riscv64-unknown-simpleos `simple` interpreter ELF staged by
 * scripts/os/fsexec_mkimg_simple.spl at the FAT32 root (/FSEXEC.ELF, aliased
 * /usr/bin/simple) plus its /hello.spl source. Validates ELF magic,
 * ELFCLASS64, EM_RISCV (243) and reports e_entry, proving the on-board
 * OpenSBI -> kernel -> virtio-blk -> FAT32 path can locate and read the
 * cross-built toolchain binary. */
static uint32_t g_simple_tool_size;
static uint32_t g_simple_tool_entry_lo;
static uint32_t g_simple_tool_entry_hi;

static int riscv_probe_root_elf(const char *name11)
{
    Fat32Probe fat;
    if (!fat32_probe_bpb(&fat)) return 0;
    uint32_t file_size = 0;
    uint32_t cluster = fat32_find_entry_cluster(&fat, fat.root_cluster, name11, 0, &file_size);
    if (cluster < 2U || file_size == 0) return 0;
    if (!fat32_read_first_sector(&fat, cluster)) return 0;
    const unsigned char *e = sector_data();
    if (e[0] != 0x7f || e[1] != 'E' || e[2] != 'L' || e[3] != 'F') return 0;
    if (e[4] != 2) return 0;                    /* ELFCLASS64 */
    if (e[18] != 243 || e[19] != 0) return 0;   /* e_machine == EM_RISCV */
    g_simple_tool_size = file_size;
    g_simple_tool_entry_lo = rd32(e + 24);
    g_simple_tool_entry_hi = rd32(e + 28);
    return 1;
}

RuntimeValue rt_riscv_simple_tool_probe(void)
{
    return riscv_probe_root_elf("FSEXEC  ELF") ? 1 : 0;
}

RuntimeValue rt_riscv_simple_tool_size(void)
{
    return (RuntimeValue)g_simple_tool_size;
}

RuntimeValue rt_riscv_simple_tool_entry_hi20(void)
{
    /* entry >> 12 keeps the value in comfortable i64 print range */
    uint64_t entry = ((uint64_t)g_simple_tool_entry_hi << 32) | g_simple_tool_entry_lo;
    return (RuntimeValue)(entry >> 12);
}

RuntimeValue rt_riscv_simple_hello_probe(void)
{
    Fat32Probe fat;
    if (!fat32_probe_bpb(&fat)) return 0;
    uint32_t file_size = 0;
    uint32_t cluster = fat32_find_entry_cluster(&fat, fat.root_cluster, "HELLO   SPL", 0, &file_size);
    if (cluster < 2U || file_size == 0) return 0;
    if (!fat32_read_first_sector(&fat, cluster)) return 0;
    const unsigned char *b = sector_data();
    const char *want = "hello from simple on simpleos";
    uint32_t wl = 0;
    while (want[wl]) wl++;
    for (uint32_t i = 0; i + wl < 512U; i++) {
        uint32_t ok = 1;
        for (uint32_t j = 0; j < wl; j++) {
            if (b[i + j] != (unsigned char)want[j]) { ok = 0; break; }
        }
        if (ok) return 1;
    }
    return 0;
}

/* Interned string-literal ctor: codegen emits rt_string_new_literal for every
 * multi-byte literal (hosted interns by data ptr for perf). The freestanding
 * kernel has no intern table, so forward to rt_string_new — functionally
 * identical (a fresh heap string per call). Matches the riscv32 stub.
 * The compiler may store one literal in many places and then release each. */
RuntimeValue rt_string_new(RuntimeValue data, RuntimeValue len_val);
RuntimeValue rt_string_new_literal(RuntimeValue data, RuntimeValue len_val)
{
    return text_shared(rt_string_new(data, len_val));
}

/* 1 = the memory is free again, 0 = refused. A bump heap can take back its newest
 * block only: a text of this heap that ends where the next block would start, and
 * that nobody shares. The bytes are cleared, so a second release finds no text. Like
 * rv_alloc it needs one caller at a time; every trap ends the kernel
 * (boot_entry.c), so no handler allocates in between. */
int64_t rt_string_free(RuntimeValue value)
{
    uintptr_t at = (uintptr_t)value - TAG_HEAP - (uintptr_t)RV_HEAP_BASE;
    if ((at & 15U) || at < g_text_floor || at >= g_heap_off) return 0;
    RuntimeString *text = (RuntimeString *)DECODE_PTR(value);
    size_t size = 0;
    if (text->hdr.type != HEAP_STRING || text->len >= g_heap_off - at ||
        !rv_size_align16(sizeof(*text) + text->len + 1U, &size) || size != g_heap_off - at) return 0;
    rv_memzero(text, size);
    g_heap_off = at;
    return 1;
}

int64_t rt_string_unscoped(RuntimeValue value)
{
    return riscv_heap_string(value) ? 1 : 0;
}

int64_t rt_string_release_fresh(RuntimeValue value, int64_t unscoped)
{
    return unscoped == 1 ? rt_string_free(value) : 0;
}

/* Pure-Simple driver ABI adapters. Hardware ownership remains in the shared
 * driver modules; this capsule only exposes freestanding runtime primitives. */
RuntimeValue rt_volatile_read_u16(RuntimeValue addr)
{
    return (RuntimeValue)(uint64_t)*(volatile uint16_t *)(uintptr_t)(uint64_t)addr;
}

RuntimeValue rt_volatile_read_u32(RuntimeValue addr)
{
    return (RuntimeValue)(uint64_t)*(volatile uint32_t *)(uintptr_t)(uint64_t)addr;
}

RuntimeValue rt_volatile_write_u8(RuntimeValue addr, RuntimeValue value)
{
    *(volatile uint8_t *)(uintptr_t)(uint64_t)addr = (uint8_t)(uint64_t)value;
    return NIL_VALUE;
}

RuntimeValue rt_volatile_write_u16(RuntimeValue addr, RuntimeValue value)
{
    *(volatile uint16_t *)(uintptr_t)(uint64_t)addr = (uint16_t)(uint64_t)value;
    return NIL_VALUE;
}

RuntimeValue rt_volatile_write_u32(RuntimeValue addr, RuntimeValue value)
{
    *(volatile uint32_t *)(uintptr_t)(uint64_t)addr = (uint32_t)(uint64_t)value;
    return NIL_VALUE;
}

RuntimeValue rt_memory_barrier(void)
{
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    return NIL_VALUE;
}

void rt_eprintln_str(const uint8_t *ptr, uint64_t len)
{
    for (uint64_t i = 0; i < len; i++) serial_putchar((char)ptr[i]);
    serial_puts("\r\n");
}

RuntimeValue rt_byte_array_new(RuntimeValue capacity)
{
    return rt_array_new(capacity);
}

RuntimeValue rt_typed_bytes_u8_push(RuntimeValue array, RuntimeValue value)
{
    return rt_array_push(array, ENCODE_INT(((uint64_t)value) & 0xFFU)) ? TRUE_VALUE : FALSE_VALUE;
}

RuntimeValue rt_typed_words_u32_push(RuntimeValue array, RuntimeValue value)
{
    return rt_array_push(array, ENCODE_INT(DECODE_INT(value) & 0xFFFFFFFFULL)) ? TRUE_VALUE : FALSE_VALUE;
}

int8_t rt_typed_words_u64_push(RuntimeValue array, int64_t value)
{
    return rt_array_push(array, ENCODE_INT(value)) ? 1 : 0;
}

RuntimeValue rt_raw_u64_to_string(RuntimeValue raw)
{
    uint64_t value = (uint64_t)raw;
    char reversed[21];
    uint32_t count = 0;
    if (value == 0) return rt_string_new((RuntimeValue)(uintptr_t)"0", 1);
    while (value > 0) {
        reversed[count++] = (char)('0' + (value % 10U));
        value /= 10U;
    }
    char text[21];
    for (uint32_t i = 0; i < count; i++) text[i] = reversed[count - i - 1U];
    return rt_string_new((RuntimeValue)(uintptr_t)text, (RuntimeValue)count);
}

int64_t rt_pool_safepoint(void)
{
    return 0;
}

/* ---- riscv64_virtio_blk_adapter.spl providers -------------------------------
 * Thin wrappers over the existing virtio-blk MMIO driver in
 * arch/common/riscv_common.h (the same driver the rv64 fs-exec media lane
 * mounts with). No second driver instance: this TU owns g_blk_mmio. */
RuntimeValue rt_riscv64_virtio_blk_fat32_init(void)
{
    return (RuntimeValue)(virtio_blk_init() ? 0 : 1);
}

RuntimeValue rt_riscv64_virtio_blk_fat32_capacity_sectors(void)
{
    if (!g_blk_mmio && !virtio_blk_init()) return 0;
    /* virtio-mmio device config starts at 0x100; blk capacity is le64 sectors. */
    uint64_t lo = g_blk_mmio[0x100 / 4];
    uint64_t hi = g_blk_mmio[0x104 / 4];
    return (RuntimeValue)((hi << 32) | lo);
}

RuntimeValue rt_riscv64_virtio_blk_fat32_read_sector_bytes(RuntimeValue lba)
{
    RuntimeValue arr = rt_array_new((RuntimeValue)512);
    if (arr == NIL_VALUE) return NIL_VALUE;
    if ((uint64_t)lba > 0xffffffffULL || !virtio_blk_read_sector((uint32_t)lba)) return arr;
    const unsigned char *data = sector_data();
    for (int i = 0; i < 512; i++) {
        if (!rt_array_push(arr, ENCODE_INT(data[i]))) return NIL_VALUE;
    }
    return arr;
}

