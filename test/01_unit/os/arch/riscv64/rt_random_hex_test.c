/* Host unit test for kernel/arch/riscv64/boot/rv64_entropy.c:{rt_random_bytes,rt_random_hex}.
 *
 * Compile with the exact function bodies extracted from rv64_entropy.c:
 *   awk '/^int64_t (rt_random_bytes|rt_random_hex)\(/,/^}/' kernel/arch/riscv64/boot/rv64_entropy.c > /tmp/rv64_entropy_fn.c
 *   clang -O2 -Wall -Wextra -I/tmp test/01_unit/os/arch/riscv64/rt_random_hex_test.c -o /tmp/rv64_rt_random_hex_test
 *   /tmp/rv64_rt_random_hex_test
 */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

static int g_entropy_ok = 1;
static int g_entropy_calls = 0;
static int g_fill_calls = 0;
static uint64_t g_last_fill_count = 0;
static int g_str_calls = 0;
static char g_last_str[4097];

static void reset_state(void) {
    g_entropy_ok = 1;
    g_entropy_calls = 0;
    g_fill_calls = 0;
    g_last_fill_count = 0;
    g_str_calls = 0;
    memset(g_last_str, 0, sizeof(g_last_str));
}

int simpleos_entropy_read(uint8_t *out, uint64_t count) {
    g_entropy_calls++;
    if (!g_entropy_ok) {
        if (count > 0) out[0] = 0xDE;
        return 0;
    }
    for (uint64_t i = 0; i < count; i++) {
        out[i] = (uint8_t)((i * 17U + 0xABU) & 0xFFU);
    }
    return 1;
}

int64_t rt_entropy_fill(uint64_t count) {
    g_fill_calls++;
    g_last_fill_count = count;
    return (int64_t)16;
}

int64_t rt_string_new(int64_t data, int64_t len) {
    g_str_calls++;
    if (len < 0 || (size_t)len >= sizeof(g_last_str)) return 3;
    memcpy(g_last_str, (const char *)(uintptr_t)data, (size_t)len);
    g_last_str[len] = 0;
    return (int64_t)1;
}

#include "rv64_entropy_fn.c"

static int is_lower_hex(const char *s, size_t n) {
    if (strlen(s) != n) return 0;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return 0;
    }
    return 1;
}

int main(void) {
    /* 1. rt_random_hex: len <= 0 or len > 2048 fail closed without entropy calls. */
    reset_state();
    if (rt_random_hex(0) != 3 || g_entropy_calls != 0 || g_str_calls != 0) return 1;
    reset_state();
    if (rt_random_hex(-1) != 3 || g_entropy_calls != 0 || g_str_calls != 0) return 2;
    reset_state();
    if (rt_random_hex(2049) != 3 || g_entropy_calls != 0 || g_str_calls != 0) return 3;

    /* 2. rt_random_hex: valid length emits 2*len lowercase hex chars via rt_string_new. */
    reset_state();
    if (rt_random_hex(16) != 1 || g_entropy_calls != 1 || g_str_calls != 1) return 4;
    if (!is_lower_hex(g_last_str, 32)) return 5;
    if (strcmp(g_last_str, "abbccddeef00112233445566778899aa") != 0) return 6;

    /* 3. rt_random_hex: entropy failure returns nil (3) and skips rt_string_new. */
    reset_state();
    g_entropy_ok = 0;
    if (rt_random_hex(8) != 3 || g_entropy_calls != 1 || g_str_calls != 0) return 7;

    /* 4. rt_random_bytes: non-int (3) and negative tagged int fail closed. */
    reset_state();
    if (rt_random_bytes(3) != 3 || g_fill_calls != 0) return 8;
    reset_state();
    if (rt_random_bytes(-8) != 3 || g_fill_calls != 0) return 9;

    /* 5. rt_random_bytes: positive tagged int forwards decoded byte count. */
    reset_state();
    if (rt_random_bytes(16 << 3) != 16 || g_fill_calls != 1 || g_last_fill_count != 16) return 10;

    printf("PASS rv64 rt_random_hex_test\n");
    return 0;
}
