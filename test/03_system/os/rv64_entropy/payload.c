/* S-mode payload for rv64_entropy.shs: prints draws of the riscv64 entropy
 * source. The array functions are the smallest that rt_entropy_fill needs. */
#include <stdint.h>
int64_t rt_entropy_fill(uint64_t count);
int64_t rt_entropy_hardware_ready(void);
uint64_t rt_riscv_seed(void);

static int64_t slots[4096], len;
int64_t rt_array_new_with_cap_u64(int64_t cap) { (void)cap; len = 0; return (int64_t)(intptr_t)slots | 1; }
int8_t rt_array_push(int64_t array, int64_t value) { (void)array; if (len < 4096) slots[len++] = value; return 1; }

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

__asm__(".section .text.start\n.globl _start\n_start:\n la sp, stack_end\n call run\n.section .bss\n.balign 16\n.space 16384\nstack_end:\n.text\n");
void run(void)
{
    uint64_t before, after;
    __asm__ volatile("csrr %0, stvec" : "=r"(before));
    put(rt_entropy_hardware_ready() ? "source present\r\n" : "source absent\r\n");
    draw("first", 32); draw("second", 32); draw("long", 3000); draw("oversized", (1u << 20) + 1);
    __asm__ volatile("csrr %0, stvec" : "=r"(after));
    put(before == after ? "vector kept\r\n" : "vector changed\r\n");
    put("seed "); hex(rt_riscv_seed(), 16); put("\r\n");
    put("end\r\n");
    sbi(0x53525354, 0, 0);
    for (;;) {}
}
