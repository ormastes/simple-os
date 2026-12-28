/* Bare-metal riscv32 payload for riscv32_heap_arrays.shs: verifies
 * simpleos_reclaim_heap.h + linker .heap selection (64 MiB under linker.ld,
 * 64 KiB BRAM fallback under linker_tiny64.ld), ARRAY_MIN_CAP (8),
 * ARRAY_FREE reclamation on array growth, array ops (insert/remove/slice/
 * last_index_of), and [PANIC] heap exhausted under qemu-system-riscv32. */
#include <stdint.h>
#include <stddef.h>

typedef int64_t RuntimeValue;

extern RuntimeValue rt_array_new(RuntimeValue cap_val);
extern RuntimeValue rt_array_push(uintptr_t arr, RuntimeValue val);
extern RuntimeValue rt_array_len(uintptr_t arr);
extern int8_t rt_array_insert(RuntimeValue arr, RuntimeValue index, RuntimeValue value);
extern RuntimeValue rt_array_remove(RuntimeValue arr, RuntimeValue index);
extern RuntimeValue simpleos_array_slice(RuntimeValue arr, RuntimeValue start, RuntimeValue end, RuntimeValue step);
extern RuntimeValue rt_array_last_index_of(RuntimeValue arr, RuntimeValue value);
extern uint32_t rt_rv32_heap_capacity(void);
extern uint32_t rt_rv32_heap_live_bytes(void);
extern uint32_t rt_rv32_heap_used_bytes(void);

#define UART_DR (*(volatile uint8_t *)(uintptr_t)0x10000000UL)
#define UART_LSR (*(volatile uint8_t *)(uintptr_t)0x10000005UL)
#define SIFIVE_TEST (*(volatile uint32_t *)(uintptr_t)0x100000UL)

static void put_ch(char c)
{
    while (!(UART_LSR & 0x20U)) {}
    UART_DR = (uint8_t)c;
}

static void put(const char *s)
{
    while (*s) put_ch(*s++);
}

#ifndef MODE_EXHAUST
static void put_u32(uint32_t v)
{
    char buf[10];
    uint32_t pos = 0;
    do {
        buf[pos++] = (char)('0' + (v % 10U));
        v /= 10U;
    } while (v > 0U && pos < sizeof(buf));
    while (pos > 0U) put_ch(buf[--pos]);
}

static RuntimeValue arr_get(uintptr_t arr, uint32_t idx)
{
    const unsigned char *base = (const unsigned char *)(arr & ~(uintptr_t)7U);
    RuntimeValue *items = *(RuntimeValue *const *)(base + 16U);
    return items[idx];
}

static int check_many_small(uint32_t count)
{
#ifdef MODE_FULL
    static uintptr_t saved[2000];
#else
    static uintptr_t saved[300];
#endif
    for (uint32_t i = 0; i < count; i++) {
        RuntimeValue a = rt_array_new(0);
        rt_array_push((uintptr_t)a, (RuntimeValue)(((int64_t)i) << 3));
        rt_array_push((uintptr_t)a, (RuntimeValue)(((int64_t)i + 1) << 3));
        rt_array_push((uintptr_t)a, (RuntimeValue)(((int64_t)i + 2) << 3));
        rt_array_push((uintptr_t)a, (RuntimeValue)(((int64_t)i + 3) << 3));
        saved[i] = (uintptr_t)a;
    }
    for (uint32_t i = 0; i < count; i++) {
        if ((uint32_t)rt_array_len(saved[i]) != 4U) return 0;
        for (uint32_t j = 0; j < 4U; j++) {
            if (arr_get(saved[i], j) != (RuntimeValue)(((int64_t)i + (int64_t)j) << 3)) return 0;
        }
    }
    return 1;
}

static int check_grow_reclaim(uint32_t num_arrays, uint32_t elems, uint32_t max_bytes_per_array)
{
#ifdef MODE_FULL
    static uintptr_t arrays[20];
#else
    static uintptr_t arrays[1];
#endif
    uint32_t before = rt_rv32_heap_live_bytes();
    for (uint32_t a = 0; a < num_arrays; a++) {
        arrays[a] = (uintptr_t)rt_array_new(0);
        for (uint32_t i = 0; i < elems; i++) {
            rt_array_push(arrays[a], (RuntimeValue)(((int64_t)(a * 1000U + i)) << 3));
        }
    }
    uint32_t delta = rt_rv32_heap_live_bytes() - before;
    put("RV32HEAP grow_delta=");
    put_u32(delta);
    put(" limit=");
    put_u32(num_arrays * max_bytes_per_array);
    put("\r\n");
    if (delta > num_arrays * max_bytes_per_array) return 0;
    for (uint32_t a = 0; a < num_arrays; a++) {
        if ((uint32_t)rt_array_len(arrays[a]) != elems) return 0;
        for (uint32_t i = 0; i < elems; i++) {
            if (arr_get(arrays[a], i) != (RuntimeValue)(((int64_t)(a * 1000U + i)) << 3)) return 0;
        }
    }
    return 1;
}
#endif

#ifdef MODE_FULL
static int check_array_ops(void)
{
    RuntimeValue a = rt_array_new(0);
    for (int64_t i = 0; i < 12; i++) rt_array_push((uintptr_t)a, i << 3);
    if (rt_array_insert(a, 2, 99LL << 3) != 1) return 0;
    if ((uint32_t)rt_array_len((uintptr_t)a) != 13U) return 0;
    if (arr_get((uintptr_t)a, 2U) != (99LL << 3)) return 0;
    if (rt_array_remove(a, 2) != (99LL << 3)) return 0;
    if ((uint32_t)rt_array_len((uintptr_t)a) != 12U) return 0;
    rt_array_push((uintptr_t)a, 5LL << 3);
    if (rt_array_last_index_of(a, 5LL << 3) != 12) return 0;
    if (rt_array_last_index_of(a, 777LL << 3) != -1) return 0;

    RuntimeValue s1 = simpleos_array_slice(a, 2, 7, 1);
    if ((uint32_t)rt_array_len((uintptr_t)s1) != 5U) return 0;
    for (uint32_t i = 0; i < 5U; i++) {
        if (arr_get((uintptr_t)s1, i) != (((int64_t)i + 2) << 3)) return 0;
    }

    RuntimeValue s3 = simpleos_array_slice(a, 1, 11, 3); /* indices 1, 4, 7, 10 */
    if ((uint32_t)rt_array_len((uintptr_t)s3) != 4U) return 0;
    if (arr_get((uintptr_t)s3, 0U) != (1LL << 3)) return 0;
    if (arr_get((uintptr_t)s3, 1U) != (4LL << 3)) return 0;
    if (arr_get((uintptr_t)s3, 2U) != (7LL << 3)) return 0;
    if (arr_get((uintptr_t)s3, 3U) != (10LL << 3)) return 0;
    return 1;
}
#endif

RuntimeValue spl_start(void)
{
#ifdef MODE_EXHAUST
    /* 1 << 24 items * 8 bytes = 128 MiB > 64 MiB cap -> must trigger [PANIC] heap exhausted */
    (void)rt_array_new(1LL << 24);
    put("RV32HEAP exhaust_unreachable\r\n");
    SIFIVE_TEST = 0x3333U;
    for (;;) __asm__ volatile("wfi");
#else
    uint32_t cap = rt_rv32_heap_capacity();
    put("RV32HEAP cap=");
    put_u32(cap);
    put("\r\n");

#ifdef MODE_FULL
    put(cap == 64U * 1024U * 1024U ? "RV32HEAP full cap ok\r\n" : "RV32HEAP full cap bad\r\n");
    put(check_many_small(2000U) ? "RV32HEAP full 2000 ok\r\n" : "RV32HEAP full 2000 bad\r\n");
    put(check_grow_reclaim(1U, 1000U, 8320U) ? "RV32HEAP full grow1000 ok\r\n" : "RV32HEAP full grow1000 bad\r\n");
    put(check_grow_reclaim(20U, 300U, 4208U) ? "RV32HEAP full grow20x300 ok\r\n" : "RV32HEAP full grow20x300 bad\r\n");
    put(check_array_ops() ? "RV32HEAP full ops ok\r\n" : "RV32HEAP full ops bad\r\n");
#else
    put(cap == 64U * 1024U ? "RV32HEAP tiny cap ok\r\n" : "RV32HEAP tiny cap bad\r\n");
    put(check_many_small(300U) ? "RV32HEAP tiny 300 ok\r\n" : "RV32HEAP tiny 300 bad\r\n");
    put(check_grow_reclaim(1U, 300U, 4208U) ? "RV32HEAP tiny grow300 ok\r\n" : "RV32HEAP tiny grow300 bad\r\n");
#endif
    put("RV32HEAP used=");
    put_u32(rt_rv32_heap_used_bytes());
    put(" live=");
    put_u32(rt_rv32_heap_live_bytes());
    put("\r\nRV32HEAP end\r\n");
    SIFIVE_TEST = 0x5555U;
    for (;;) __asm__ volatile("wfi");
#endif
}
