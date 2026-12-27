/* Bare-metal arm64 payload for arm64_entropy.shs: exercises the arm64 boot
 * entropy runtime (rt_entropy_hardware_ready, rt_entropy_fill, rt_random_hex,
 * rt_random_bytes, rt_random_bytes_c, rt_random_i64, rt_rndr) under UEFI+Limine
 * QEMU across FEAT_RNG (-cpu max) and no-RNG (-cpu cortex-a72). */
#include <stdint.h>
#include <stddef.h>

typedef int64_t RuntimeValue;
#define NIL_VALUE ((RuntimeValue)3)

extern int64_t rt_entropy_hardware_ready(void);
extern uint64_t rt_rndr(void);
extern RuntimeValue rt_entropy_fill(uint64_t count);
extern RuntimeValue rt_random_bytes(RuntimeValue count_rv);
extern RuntimeValue rt_random_bytes_c(int64_t count);
extern int64_t rt_random_i64(void);
extern RuntimeValue rt_random_hex(RuntimeValue len_rv);
extern RuntimeValue rt_array_len(RuntimeValue arr);
extern RuntimeValue rt_array_get(RuntimeValue arr, RuntimeValue idx);
extern RuntimeValue rt_string_len(RuntimeValue str);
extern RuntimeValue rt_string_data(RuntimeValue str);
extern RuntimeValue rt_qemu_exit_success(void);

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

static void put_hex_u64(uint64_t v, int digits)
{
    static const char hex[] = "0123456789abcdef";
    while (digits-- > 0) {
        put_ch(hex[(v >> (4 * digits)) & 0xFu]);
    }
}

static void draw(const char *name, uint64_t count)
{
    put("draw ");
    put(name);
    RuntimeValue arr = rt_entropy_fill(count);
    if (arr == NIL_VALUE) {
        put(" refused\r\n");
        return;
    }
    if (rt_array_len(arr) != (RuntimeValue)count) {
        put(" badlen\r\n");
        return;
    }
    put(" hex=");
    for (uint64_t i = 0; i < count; i++) {
        uint64_t b = ((uint64_t)rt_array_get(arr, (RuntimeValue)i) >> 3) & 0xFFu;
        put_hex_u64(b, 2);
    }
    put("\r\n");
}

static void draw_hex(const char *name, int64_t count)
{
    put("rhex ");
    put(name);
    RuntimeValue rv = rt_random_hex((RuntimeValue)count);
    if (rv == NIL_VALUE) {
        put(" refused\r\n");
        return;
    }
    RuntimeValue len = rt_string_len(rv);
    const char *p = (const char *)(uintptr_t)rt_string_data(rv);
    if (len != (RuntimeValue)(count * 2) || p == NULL) {
        put(" badlen\r\n");
        return;
    }
    put(" hex=");
    for (int64_t i = 0; i < len; i++) {
        put_ch(p[i]);
    }
    put("\r\n");
}

void spl_start(void)
{
    put(rt_entropy_hardware_ready() ? "source present\r\n" : "source absent\r\n");
    draw("first", 32);
    draw("second", 32);
    draw("long", 3000);
    draw("oversized", (1u << 20) + 1);
    draw_hex("first", 32);
    draw_hex("second", 32);
    draw_hex("zero", 0);
    draw_hex("neg", -1);
    draw_hex("over", (1 << 20) + 1);
    put((rt_random_bytes(NIL_VALUE) == NIL_VALUE && rt_random_bytes(-8) == NIL_VALUE)
        ? "rbytes bad refused\r\n"
        : "rbytes bad accepted\r\n");
    RuntimeValue rb = rt_random_bytes(16 << 3);
    if (rb == NIL_VALUE) {
        put("rbytes ok refused\r\n");
    } else {
        put(rt_array_len(rb) == 16 ? "rbytes ok len=16\r\n" : "rbytes ok badlen\r\n");
    }
    /* rt_random_bytes_c and rt_rndr halt with FATAL when RNDR is absent. */
    RuntimeValue rbc = rt_random_bytes_c(16);
    RuntimeValue rbc_neg = rt_random_bytes_c(-1);
    put((rt_array_len(rbc) == 16 && rt_array_len(rbc_neg) == 0)
        ? "rbytesc ok\r\n"
        : "rbytesc bad\r\n");
    uint64_t s1 = rt_rndr();
    uint64_t s2 = (uint64_t)rt_random_i64();
    put("seed ");
    put_hex_u64(s1, 16);
    put("\r\n");
    put(s1 != s2 ? "ri64 differ=yes\r\n" : "ri64 differ=no\r\n");
    put("end\r\n");
    rt_qemu_exit_success();
    for (;;) __asm__ volatile("wfe");
}
