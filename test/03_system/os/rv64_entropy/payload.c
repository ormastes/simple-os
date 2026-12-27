/* S-mode payload for rv64_entropy.shs: prints draws of the riscv64 entropy
 * source. The array functions are the smallest that rt_entropy_fill needs. */
#include <stdint.h>
int64_t rt_entropy_fill(uint64_t count);
int64_t rt_entropy_hardware_ready(void);
uint64_t rt_riscv_seed(void);
int64_t rt_random_bytes(int64_t count_rv);
int64_t rt_random_i64(void);
int64_t rt_random_hex(int64_t len_rv);

static int64_t slots[4096], len;
int64_t rt_array_new_with_cap_u64(int64_t cap) { (void)cap; len = 0; return (int64_t)(intptr_t)slots | 1; }
int8_t rt_array_push(int64_t array, int64_t value) { (void)array; if (len < 4096) slots[len++] = value; return 1; }

static char str_buf[4097];
static int64_t str_len;
int64_t rt_string_new(int64_t data, int64_t len_val)
{
    if (len_val < 0 || len_val > 4096) return 3;
    const char *src = (const char *)(intptr_t)data;
    for (int64_t i = 0; i < len_val; i++) str_buf[i] = src ? src[i] : 0;
    str_buf[len_val] = 0;
    str_len = len_val;
    return (int64_t)(intptr_t)str_buf | 1;
}

static long sbi(long a, long f, long x)
{
    register long a0 __asm__("a0") = x; register long a1 __asm__("a1") = 0;
    register long a6 __asm__("a6") = f; register long a7 __asm__("a7") = a;
    __asm__ volatile("ecall" : "+r"(a0), "+r"(a1) : "r"(a6), "r"(a7) : "memory");
    return a0;
}
static void put(const char *s) { while (*s) sbi(1, 0, *s++); }
static void hex(uint64_t v, int digits) { char c[2] = {0, 0}; while (digits--) { c[0] = "0123456789abcdef"[(v >> (4 * digits)) & 15]; put(c); } }
static void draw(const char *name, uint64_t count)
{
    put("draw "); put(name);
    if (rt_entropy_fill(count) == 3) { put(" refused\r\n"); return; }
    put(" hex=");
    for (int64_t i = 0; i < len; i++) hex((uint64_t)slots[i] >> 3, 2);
    put("\r\n");
}
static void draw_hex(const char *name, int64_t count)
{
    put("rhex "); put(name);
    if (rt_random_hex(count) == 3) { put(" refused\r\n"); return; }
    if (str_len != count * 2) { put(" badlen\r\n"); return; }
    put(" hex="); put(str_buf); put("\r\n");
}

__asm__(".section .text.start\n.globl _start\n_start:\n la sp, stack_end\n call run\n.section .bss\n.balign 16\n.space 32768\nstack_end:\n.text\n");
void run(void)
{
    uint64_t before, after;
    __asm__ volatile("csrr %0, stvec" : "=r"(before));
    put(rt_entropy_hardware_ready() ? "source present\r\n" : "source absent\r\n");
    draw("first", 32); draw("second", 32); draw("long", 3000); draw("oversized", (1u << 20) + 1);
    draw_hex("first", 32); draw_hex("second", 32); draw_hex("zero", 0); draw_hex("neg", -1); draw_hex("over", 2049);
    put(rt_random_bytes(3) == 3 && rt_random_bytes(-8) == 3 ? "rbytes bad refused\r\n" : "rbytes bad accepted\r\n");
    if (rt_random_bytes(16 << 3) == 3) put("rbytes ok refused\r\n");
    else put(len == 16 ? "rbytes ok len=16\r\n" : "rbytes ok badlen\r\n");
    __asm__ volatile("csrr %0, stvec" : "=r"(after));
    put(before == after ? "vector kept\r\n" : "vector changed\r\n");
    uint64_t s1 = rt_riscv_seed();
    uint64_t s2 = (uint64_t)rt_random_i64();
    put("seed "); hex(s1, 16); put("\r\n");
    put(s1 != s2 ? "ri64 differ=yes\r\n" : "ri64 differ=no\r\n");
    put("end\r\n");
    sbi(0x53525354, 0, 0);
    for (;;) {}
}
