/* Bare-metal arm64 payload for arm64_user_reclaim.shs: exercises
 * rt_arm64_user_frame_alloc/free, rt_arm64_user_as_create/pop_user_frame/destroy,
 * arena slot reuse beyond ARM64_UAS_MAX_SPACES (16), concurrent AS isolation,
 * EL1 kernel-window skipping, and active TTBR0_EL1 refusal under UEFI+Limine. */
#include <stdint.h>
#include <stddef.h>

typedef int64_t RuntimeValue;

#define ARM64_VM_WRITABLE   2U
#define ARM64_VM_USER       4U
#define ARM64_VM_NO_EXECUTE 32U
#define ARM64_MAIR_VALUE    0xFFULL
#define ARM64_TCR_VALUE     (16ULL | (3ULL << 12) | (1ULL << 10) | (1ULL << 8))
#define ARM64_USER_FRAME_FREE_MAGIC 0x4652454555465231ULL

extern uint64_t rt_arm64_user_frame_alloc(void);
extern int32_t rt_arm64_user_frame_free(uint64_t phys);
extern uint64_t rt_arm64_user_frame_in_use_count(void);
extern uint64_t rt_arm64_user_pool_free_bytes(void);
extern uint64_t rt_arm64_user_as_active_count(void);
extern RuntimeValue rt_arm64_user_as_create(void);
extern RuntimeValue rt_arm64_user_as_map_page(RuntimeValue root_val, RuntimeValue virt_val,
                                              RuntimeValue phys_val, RuntimeValue flags_val);
extern RuntimeValue rt_arm64_user_as_translate(RuntimeValue root_val, RuntimeValue virt_val);
extern uint64_t rt_arm64_user_as_pop_user_frame(uint64_t root);
extern int32_t rt_arm64_user_as_destroy(uint64_t root);
extern RuntimeValue rt_arm64_record_user_handoff_for_pid(RuntimeValue pid_val, RuntimeValue entry_val,
                                                         RuntimeValue sp_val, RuntimeValue root_val);
extern RuntimeValue rt_arm64_probe_recorded_user_handoff_for_pid(RuntimeValue pid_val);
extern uint64_t arm64_enter_user_virtual(uint64_t root, uint64_t entry,
                                         uint64_t sp, uint64_t mair, uint64_t tcr);

#define PL011_DR (*(volatile uint32_t *)(uintptr_t)0x09000000ULL)
#define PL011_FR (*(volatile uint32_t *)(uintptr_t)0x09000018ULL)

static void put_ch(char c)
{
    while (PL011_FR & (1u << 5)) {}
    PL011_DR = (uint32_t)(unsigned char)c;
}

static void put(const char *s)
{
    while (*s) put_ch(*s++);
}

static void put_u64(uint64_t v)
{
    char buf[21];
    int i = 0;
    if (v == 0) {
        put_ch('0');
        return;
    }
    while (v > 0) {
        buf[i++] = (char)('0' + (v % 10ULL));
        v /= 10ULL;
    }
    while (i-- > 0) put_ch(buf[i]);
}

static void power_off(void)
{
    register uint64_t off __asm__("x0") = 0x84000008ULL; /* PSCI SYSTEM_OFF */
    __asm__ volatile("hvc #0" : "+r"(off) : : "memory");
    for (;;) __asm__ volatile("wfe");
}

static void sync_icache(uint64_t addr, uint64_t len)
{
    uint64_t start = addr & ~63ULL;
    uint64_t end = (addr + len + 63ULL) & ~63ULL;
    for (uint64_t p = start; p < end; p += 64ULL) {
        __asm__ volatile("dc cvau, %0" : : "r"(p) : "memory");
    }
    __asm__ volatile("dsb ish" : : : "memory");
    for (uint64_t p = start; p < end; p += 64ULL) {
        __asm__ volatile("ic ivau, %0" : : "r"(p) : "memory");
    }
    __asm__ volatile("dsb ish\nisb" : : : "memory");
}

static void fill_page_pattern(uint64_t phys, uint64_t tag)
{
    volatile uint64_t *p = (volatile uint64_t *)(uintptr_t)phys;
    for (uint32_t i = 0; i < 512U; i++) p[i] = tag ^ (uint64_t)i;
}

static int page_is_zero(uint64_t phys)
{
    const volatile uint64_t *p = (const volatile uint64_t *)(uintptr_t)phys;
    for (uint32_t i = 0; i < 512U; i++) {
        if (p[i] != 0ULL) return 0;
    }
    return 1;
}

static void write_exit_stub(uint64_t code_phys, uint32_t exit_code)
{
    volatile uint32_t *c = (volatile uint32_t *)(uintptr_t)code_phys;
    c[0] = 0xD2800000U | ((exit_code & 0xFFFFU) << 5); /* mov x0, #exit_code */
    c[1] = 0xD2800008U;                                /* mov x8, #0 */
    c[2] = 0xD4000001U;                                /* svc #0 */
    c[3] = 0x14000000U;                                /* b . */
    sync_icache(code_phys, 16ULL);
}

static int check_frame_pool(uint64_t cap0)
{
    uint64_t f[8];
    for (int i = 0; i < 8; i++) {
        f[i] = rt_arm64_user_frame_alloc();
        if (!f[i]) return 0;
        fill_page_pattern(f[i], 0xCAFE000000000000ULL + (uint64_t)i);
    }
    /* Forge free-list magic in a live frame to prove double-free checks list membership. */
    ((volatile uint64_t *)(uintptr_t)f[3])[0] = ARM64_USER_FRAME_FREE_MAGIC;

    if (rt_arm64_user_frame_in_use_count() != 8ULL) return 0;
    if (rt_arm64_user_frame_free(f[2]) != 1) return 0;
    if (rt_arm64_user_frame_free(f[5]) != 1) return 0;
    if (rt_arm64_user_frame_free(f[3]) != 1) return 0;
    if (rt_arm64_user_frame_in_use_count() != 5ULL) return 0;

    /* Double-free must be rejected with 2 without altering counts. */
    if (rt_arm64_user_frame_free(f[2]) != 2) return 0;
    if (rt_arm64_user_frame_in_use_count() != 5ULL) return 0;

    /* Null, unaligned, and non-pool kernel addresses must return 0 (PMM-eligible). */
    if (rt_arm64_user_frame_free(0ULL) != 0) return 0;
    if (rt_arm64_user_frame_free(f[0] + 8ULL) != 0) return 0;
    if (rt_arm64_user_frame_free((uint64_t)(uintptr_t)&put_ch & ~4095ULL) != 0) return 0;

    /* Re-alloc 3 frames: must be zeroed and bring in_use back to 8. */
    uint64_t r[3];
    for (int i = 0; i < 3; i++) {
        r[i] = rt_arm64_user_frame_alloc();
        if (!r[i] || !page_is_zero(r[i])) return 0;
    }
    if (rt_arm64_user_frame_in_use_count() != 8ULL) return 0;

    /* Free all 8 frames in non-LIFO order and verify full high-water shrink. */
    uint64_t all[8] = { f[0], f[1], r[0], r[1], f[4], r[2], f[6], f[7] };
    int order[8] = { 3, 6, 1, 7, 0, 4, 2, 5 };
    for (int i = 0; i < 8; i++) {
        if (rt_arm64_user_frame_free(all[order[i]]) != 1) return 0;
    }
    if (rt_arm64_user_frame_in_use_count() != 0ULL) return 0;
    if (rt_arm64_user_pool_free_bytes() != cap0) return 0;
    return 1;
}

static int check_sequential_el0(uint64_t cap0)
{
    for (uint32_t i = 0; i < 24U; i++) {
        uint64_t pid = (uint64_t)i + 1ULL;
        uint64_t root = (uint64_t)rt_arm64_user_as_create();
        uint64_t code = rt_arm64_user_frame_alloc();
        uint64_t stack = rt_arm64_user_frame_alloc();
        if (!root || !code || !stack) {
            put("RECLAIM seq_alloc_fail i="); put_u64(i); put("\r\n");
            return 0;
        }
        write_exit_stub(code, 10U + i);
        if (!(uint64_t)rt_arm64_user_as_map_page((RuntimeValue)root, 0x1000,
                (RuntimeValue)code, ARM64_VM_USER) ||
            !(uint64_t)rt_arm64_user_as_map_page((RuntimeValue)root, 0x10000,
                (RuntimeValue)stack, ARM64_VM_USER | ARM64_VM_WRITABLE | ARM64_VM_NO_EXECUTE)) {
            return 0;
        }
        if ((int64_t)rt_arm64_record_user_handoff_for_pid(
                (RuntimeValue)pid, 0x1000, 0x10FF0, (RuntimeValue)root) != 1) {
            return 0;
        }
        if ((uint64_t)rt_arm64_probe_recorded_user_handoff_for_pid((RuntimeValue)pid) != 1ULL) {
            return 0;
        }
        uint64_t exit_code = arm64_enter_user_virtual(root, 0x1000, 0x10FF0,
                                                      ARM64_MAIR_VALUE, ARM64_TCR_VALUE);
        if (exit_code != (uint64_t)(10U + i)) {
            put("RECLAIM seq_exit_bad i="); put_u64(i); put(" got="); put_u64(exit_code); put("\r\n");
            return 0;
        }
        if (rt_arm64_user_as_destroy(root) != 1) return 0;
        if ((uint64_t)rt_arm64_probe_recorded_user_handoff_for_pid((RuntimeValue)pid) != 0ULL) return 0;
        if (rt_arm64_user_as_active_count() != 0ULL) return 0;
        if (rt_arm64_user_frame_in_use_count() != 0ULL) return 0;
        if (rt_arm64_user_pool_free_bytes() != cap0) return 0;
    }
    return 1;
}

static int check_concurrent_isolation_and_pop(uint64_t cap0)
{
    uint64_t a = (uint64_t)rt_arm64_user_as_create();
    uint64_t b = (uint64_t)rt_arm64_user_as_create();
    uint64_t code_a = rt_arm64_user_frame_alloc();
    uint64_t stack_a = rt_arm64_user_frame_alloc();
    uint64_t code_b = rt_arm64_user_frame_alloc();
    uint64_t stack_b = rt_arm64_user_frame_alloc();
    if (!a || !b || a == b || !code_a || !stack_a || !code_b || !stack_b) return 0;

    write_exit_stub(code_a, 11U);
    write_exit_stub(code_b, 42U);
    if (!(uint64_t)rt_arm64_user_as_map_page((RuntimeValue)a, 0x1000,
            (RuntimeValue)code_a, ARM64_VM_USER) ||
        !(uint64_t)rt_arm64_user_as_map_page((RuntimeValue)a, 0x10000,
            (RuntimeValue)stack_a, ARM64_VM_USER | ARM64_VM_WRITABLE | ARM64_VM_NO_EXECUTE) ||
        !(uint64_t)rt_arm64_user_as_map_page((RuntimeValue)b, 0x1000,
            (RuntimeValue)code_b, ARM64_VM_USER) ||
        !(uint64_t)rt_arm64_user_as_map_page((RuntimeValue)b, 0x10000,
            (RuntimeValue)stack_b, ARM64_VM_USER | ARM64_VM_WRITABLE | ARM64_VM_NO_EXECUTE)) {
        return 0;
    }

    if ((int64_t)rt_arm64_record_user_handoff_for_pid(101, 0x1000, 0x10FF0, (RuntimeValue)a) != 1) return 0;
    if ((int64_t)rt_arm64_record_user_handoff_for_pid(102, 0x1000, 0x10FF0, (RuntimeValue)b) != 1) return 0;
    if ((uint64_t)rt_arm64_probe_recorded_user_handoff_for_pid(101) != 1ULL) return 0;
    if ((uint64_t)rt_arm64_probe_recorded_user_handoff_for_pid(102) != 1ULL) return 0;

    /* Destroy a while b stays live (with EL1 kernel window mapped in b). */
    if (rt_arm64_user_as_destroy(a) != 1) return 0;
    if (rt_arm64_user_as_active_count() != 1ULL) return 0;
    if (rt_arm64_user_frame_in_use_count() != 2ULL) return 0;
    if ((uint64_t)rt_arm64_user_as_translate((RuntimeValue)b, 0x1000) != code_b) return 0;
    if ((uint64_t)rt_arm64_user_as_translate((RuntimeValue)b, 0x10000) != stack_b) return 0;

    uint64_t exit_b = arm64_enter_user_virtual(b, 0x1000, 0x10FF0,
                                               ARM64_MAIR_VALUE, ARM64_TCR_VALUE);
    if (exit_b != 42ULL) return 0;

    /* pop_user_frame must return ONLY the 2 EL0 leaves (never EL1 kernel window pages). */
    uint64_t p1 = rt_arm64_user_as_pop_user_frame(b);
    uint64_t p2 = rt_arm64_user_as_pop_user_frame(b);
    uint64_t p3 = rt_arm64_user_as_pop_user_frame(b);
    int pair_ok = ((p1 == code_b && p2 == stack_b) || (p1 == stack_b && p2 == code_b)) && p3 == 0ULL;
    if (!pair_ok) {
        put("RECLAIM pop_bad p1="); put_u64(p1); put(" p2="); put_u64(p2); put(" p3="); put_u64(p3); put("\r\n");
        return 0;
    }
    if (rt_arm64_user_frame_free(p1) != 1) return 0;
    if (rt_arm64_user_frame_free(p2) != 1) return 0;
    if (rt_arm64_user_as_destroy(b) != 1) return 0;
    if (rt_arm64_user_as_active_count() != 0ULL) return 0;
    if (rt_arm64_user_frame_in_use_count() != 0ULL) return 0;
    if (rt_arm64_user_pool_free_bytes() != cap0) return 0;
    return 1;
}

static int check_active_ttbr0_refusal(uint64_t cap0)
{
    uint64_t c = (uint64_t)rt_arm64_user_as_create();
    uint64_t frame = rt_arm64_user_frame_alloc();
    if (!c || !frame) return 0;
    if (!(uint64_t)rt_arm64_user_as_map_page((RuntimeValue)c, 0x1000,
            (RuntimeValue)frame, ARM64_VM_USER)) {
        return 0;
    }
    uint64_t saved_ttbr0 = 0;
    __asm__ volatile("mrs %0, ttbr0_el1" : "=r"(saved_ttbr0));
    __asm__ volatile("msr ttbr0_el1, %0\ndsb sy\nisb" : : "r"(c) : "memory");
    uint64_t popped = rt_arm64_user_as_pop_user_frame(c);
    int32_t destroyed = rt_arm64_user_as_destroy(c);
    uint64_t active_during = rt_arm64_user_as_active_count();
    __asm__ volatile("msr ttbr0_el1, %0\ndsb sy\nisb" : : "r"(saved_ttbr0) : "memory");
    if (popped != 0ULL || destroyed != 0 || active_during != 1ULL) return 0;

    if (rt_arm64_user_as_destroy(c) != 1) return 0;
    if (rt_arm64_user_as_active_count() != 0ULL) return 0;
    if (rt_arm64_user_frame_in_use_count() != 0ULL) return 0;
    if (rt_arm64_user_pool_free_bytes() != cap0) return 0;
    return 1;
}

void spl_start(void)
{
    uint64_t cap0 = rt_arm64_user_pool_free_bytes();
    put("RECLAIM start cap=");
    put_u64(cap0);
    put("\r\n");

    put(cap0 >= 4096ULL * 16ULL ? "RECLAIM cap ok\r\n" : "RECLAIM cap bad\r\n");
    put(check_frame_pool(cap0) ? "RECLAIM pool ok\r\n" : "RECLAIM pool bad\r\n");
    put(check_sequential_el0(cap0) ? "RECLAIM seq24 ok\r\n" : "RECLAIM seq24 bad\r\n");
    put(check_concurrent_isolation_and_pop(cap0) ? "RECLAIM concurrent ok\r\n" : "RECLAIM concurrent bad\r\n");
    put(check_active_ttbr0_refusal(cap0) ? "RECLAIM ttbr0_refuse ok\r\n" : "RECLAIM ttbr0_refuse bad\r\n");
    put("RECLAIM end\r\n");
    power_off();
}
