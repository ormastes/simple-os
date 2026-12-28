#include <stdint.h>

extern uint64_t boot_pml4[512];

extern void serial_puts(const char *s);
extern int64_t rt_x86_tss_init(void);
extern uint64_t rt_x86_install_syscall_entry_raw(void);
extern int64_t simpleos_nvme_init(void);
extern int fat32_find_file(const char *name, uint32_t *out_cluster, uint32_t *out_size);
extern int fat32_read_file(const char *name, uint8_t *buf, uint32_t max_size,
                           uint32_t *bytes_read);
extern void rt_user_heap_init_returning(uint64_t base, uint64_t size);
extern int64_t rt_x86_exec_token_install(uint64_t task, uint64_t generation, uint64_t cr3);
extern int64_t rt_x86_exec_token_take_result(uint64_t task, uint64_t generation, uint64_t cr3);
extern int64_t rt_x86_ring3_exit_rc(void);
extern void rt_x86_enter_user_first(uint64_t rip, uint64_t rsp, uint64_t cs,
                                    uint64_t ss, uint64_t rflags, uint64_t cr3_phys);

int64_t spl_syscall_admit(uint64_t num, uint64_t a0, uint64_t a1,
                          uint64_t a2, uint64_t a3, uint64_t a4) {
    (void)num; (void)a0; (void)a1; (void)a2; (void)a3; (void)a4;
    return 0;
}

int64_t spl_shim_file_kernel_path_authorize(uint64_t op, uint64_t path_ptr,
                                            uint64_t path_len, uint64_t flags,
                                            uint64_t out, uint64_t cap) {
    (void)op; (void)flags;
    if (path_len == 0 || path_len > cap) return -22;
    const uint8_t *src = (const uint8_t *)(uintptr_t)path_ptr;
    uint8_t *dst = (uint8_t *)(uintptr_t)out;
    for (uint64_t i = 0; i < path_len; i++) dst[i] = src[i];
    return (int64_t)path_len;
}

static uint8_t elf_buf[262144];
static uint64_t user_pml4[512] __attribute__((aligned(4096)));
static uint64_t user_pdpt[512] __attribute__((aligned(4096)));
static uint64_t user_pd_code[512] __attribute__((aligned(4096)));
static uint64_t user_pt_code[512] __attribute__((aligned(4096)));
static uint64_t user_pd_stk[512] __attribute__((aligned(4096)));
static uint64_t user_pt_stk[512] __attribute__((aligned(4096)));
static uint64_t user_pd_heap[512] __attribute__((aligned(4096)));
static uint64_t user_pt_heap[512] __attribute__((aligned(4096)));

static uint8_t code_pages[32][4096] __attribute__((aligned(4096)));
static uint8_t stack_pages[4][4096] __attribute__((aligned(4096)));
static uint8_t heap_pages[16][4096] __attribute__((aligned(4096)));

static uint16_t rd16(const uint8_t *b, uint64_t off) {
    return (uint16_t)b[off] | ((uint16_t)b[off + 1] << 8);
}

static uint32_t rd32(const uint8_t *b, uint64_t off) {
    return (uint32_t)b[off] | ((uint32_t)b[off + 1] << 8) |
           ((uint32_t)b[off + 2] << 16) | ((uint32_t)b[off + 3] << 24);
}

static uint64_t rd64(const uint8_t *b, uint64_t off) {
    return (uint64_t)rd32(b, off) | ((uint64_t)rd32(b, off + 4) << 32);
}

static void zero_u64(uint64_t *p, uint64_t n) {
    for (uint64_t i = 0; i < n; i++) p[i] = 0;
}

static void put_dec(int64_t v) {
    char buf[24];
    int i = 0;
    uint64_t u;
    if (v < 0) {
        serial_puts("-");
        u = (uint64_t)(-(v + 1)) + 1u;
    } else {
        u = (uint64_t)v;
    }
    if (u == 0) { serial_puts("0"); return; }
    while (u > 0) { buf[i++] = (char)('0' + (u % 10u)); u /= 10u; }
    char out[24];
    int j = 0;
    while (i > 0) out[j++] = buf[--i];
    out[j] = '\0';
    serial_puts(out);
}

static void halt_forever(void) {
    for (;;) __asm__ __volatile__("cli; hlt");
}

void spl_start(void) {
    rt_x86_tss_init();
    rt_x86_install_syscall_entry_raw();

    if (simpleos_nvme_init() != 0) {
        serial_puts("[lcalls] BAD nvme init\r\n");
        halt_forever();
    }

    uint32_t cl = 0, fsz = 0, br = 0;
    if (fat32_find_file("/FSEXEC.ELF", &cl, &fsz) != 0 || fsz == 0 || fsz > sizeof(elf_buf)) {
        serial_puts("[lcalls] BAD find FSEXEC.ELF\r\n");
        halt_forever();
    }
    if (fat32_read_file("/FSEXEC.ELF", elf_buf, sizeof(elf_buf), &br) != 0 || br != fsz) {
        serial_puts("[lcalls] BAD read FSEXEC.ELF\r\n");
        halt_forever();
    }

    if (rd32(elf_buf, 0) != 0x464C457Fu || elf_buf[4] != 2) {
        serial_puts("[lcalls] BAD elf magic\r\n");
        halt_forever();
    }

    uint64_t e_entry = rd64(elf_buf, 24);
    uint64_t phoff = rd64(elf_buf, 32);
    uint16_t phentsize = rd16(elf_buf, 54);
    uint16_t phnum = rd16(elf_buf, 56);

    for (uint64_t i = 0; i < 512; i++) user_pml4[i] = boot_pml4[i];
    zero_u64(user_pdpt, 512);
    if (boot_pml4[1] & 1ULL) {
        const uint64_t *bp = (const uint64_t *)(uintptr_t)(boot_pml4[1] & 0x000FFFFFFFFFF000ULL);
        for (uint64_t i = 0; i < 512; i++) user_pdpt[i] = bp[i];
    }
    zero_u64(user_pd_code, 512);
    zero_u64(user_pt_code, 512);
    zero_u64(user_pd_stk, 512);
    zero_u64(user_pt_stk, 512);
    zero_u64(user_pd_heap, 512);
    zero_u64(user_pt_heap, 512);

    const uint64_t CODE_BASE = 0x8000000000ULL;
    uint64_t lo = ~0ULL, hi = 0;
    for (uint16_t i = 0; i < phnum; i++) {
        uint64_t ph = phoff + (uint64_t)i * phentsize;
        if (rd32(elf_buf, ph) != 1u) continue;
        uint64_t vaddr = rd64(elf_buf, ph + 16);
        uint64_t memsz = rd64(elf_buf, ph + 40);
        if (vaddr < lo) lo = vaddr;
        if (vaddr + memsz > hi) hi = vaddr + memsz;
    }
    if (lo < CODE_BASE || hi == 0 || ((hi + 4095ULL) & ~4095ULL) - (lo & ~4095ULL) > 32ULL * 4096ULL) {
        serial_puts("[lcalls] BAD elf layout\r\n");
        halt_forever();
    }

    uint64_t lo_page = lo & ~4095ULL;
    uint64_t hi_page = (hi + 4095ULL) & ~4095ULL;
    uint64_t page_idx = 0;
    for (uint64_t va = lo_page; va < hi_page; va += 4096ULL) {
        uint8_t *dst = code_pages[page_idx++];
        for (uint64_t z = 0; z < 4096; z++) dst[z] = 0;
        int writable = 0;
        for (uint16_t i = 0; i < phnum; i++) {
            uint64_t ph = phoff + (uint64_t)i * phentsize;
            if (rd32(elf_buf, ph) != 1u) continue;
            uint32_t flags = rd32(elf_buf, ph + 4);
            uint64_t foff = rd64(elf_buf, ph + 8);
            uint64_t sv = rd64(elf_buf, ph + 16);
            uint64_t fsz_s = rd64(elf_buf, ph + 32);
            uint64_t memsz_s = rd64(elf_buf, ph + 40);
            if (sv < va + 4096ULL && sv + memsz_s > va && (flags & 2u)) writable = 1;
            uint64_t cs = (va > sv) ? va : sv;
            uint64_t ce = (va + 4096ULL < sv + fsz_s) ? va + 4096ULL : sv + fsz_s;
            if (cs < ce) {
                uint64_t clen = ce - cs;
                uint64_t fp = foff + (cs - sv);
                uint64_t d_off = cs - va;
                for (uint64_t k = 0; k < clen; k++) dst[d_off + k] = elf_buf[fp + k];
            }
        }
        uint64_t pt_idx = (va >> 12) & 0x1FFULL;
        user_pt_code[pt_idx] = (uint64_t)(uintptr_t)dst | (writable ? 0x07ULL : 0x05ULL);
    }

    const uint64_t STACK_TOP = 0x8FFFE00000ULL;
    for (uint64_t i = 0; i < 4; i++) {
        for (uint64_t z = 0; z < 4096; z++) stack_pages[i][z] = 0;
        user_pt_stk[508 + i] = (uint64_t)(uintptr_t)stack_pages[i] | 0x07ULL;
    }

    const uint64_t HEAP_VA = 0x9000000000ULL;
    for (uint64_t i = 0; i < 16; i++) {
        for (uint64_t z = 0; z < 4096; z++) heap_pages[i][z] = 0;
        user_pt_heap[i] = (uint64_t)(uintptr_t)heap_pages[i] | 0x07ULL;
    }

    user_pd_code[0] = (uint64_t)(uintptr_t)user_pt_code | 0x07ULL;
    user_pdpt[0] = (uint64_t)(uintptr_t)user_pd_code | 0x07ULL;
    user_pd_stk[510] = (uint64_t)(uintptr_t)user_pt_stk | 0x07ULL;
    user_pdpt[63] = (uint64_t)(uintptr_t)user_pd_stk | 0x07ULL;
    user_pd_heap[0] = (uint64_t)(uintptr_t)user_pt_heap | 0x07ULL;
    user_pdpt[64] = (uint64_t)(uintptr_t)user_pd_heap | 0x07ULL;
    user_pml4[1] = (uint64_t)(uintptr_t)user_pdpt | 0x07ULL;

    rt_user_heap_init_returning(HEAP_VA, 16ULL * 4096ULL);
    uint64_t pml4_pa = (uint64_t)(uintptr_t)user_pml4;
    if (rt_x86_exec_token_install(1, 1, pml4_pa) != 1) {
        serial_puts("[lcalls] BAD token install\r\n");
        halt_forever();
    }

    rt_x86_enter_user_first(e_entry, STACK_TOP - 16ULL, 0x2b, 0x23, 0x2, pml4_pa);
    (void)rt_x86_exec_token_take_result(1, 1, pml4_pa);
    int64_t rc = rt_x86_ring3_exit_rc();
    serial_puts("[lcalls] exit rc=");
    put_dec(rc);
    serial_puts("\r\n[lcalls] all done\r\n");
    halt_forever();
}
