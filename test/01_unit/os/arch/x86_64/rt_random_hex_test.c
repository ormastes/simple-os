/* Host unit test for examples/simple_os/arch/x86_64/boot/rt_extras.c:rt_random_hex.
 *
 * Compile with the exact rt_random_hex body extracted from rt_extras.c:
 *   awk '/^RuntimeValue rt_random_hex/,/^}/' examples/simple_os/arch/x86_64/boot/rt_extras.c > /tmp/rt_random_hex_fn.c
 *   cc -O2 -Wall -Wextra -I/tmp test/01_unit/os/arch/x86_64/rt_random_hex_test.c -o /tmp/rt_random_hex_test
 *   /tmp/rt_random_hex_test
 */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint64_t RuntimeValue;
#define NIL_VALUE ((RuntimeValue)0)

struct TrackedAlloc {
    uint8_t *ptr;
    size_t size;
    int nonzero_at_free;
};

static struct TrackedAlloc g_allocs[16];
static size_t g_alloc_count = 0;
static size_t g_free_count = 0;
static int g_entropy_ok = 1;
static int g_entropy_calls = 0;
static char g_last_str[256];

static void reset_tracker(void) {
    memset(g_allocs, 0, sizeof(g_allocs));
    g_alloc_count = 0;
    g_free_count = 0;
    g_entropy_ok = 1;
    g_entropy_calls = 0;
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

int simpleos_entropy_read(uint8_t *out, uint64_t count) {
    g_entropy_calls++;
    if (!g_entropy_ok) {
        /* Leave partial secret bytes to confirm raw is still wiped on failure. */
        if (count > 0) out[0] = 0xDE;
        return 0;
    }
    for (uint64_t i = 0; i < count; i++) {
        out[i] = (uint8_t)((i * 17U + 0xABU) & 0xFFU);
    }
    return 1;
}

static RuntimeValue rt_string_from_cstr(const char *s) {
    size_t n = strlen(s);
    if (n >= sizeof(g_last_str)) return NIL_VALUE;
    memcpy(g_last_str, s, n + 1);
    return (RuntimeValue)1;
}

#define malloc test_malloc
#define free test_free
#include "rt_random_hex_fn.c"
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
    /* 1. len == 0, len < 0, len > (1 << 20) fail closed without allocating. */
    reset_tracker();
    if (rt_random_hex(0) != NIL_VALUE || g_alloc_count != 0 || g_entropy_calls != 0) return 1;
    reset_tracker();
    if (rt_random_hex((RuntimeValue)-1) != NIL_VALUE || g_alloc_count != 0 || g_entropy_calls != 0) return 2;
    reset_tracker();
    if (rt_random_hex((RuntimeValue)((1 << 20) + 1)) != NIL_VALUE || g_alloc_count != 0 || g_entropy_calls != 0) return 3;

    /* 2. Valid length emits 2*n lowercase hex chars and wipes both raw and text before free. */
    reset_tracker();
    if (rt_random_hex(16) == NIL_VALUE) return 4;
    if (!is_lower_hex(g_last_str, 32)) return 5;
    if (strcmp(g_last_str, "abbccddeef00112233445566778899aa") != 0) return 6;
    if (g_alloc_count != 2 || g_free_count != 2) return 7;
    if (g_allocs[0].nonzero_at_free != 0 || g_allocs[1].nonzero_at_free != 0) return 8;

    /* 3. Entropy failure returns NIL_VALUE and still wipes raw (partial byte) and text. */
    reset_tracker();
    g_entropy_ok = 0;
    if (rt_random_hex(8) != NIL_VALUE) return 9;
    if (g_alloc_count != 2 || g_free_count != 2) return 10;
    if (g_allocs[0].nonzero_at_free != 0 || g_allocs[1].nonzero_at_free != 0) return 11;

    printf("PASS rt_random_hex_test\n");
    return 0;
}
