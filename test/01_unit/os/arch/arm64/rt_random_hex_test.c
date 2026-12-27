/* Host unit test for examples/simple_os/arch/arm64/boot/baremetal_stubs.c:
 * {simpleos_entropy_read, rt_random_bytes, rt_random_hex}.
 *
 * Compile with the exact function bodies extracted from baremetal_stubs.c:
 *   awk '/^(int simpleos_entropy_read|RuntimeValue rt_random_bytes|RuntimeValue rt_random_hex)\(/,/^}/' examples/simple_os/arch/arm64/boot/baremetal_stubs.c > /tmp/arm64_entropy_fn.c
 *   clang -O2 -Wall -Wextra -I/tmp test/01_unit/os/arch/arm64/rt_random_hex_test.c -o /tmp/arm64_rt_random_hex_test
 *   /tmp/arm64_rt_random_hex_test
 */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int64_t RuntimeValue;
#define TAG_MASK    0x7ULL
#define TAG_INT     0x0ULL
#define TAG_SPECIAL 0x3ULL
#define ENCODE_INT(v) ((RuntimeValue)(((uint64_t)(int64_t)(v) << 3) | TAG_INT))
#define IS_INT(v)     (((uint64_t)(v) & TAG_MASK) == TAG_INT)
#define NIL_VALUE     ((RuntimeValue)TAG_SPECIAL)

struct TrackedAlloc {
    uint8_t *ptr;
    size_t size;
    int nonzero_at_free;
};

static struct TrackedAlloc g_allocs[16];
static size_t g_alloc_count = 0;
static size_t g_free_count = 0;
static int g_rndr_mode = 0; /* 0 = normal, 1 = stuck word, 2 = fail on 2nd call */
static int g_rndr_calls = 0;
static int g_fill_calls = 0;
static uint64_t g_last_fill_count = 0;
static char g_last_str[256];

static void reset_state(void) {
    memset(g_allocs, 0, sizeof(g_allocs));
    g_alloc_count = 0;
    g_free_count = 0;
    g_rndr_mode = 0;
    g_rndr_calls = 0;
    g_fill_calls = 0;
    g_last_fill_count = 0;
    memset(g_last_str, 0, sizeof(g_last_str));
}

static void *test_malloc(size_t n) {
    uint8_t *p = (uint8_t *)malloc(n);
    if (!p) return NULL;
    memset(p, 0xA5, n); /* non-zero poison so wipes are proven even on failure */
    if (g_alloc_count < 16) {
        g_allocs[g_alloc_count].ptr = p;
        g_allocs[g_alloc_count].size = n;
        g_allocs[g_alloc_count].nonzero_at_free = -1;
        g_alloc_count++;
    }
    return p;
}

static void test_free(void *vp) {
    if (!vp) return;
    uint8_t *p = (uint8_t *)vp;
    for (size_t i = 0; i < g_alloc_count; i++) {
        if (g_allocs[i].ptr == p) {
            int nz = 0;
            for (size_t j = 0; j < g_allocs[i].size; j++) {
                if (p[j] != 0) nz++;
            }
            g_allocs[i].nonzero_at_free = nz;
            g_free_count++;
            break;
        }
    }
    free(vp);
}

static int _rndr_word(uint64_t *value) {
    g_rndr_calls++;
    if (g_rndr_mode == 1) {
        *value = 0x0123456789abcdefULL;
        return 1;
    }
    if (g_rndr_mode == 2 && g_rndr_calls >= 2) {
        return 0;
    }
    /* Deterministic non-repeating sequence matching x86_64 test for first 16 bytes:
     * i=0..15 -> (i * 17 + 0xAB) & 0xFF */
    uint64_t base = (g_rndr_calls >= 2) ? (uint64_t)(g_rndr_calls - 2) * 8ULL : 0ULL;
    uint64_t w = 0;
    if (g_rndr_calls == 1) {
        w = 0xdeadbeefcafebabeULL;
    } else {
        for (uint64_t k = 0; k < 8; k++) {
            uint64_t b = ((base + k) * 17ULL + 0xABULL) & 0xFFULL;
            w |= (b << (k * 8));
        }
    }
    *value = w;
    return 1;
}

static RuntimeValue rt_entropy_fill(uint64_t count) {
    g_fill_calls++;
    g_last_fill_count = count;
    return (RuntimeValue)16;
}

static RuntimeValue rt_string_from_cstr(const char *s) {
    size_t n = strlen(s);
    if (n >= sizeof(g_last_str)) return NIL_VALUE;
    memcpy(g_last_str, s, n + 1);
    return (RuntimeValue)1;
}

#define malloc test_malloc
#define free test_free
#include "arm64_entropy_fn.c"
#undef malloc
#undef free

static int is_lower_hex(const char *s, size_t n) {
    if (strlen(s) != n) return 0;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return 0;
    }
    return 1;
}

int main(void) {
    uint8_t buf[24];

    /* 1. simpleos_entropy_read: normal multi-word draw succeeds. */
    reset_state();
    memset(buf, 0xCC, sizeof(buf));
    if (!simpleos_entropy_read(buf, 16)) return 1;
    for (uint64_t i = 0; i < 16; i++) {
        if (buf[i] != (uint8_t)((i * 17U + 0xABU) & 0xFFU)) return 2;
    }

    /* 2. simpleos_entropy_read: stuck word fails and wipes out[0..count]. */
    reset_state();
    g_rndr_mode = 1;
    memset(buf, 0xCC, sizeof(buf));
    if (simpleos_entropy_read(buf, 16) != 0) return 3;
    for (uint64_t i = 0; i < 16; i++) {
        if (buf[i] != 0) return 4;
    }

    /* 3. simpleos_entropy_read: failed _rndr_word fails and wipes out[0..count]. */
    reset_state();
    g_rndr_mode = 2;
    memset(buf, 0xCC, sizeof(buf));
    if (simpleos_entropy_read(buf, 16) != 0) return 5;
    for (uint64_t i = 0; i < 16; i++) {
        if (buf[i] != 0) return 6;
    }

    /* 4. rt_random_hex: len <= 0 or len > (1 << 20) fail closed without alloc or entropy. */
    reset_state();
    if (rt_random_hex(0) != NIL_VALUE || g_alloc_count != 0 || g_rndr_calls != 0) return 7;
    reset_state();
    if (rt_random_hex(-1) != NIL_VALUE || g_alloc_count != 0 || g_rndr_calls != 0) return 8;
    reset_state();
    if (rt_random_hex((RuntimeValue)((1 << 20) + 1)) != NIL_VALUE || g_alloc_count != 0 || g_rndr_calls != 0) return 9;

    /* 5. rt_random_hex: valid length emits 2*n lowercase hex chars and wipes raw/text before free. */
    reset_state();
    if (rt_random_hex(16) == NIL_VALUE) return 10;
    if (!is_lower_hex(g_last_str, 32)) return 11;
    if (strcmp(g_last_str, "abbccddeef00112233445566778899aa") != 0) return 12;
    if (g_alloc_count != 2 || g_free_count != 2) return 13;
    if (g_allocs[0].nonzero_at_free != 0 || g_allocs[1].nonzero_at_free != 0) return 14;

    /* 6. rt_random_hex: entropy failure returns NIL_VALUE and wipes raw/text before free. */
    reset_state();
    g_rndr_mode = 2;
    if (rt_random_hex(8) != NIL_VALUE) return 15;
    if (g_alloc_count != 2 || g_free_count != 2) return 16;
    if (g_allocs[0].nonzero_at_free != 0 || g_allocs[1].nonzero_at_free != 0) return 17;

    /* 7. rt_random_bytes: non-int (NIL_VALUE) and negative tagged int fail closed. */
    reset_state();
    if (rt_random_bytes(NIL_VALUE) != NIL_VALUE || g_fill_calls != 0) return 18;
    reset_state();
    if (rt_random_bytes(ENCODE_INT(-1)) != NIL_VALUE || g_fill_calls != 0) return 19;

    /* 8. rt_random_bytes: positive tagged int forwards decoded byte count. */
    reset_state();
    if (rt_random_bytes(ENCODE_INT(16)) != 16 || g_fill_calls != 1 || g_last_fill_count != 16) return 20;

    printf("PASS arm64 rt_random_hex_test\n");
    return 0;
}
