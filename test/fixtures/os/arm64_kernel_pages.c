/* The kernel's own pages inside a program's address space, tried for real.
 * One attempt per boot, because the kernel stops at an unexpected fault:
 *   PROBE_EXIT   a program runs and leaves; page pool and arenas stay in RAM;
 *                no byte of the kernel is read for a program; mmap has an end
 *   PROBE_JUMP   a program jumps into kernel code
 *   PROBE_WRITE  the kernel writes to its own code while translation is on
 *   PROBE_PROTECT a program asks for a page to become read-only
 *   PROBE_MOVE   a mapped page moves to another frame, then rt_invlpg
 *   PROBE_BIG    a program with 6 MiB of data runs on a stack page from
 *                rt_arm64_user_frame_alloc, beside a second program
 *   PROBE_FILE   an opened file keeps its contents, with truncate it loses them
 *                for every descriptor; no program
 *   PROBE_VALUES integers are read out of tagged values, nil as 0; no program
 * Built and judged by scripts/check/check-arm64-kernel-pages.shs. */
#include STUBS_FILE

#ifdef PROBE_PROTECT
/* PROBE_PROTECT tests that mprotect(12) itself answers -95 (EOPNOTSUPP)
 * rather than succeeding; admit only call 12 past the rights gate here. */
int64_t spl_syscall_admit(uint64_t id, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4)
{
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4;
    return id == 12 ? 0 : -1;
}
#endif

extern char _kernel_end[];

/* Reached by a program only if it may run kernel code. */
extern const unsigned char kernel_victim[], kernel_store[], user_begin[], user_end[];
extern void kernel_store_to(volatile uint32_t *target, uint32_t value);
__asm__(
    ".pushsection .text.kernel_pages,\"ax\"\n.balign 4\n"
    "kernel_victim:\nmov x0, #77\nmov x8, #0\nsvc #0\nb .\n"
    ".globl kernel_store_to\nkernel_store_to:\nkernel_store:\nstr w1, [x0]\ndsb sy\nret\n"
    ".popsection\n"
    ".pushsection .rodata.user,\"a\"\n.balign 4\nuser_begin:\n"
#ifdef PROBE_JUMP
    "ldr x9, 1f\nbr x9\n.balign 8\n1: .quad kernel_victim\n"
#elif defined(PROBE_PROTECT)
    /* mprotect(0x10000, 4096, PROT_READ); leaves with 7 for -95, with 8 for
     * success, with 9 for anything else. */
    "mov x0, #0x10000\nmov x1, #4096\nmov x2, #1\nmov x8, #12\nsvc #0\n"
    "mov x1, #9\nmov x2, #8\ncmp x0, #0\ncsel x1, x2, x1, eq\n"
    "mov x2, #7\ncmn x0, #95\ncsel x0, x2, x1, eq\nmov x8, #0\nsvc #0\nb .\n"
#elif defined(PROBE_BIG)
    /* Leaves with 7 when the last word of its data is 0 and can be written. */
    "ldr x9, 1f\nldr x0, [x9]\nadd x0, x0, #7\nstr x0, [x9]\nldr x0, [x9]\n"
    "mov x8, #0\nsvc #0\nb .\n.balign 8\n1: .quad 0x10601ff8\n"
#else
    "mov x0, #7\nmov x8, #0\nsvc #0\nb .\n"
#endif
    "user_end:\n.popsection\n");

static void say_address(const char *what, uint64_t value)
{
    serial_puts(what);
    serial_put_hex(value);
    serial_puts("\r\n");
}

static void power_off(void)
{
    register uint64_t off __asm__("x0") = 0x84000008U; /* PSCI SYSTEM_OFF */
    __asm__ volatile("hvc #0" : "+r"(off) : : "memory");
}

static uint64_t program_new(void)
{
    uint64_t root = rt_arm64_user_as_create();
    if (!root) return 0;
    uint64_t code = root + ARM64_UAS_TABLE_BYTES;
    arm64_zero_page(code);
    arm64_zero_page(code + 4096);
    __builtin_memcpy((void *)(uintptr_t)code, user_begin,
        (size_t)((uintptr_t)user_end - (uintptr_t)user_begin));
    arm64_sync_icache_range(code, 4096);
    if (!rt_arm64_user_as_map_page(root, 0x1000, code, ARM64_VM_USER) ||
        !rt_arm64_user_as_map_page(root, 0x10000, code + 4096,
            ARM64_VM_USER | ARM64_VM_WRITABLE | ARM64_VM_NO_EXECUTE)) return 0;
    rt_arm64_record_user_handoff(0x1000, 0x10ff0, root);
    return rt_arm64_probe_recorded_user_handoff() == 1 ? root : 0;
}

#ifdef PROBE_BIG
/* One segment of code at 0x10001000 and 6 MiB of zero-filled data after it. */
static RuntimeValue big_program(void)
{
    _Alignas(16) static uint8_t file[512];
    uint64_t *head = (uint64_t *)file;
    __builtin_memcpy(file, "\177ELF\2\1\1", 7);
    head[2] = 2 | 183 << 16 | 1ULL << 32;
    head[3] = 0x10001000;
    head[4] = 64;
    head[6] = 64ULL << 32 | 56ULL << 48;
    head[7] = 2;
    const uint64_t load[2][7] = {
        { 1 | 5ULL << 32, 256, 0x10001000, 0x10001000, 256, 256, 4096 },
        { 1 | 6ULL << 32, 0, 0x10002000, 0x10002000, 0, 0x600000, 4096 } };
    __builtin_memcpy(file + 64, load, sizeof load);
    __builtin_memcpy(file + 256, user_begin, (size_t)((uintptr_t)user_end - (uintptr_t)user_begin));
    RuntimeValue bytes = rt_byte_array_new_len(sizeof file);
    RuntimeArray *array = (RuntimeArray *)DECODE_PTR(bytes);
    for (unsigned i = 0; i < sizeof file; i++) array->items[i] = ENCODE_INT(file[i]);
    return bytes;
}

static void big_run(void)
{
    const uint64_t entry = 0x10001000, sp = 0x10ff0;
    uint64_t root = rt_arm64_user_as_create(), other = rt_arm64_user_as_create();
    uint64_t stack = rt_arm64_user_frame_alloc(), above = rt_arm64_user_frame_alloc();
    /* A launch starts the pool over; the stack pages stay out of it. */
    arm64_user_page_pool_off = arm64_user_pool_capacity() - 4096;
    uint64_t last = arm64_user_page_alloc();
    uint64_t top = EXPECTED_RAM_END - ARM64_USER_PAGE_POOL_BASE < ARM64_USER_PAGE_POOL_BYTES ?
        EXPECTED_RAM_END : ARM64_USER_PAGE_POOL_BASE + ARM64_USER_PAGE_POOL_BYTES;
    serial_puts(stack == top - 4096 && above == stack - 4096 && last == above - 4096 &&
        !arm64_user_page_alloc() && !rt_arm64_user_frame_alloc() ?
        "PAGES stack pages stay out of the pool\r\n" : "PAGES stack pages are in the pool\r\n");
    RuntimeValue bytes = big_program();
    /* What an earlier program left where the last word will be. */
    if (root) *(uint64_t *)(uintptr_t)(root + ARM64_UAS_TABLE_BYTES + 0x600ff8) = 1;
    rt_arm64_record_user_handoff(entry, sp, root);
    if (!root || !other || !rt_arm64_user_as_map_page(other, 0x1000, last, ARM64_VM_USER) ||
        rt_arm_stage_elf64_load_image(root + ARM64_UAS_TABLE_BYTES, bytes) <= 0 ||
        !rt_arm64_user_as_map_elf64(root, root + ARM64_UAS_TABLE_BYTES, bytes) ||
        !rt_arm64_user_as_map_page(root, 0x10000, stack,
            ARM64_VM_USER | ARM64_VM_WRITABLE | ARM64_VM_NO_EXECUTE) ||
        rt_arm64_probe_recorded_user_handoff() != 1) {
        serial_puts("PAGES big program could not be prepared\r\n");
        return;
    }
    uint64_t status = arm64_enter_user_virtual(root, entry, sp, ARM64_MAIR_VALUE, ARM64_TCR_VALUE);
    serial_puts("PAGES big program left with ");
    serial_put_dec((int64_t)status);
    serial_puts(rt_arm64_user_as_translate(other, 0x1000) == last ?
        "\r\nPAGES the other program's table is whole\r\n" : "\r\nPAGES the other program's table is damaged\r\n");
}
#endif

#ifdef PROBE_FILE
int64_t spl_shim_file_path_authorize(uint64_t operation, uint64_t path, uint64_t length,
                                     uint64_t flags, uint64_t out, uint64_t room)
{
    (void)operation; (void)flags; (void)room;
    __builtin_memcpy((void *)(uintptr_t)out, (void *)(uintptr_t)path, length);
    ((char *)(uintptr_t)out)[length] = 0;
    return (int64_t)length;
}

static void file_run(void)
{
    const uint64_t path = (uintptr_t)"/F.O", make = SVC_O_RDWR | SVC_O_CREAT;
    int64_t first = arm64_svc_file_open(path, 4, make), ri = g_svc_fds[first].ram_index;
    __builtin_memcpy(g_svc_ram_files[ri].ram, "older", 5);
    g_svc_ram_files[ri].size = g_svc_fds[first].size = 5;
    int64_t second = arm64_svc_file_open(path, 4, make);
    int kept = first >= 3 && second > first && g_svc_fds[second].ram_index == ri && g_svc_fds[second].size == 5;
    int empty = 1;
    const uint64_t modes[2] = {make | SVC_O_TRUNC, SVC_O_RDWR | SVC_O_TRUNC};
    for (int i = 0; i < 2; i++) {
        __builtin_memcpy(g_svc_ram_files[ri].ram, "older", 5);
        g_svc_ram_files[ri].size = g_svc_fds[first].size = g_svc_fds[second].size = 5;
        int64_t third = arm64_svc_file_open(path, 4, modes[i]);
        empty = empty && third > second && g_svc_fds[third].ram_index == ri && !g_svc_ram_files[ri].size &&
            !g_svc_fds[first].size && !g_svc_fds[second].size && !g_svc_fds[third].size && !g_svc_ram_files[ri].ram[4];
    }
    /* The buffer is not a program's: -14 says that the access mode was accepted. */
    int64_t reader = arm64_svc_file_open(path, 4, 0), writer = arm64_svc_file_open(path, 4, SVC_O_WRONLY);
    int modes_kept = arm64_svc_file_write(reader, path, 1) == -9 && arm64_svc_file_ftruncate(reader, 1) == -9 &&
        arm64_svc_file_write(writer, path, 1) == -14 && arm64_svc_file_read(writer, path, 1) == -9 &&
        arm64_svc_file_write(second, path, 1) == -14 && arm64_svc_file_read(second, path, 1) == -14 &&
        arm64_svc_file_ftruncate(writer, 1) == 0 && arm64_svc_file_open(path, 4, SVC_O_CREAT | SVC_O_EXCL) == -17;
    serial_puts(modes_kept ? "PAGES files keep their access mode\r\n" : "PAGES a file lost its access mode\r\n");
    serial_puts(kept ? "PAGES open keeps the contents\r\n" : "PAGES open lost the contents\r\n");
    serial_puts(empty ? "PAGES truncate empties the file\r\n" : "PAGES truncate left the old contents\r\n");
}
#endif

void spl_start(void)
{
#ifdef PROBE_FILE
    file_run();
    power_off();
    return;
#endif
#ifdef PROBE_BIG
    big_run();
    power_off();
    return;
#endif
#ifdef PROBE_VALUES
    const int64_t top = ((int64_t)1 << 60) - 1;
    const struct { const char *name; int64_t value, want; } reads[] = {
        { "nil", (int64_t)NIL_VALUE, 0 },
        { "true", 11, 1 }, { "false", 19, 0 },
        { "0", 0, 0 }, { "3", 3 << 3, 3 }, { "-42", -42 * 8, -42 },
        { "largest", top * 8, top }, { "smallest", (-top - 1) * 8, -top - 1 },
        { "boxed", (int64_t)rt_value_u64((RuntimeValue)(top + 1)), top + 1 },
    };
    int wrong = 0;
    for (unsigned i = 0; i < sizeof reads / sizeof *reads; i++) {
        int64_t got = rt_value_as_int_wide(reads[i].value);
        if (got == reads[i].want) continue;
        wrong = 1;
        serial_puts("PAGES wrong value read for ");
        serial_puts(reads[i].name);
        serial_puts(": ");
        serial_put_dec(got);
        serial_puts("\r\n");
    }
    serial_puts(wrong ? "PAGES values were read wrong\r\n" : "PAGES values are read right\r\n");
    power_off();
    return;
#endif
    uint64_t root = program_new();
    if (!root) {
        serial_puts("PAGES program could not be prepared\r\n");
        power_off();
        return;
    }
#ifdef PROBE_MOVE
    /* The page and the table that maps it are both mapped, so translation stays
     * on throughout: switching it off could drop the old entry by itself. */
    uint64_t before = arm64_user_page_alloc(), after = arm64_user_page_alloc(), table = root;
    for (int shift = 39; shift > 12; shift -= 9)
        table = ((uint64_t *)(uintptr_t)table)[(0x20000ULL >> shift) & 511] & ARM64_PTE_OUTPUT_MASK;
    *(volatile uint64_t *)(uintptr_t)before = 1;
    *(volatile uint64_t *)(uintptr_t)after = 2;
    uint32_t kernel_data = ARM64_VM_WRITABLE | ARM64_VM_NO_EXECUTE;
    if (!before || !after || !rt_arm64_user_as_map_page(root, 0x20000, before, kernel_data) ||
        !rt_arm64_user_as_map_page(root, 0x30000, table, kernel_data)) {
        serial_puts("PAGES page to move could not be prepared\r\n");
        power_off();
        return;
    }
#endif
#if defined(PROBE_WRITE) || defined(PROBE_MOVE)
    uint64_t sctlr;
    __asm__ volatile("mrs %0, sctlr_el1" : "=r"(sctlr));
#ifdef PROBE_WRITE
    say_address("PAGES expect fault at ", (uintptr_t)kernel_store);
#endif
    /* The same registers arm64_enter_user_virtual loads. */
    __asm__ volatile("msr mair_el1, %0\nmsr tcr_el1, %1\nmsr ttbr0_el1, %2\ndsb sy\n"
        "tlbi vmalle1\ndsb sy\nisb\nmsr sctlr_el1, %3\nisb"
        : : "r"(ARM64_MAIR_VALUE), "r"(ARM64_TCR_VALUE), "r"(root), "r"(sctlr | 1ULL) : "memory");
#ifdef PROBE_MOVE
    volatile uint64_t *page = (volatile uint64_t *)0x20000, *entry = (volatile uint64_t *)0x30000 + 0x20;
    uint64_t first = *page;
    *entry = (*entry & ~ARM64_PTE_OUTPUT_MASK) | after;
    rt_invlpg(0x20000);
    uint64_t second = *page;
    __asm__ volatile("msr sctlr_el1, %0\nisb" : : "r"(sctlr) : "memory");
    serial_puts(first == 1 && second == 2 ? "PAGES moved page is seen\r\n" : "PAGES old page is still seen\r\n");
#else
    kernel_store_to((volatile uint32_t *)(uintptr_t)kernel_victim, 0xd503201fU);
    __asm__ volatile("msr sctlr_el1, %0\nisb" : : "r"(sctlr) : "memory");
    serial_puts(*(volatile uint32_t *)(uintptr_t)kernel_victim == 0xd503201fU ?
        "PAGES kernel code was written\r\n" : "PAGES write lost\r\n");
#endif
#else
#ifdef PROBE_JUMP
    say_address("PAGES expect fault at ", (uintptr_t)kernel_victim);
#endif
    /* The kernel's pages are mapped here too, but not for the program. Neither
     * byte is 0, which is the answer for a refused address. */
    int own = rt_copy_user_byte(0x1000) == *(const uint8_t *)user_begin;
    int kernels = rt_copy_user_byte((uintptr_t)kernel_victim) != 0;
    serial_puts(own ? "PAGES program byte is read\r\n" : "PAGES program byte is lost\r\n");
    serial_puts(kernels ? "PAGES kernel byte was read\r\n" : "PAGES kernel byte is refused\r\n");
    uint64_t status = arm64_enter_user_virtual(root, 0x1000, 0x10ff0,
                                               ARM64_MAIR_VALUE, ARM64_TCR_VALUE);
    serial_puts("PAGES program left with ");
    serial_put_dec((int64_t)status);
    serial_puts("\r\n");
    /* One page past the end of RAM must not be handed out, the last one must. */
    uint64_t first = arm64_user_page_alloc();
    uint64_t room = EXPECTED_RAM_END > first ? EXPECTED_RAM_END - first : 0;
    int bounded = root >= (uintptr_t)_kernel_end && first > root && room >= 8192;
    if (bounded && room < ARM64_USER_PAGE_POOL_BYTES) {
        arm64_user_page_pool_off = room - 4096;
        bounded = arm64_user_page_alloc() == EXPECTED_RAM_END - 4096 && !arm64_user_page_alloc();
    } else if (bounded) {
        arm64_user_page_pool_off = ARM64_USER_PAGE_POOL_BYTES - 4096;
        bounded = arm64_user_page_alloc() && !arm64_user_page_alloc();
    }
    serial_puts(bounded ? "PAGES pool ends inside RAM\r\n" : "PAGES pool runs past RAM\r\n");
    /* mmap hands out 0x20000000 up to 0x40000000, where the kernel's RAM starts. */
    arm64_recorded_user_root = root;
    arm64_user_page_pool_off = 0;
    int64_t start = arm64_user_mmap(1);
    arm64_user_heap_va = 0x40000000 - 4096;
    int64_t across = arm64_user_mmap(8192), last = arm64_user_mmap(4096), after = arm64_user_mmap(1);
    serial_puts(start == 0x20000000 ? "PAGES mmap starts above the program\r\n" : "PAGES mmap starts in the program\r\n");
    serial_puts(across == -12 && last == 0x40000000 - 4096 && after == -12 ?
        "PAGES mmap ends below the kernel\r\n" : "PAGES mmap runs into the kernel\r\n");
#endif
    power_off();
}
