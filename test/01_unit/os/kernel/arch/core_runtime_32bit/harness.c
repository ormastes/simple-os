/* What the probe needs beside the boot file and the core runtime: three arrays in
 * the layout of the architecture, the functions that the riscv32 boot file does not
 * have yet, and the report on the serial line. */
#include <stdint.h>

#if defined(__riscv)
#define UART ((volatile uint8_t *)0x10000000u)
static void put(char c) { while (!(UART[5] & 0x20)) { } UART[0] = (uint8_t)c; }
typedef struct { uint32_t type, size, len, cap, data; uint64_t items[2] __attribute__((aligned(8))); } Array;
#define ARRAY(a, b) { 2, sizeof(Array), 2, 2, 0, { a, b } }
#define HANDLE(x) ((x).data = (uint32_t)(uintptr_t)(x).items, (uint32_t)(uintptr_t)&(x) | 1u)
#else
static void put(char c)
{
    uint8_t ready;
    do { __asm__ volatile("inb %%dx, %%al" : "=a"(ready) : "d"((uint16_t)0x3fd)); } while (!(ready & 0x20));
    __asm__ volatile("outb %%al, %%dx" : : "a"((uint8_t)c), "d"((uint16_t)0x3f8));
}
typedef struct { uint32_t type, size, len, cap; uint64_t items[2]; } Array;
#define ARRAY(a, b) { 2, sizeof(Array), 2, 2, { a, b } }
#define HANDLE(x) ((uint32_t)(uintptr_t)&(x) | 1u)
#endif

/* An [i64] item is a tagged integer; the typed word arrays hold plain words. */
static Array ints __attribute__((aligned(8))) = ARRAY(11u << 3, 22u << 3);
static Array words32 __attribute__((aligned(8))) = ARRAY(33, 44);
static Array words64 __attribute__((aligned(8))) = ARRAY(55, 66);
static uint32_t checks, failures;

static void line(const char *s) { while (*s) put(*s++); put('\n'); }
static void number(const char *name, uint32_t v)
{
    while (*name) put(*name++);
    for (int i = 28; i >= 0; i -= 4) put("0123456789abcdef"[(v >> i) & 15]);
    put('\n');
}

uint32_t probe_ints(void) { return HANDLE(ints); }
uint32_t probe_words32(void) { return HANDLE(words32); }
uint32_t probe_words64(void) { return HANDLE(words64); }

void probe_text(const char *s)
{
    const char *want = "hello";
    checks++;
    line(s);
    while (*want && *s == *want) { s++; want++; }
    if (*s != *want) { failures++; line("[core] WRONG text"); }
}
void probe_check(int64_t id, int64_t got, int64_t want)
{
    if (id == 0) {
        number("[core] checks=", checks);
        number("[core] failures=", failures);
        line("[core] end");
        return;
    }
    checks++;
    if (got == want) return;
    failures++;
    number("[core] WRONG id=", (uint32_t)id);
    number("[core]       got=", (uint32_t)got);
}

#if defined(__riscv)
const char *rt_interp_cstr(int64_t v)
{
    const uint32_t *s = (const uint32_t *)(uintptr_t)((uint32_t)v & ~7u);
    return ((uint32_t)v & 7) == 1 && s[0] == 1 ? (const char *)&s[3] : "(no text)";
}
int64_t rt_array_len(uintptr_t a) { return ((const Array *)(a & ~7u))->len; }
void rt_panic(const char *m, int64_t n) { (void)m; (void)n; line("[core] panic"); line("[core] end"); for (;;) { } }
#else
void rt_panic(const char *m, int64_t n);
#endif
int64_t rt_value_as_int_wide(int64_t v) { return v >> 3; }
int64_t __simple_intrinsic_bounds_check(int64_t i, int64_t n) { if (i < 0 || i >= n) rt_panic("", 0); return i; }
