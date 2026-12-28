/* Host unit test for Zicbom-gated rt_riscv64_dcache_clean_range.
 *
 * Includes kernel/arch/riscv64/boot/rv64_cpu_primitives.inc.h directly with
 * RV64_DCACHE_TEST_HOOK so the real state machine, alignment math, and
 * overflow-safe cache-line loop run on the host under ASan + UBSan.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef long long spl_i64;
typedef unsigned long long spl_u64;

#define MAX_CLEAN_LOG 16

static spl_u64 g_clean_lines[MAX_CLEAN_LOG];
static spl_u64 g_clean_count = 0;
static spl_u64 g_fence_count = 0;

void rv64_dcache_test_on_clean(spl_u64 line) {
    if (g_clean_count < MAX_CLEAN_LOG) {
        g_clean_lines[g_clean_count] = line;
    }
    g_clean_count++;
}

void rv64_dcache_test_on_fence(void) {
    g_fence_count++;
}

#define RV64_DCACHE_TEST_HOOK 1
#include "dcache_slice.c"

static void reset_log(void) {
    for (int i = 0; i < MAX_CLEAN_LOG; i++) {
        g_clean_lines[i] = 0ULL;
    }
    g_clean_count = 0;
    g_fence_count = 0;
}

static void fail(const char *msg) {
    fprintf(stderr, "FAIL: %s\n", msg);
    exit(1);
}

static void check_eq_u64(const char *name, spl_u64 got, spl_u64 want) {
    if (got != want) {
        fprintf(stderr, "FAIL: %s: got 0x%llx, want 0x%llx\n", name, got, want);
        exit(1);
    }
}

int main(void) {
    /* 1. Safe default: Zicbom disabled -> zero cbo.clean, still fences. */
    check_eq_u64("default_disabled", (spl_u64)rt_riscv64_dcache_has_zicbom(), 0ULL);
    reset_log();
    rt_riscv64_dcache_clean_range(0x80001000ULL, 4096ULL);
    check_eq_u64("disabled_clean_count", g_clean_count, 0ULL);
    check_eq_u64("disabled_fence_count", g_fence_count, 1ULL);

    /* 2. Enable Zicbom: getter reflects state; non-zero normalizes to 1. */
    rt_riscv64_dcache_set_zicbom(42LL);
    check_eq_u64("enabled_flag", (spl_u64)rt_riscv64_dcache_has_zicbom(), 1ULL);

    /* 3. Zero size: no cbo.clean, still fences. */
    reset_log();
    rt_riscv64_dcache_clean_range(0x80001000ULL, 0ULL);
    check_eq_u64("zero_size_clean_count", g_clean_count, 0ULL);
    check_eq_u64("zero_size_fence_count", g_fence_count, 1ULL);

    /* 4. Exact single aligned line [0x1000, 0x1040). */
    reset_log();
    rt_riscv64_dcache_clean_range(0x1000ULL, 64ULL);
    check_eq_u64("single_aligned_count", g_clean_count, 1ULL);
    check_eq_u64("single_aligned_line0", g_clean_lines[0], 0x1000ULL);
    check_eq_u64("single_aligned_fence", g_fence_count, 1ULL);

    /* 5. Aligned + 1 byte crosses into second line [0x1000, 0x1041). */
    reset_log();
    rt_riscv64_dcache_clean_range(0x1000ULL, 65ULL);
    check_eq_u64("two_lines_count", g_clean_count, 2ULL);
    check_eq_u64("two_lines_0", g_clean_lines[0], 0x1000ULL);
    check_eq_u64("two_lines_1", g_clean_lines[1], 0x1040ULL);
    check_eq_u64("two_lines_fence", g_fence_count, 1ULL);

    /* 6. Last byte of a line stays on one line [0x103F, 0x1040). */
    reset_log();
    rt_riscv64_dcache_clean_range(0x103FULL, 1ULL);
    check_eq_u64("last_byte_count", g_clean_count, 1ULL);
    check_eq_u64("last_byte_0", g_clean_lines[0], 0x1000ULL);

    /* 7. Straddling line boundary [0x103F, 0x1041) cleans two lines. */
    reset_log();
    rt_riscv64_dcache_clean_range(0x103FULL, 2ULL);
    check_eq_u64("straddle_count", g_clean_count, 2ULL);
    check_eq_u64("straddle_0", g_clean_lines[0], 0x1000ULL);
    check_eq_u64("straddle_1", g_clean_lines[1], 0x1040ULL);

    /* 8. Unaligned 64-byte range [0x1020, 0x1060) cleans two lines. */
    reset_log();
    rt_riscv64_dcache_clean_range(0x1020ULL, 64ULL);
    check_eq_u64("unaligned64_count", g_clean_count, 2ULL);
    check_eq_u64("unaligned64_0", g_clean_lines[0], 0x1000ULL);
    check_eq_u64("unaligned64_1", g_clean_lines[1], 0x1040ULL);

    /* 9. Top-of-address-space exact last line: no wrap, 1 line. */
    reset_log();
    rt_riscv64_dcache_clean_range(0xFFFFFFFFFFFFFFC0ULL, 64ULL);
    check_eq_u64("top_exact_count", g_clean_count, 1ULL);
    check_eq_u64("top_exact_0", g_clean_lines[0], 0xFFFFFFFFFFFFFFC0ULL);
    check_eq_u64("top_exact_fence", g_fence_count, 1ULL);

    /* 10. Overflowing addr + size: clamps cleanly at last line, no wrap. */
    reset_log();
    rt_riscv64_dcache_clean_range(0xFFFFFFFFFFFFFFF0ULL, 0x20ULL);
    check_eq_u64("wrap_count", g_clean_count, 1ULL);
    check_eq_u64("wrap_0", g_clean_lines[0], 0xFFFFFFFFFFFFFFC0ULL);
    check_eq_u64("wrap_fence", g_fence_count, 1ULL);

    /* 11. Huge size near top: terminates at last line without looping. */
    reset_log();
    rt_riscv64_dcache_clean_range(0xFFFFFFFFFFFFFF80ULL, 0xFFFFFFFFFFFFFFFFULL);
    check_eq_u64("huge_count", g_clean_count, 2ULL);
    check_eq_u64("huge_0", g_clean_lines[0], 0xFFFFFFFFFFFFFF80ULL);
    check_eq_u64("huge_1", g_clean_lines[1], 0xFFFFFFFFFFFFFFC0ULL);
    check_eq_u64("huge_fence", g_fence_count, 1ULL);

    /* 12. Very last byte at UINT64_MAX: 1 line. */
    reset_log();
    rt_riscv64_dcache_clean_range(0xFFFFFFFFFFFFFFFFULL, 1ULL);
    check_eq_u64("uint64_max_count", g_clean_count, 1ULL);
    check_eq_u64("uint64_max_0", g_clean_lines[0], 0xFFFFFFFFFFFFFFC0ULL);

    /* 13. Disable Zicbom again: stops issuing cbo.clean, still fences. */
    rt_riscv64_dcache_set_zicbom(0LL);
    check_eq_u64("redisabled_flag", (spl_u64)rt_riscv64_dcache_has_zicbom(), 0ULL);
    reset_log();
    rt_riscv64_dcache_clean_range(0x80001000ULL, 4096ULL);
    check_eq_u64("redisabled_clean_count", g_clean_count, 0ULL);
    check_eq_u64("redisabled_fence_count", g_fence_count, 1ULL);

    if (0) fail("unreachable");
    printf("PASS: 13 rv64 dcache clean host checks\n");
    return 0;
}
