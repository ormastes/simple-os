/* Unit test for RISC-V 32 boot runtime language ops, word-at-a-time memmove,
 * and reclaim-heap array capacity.
 * Compiled against definitions extracted from
 * examples/simple_os/arch/riscv32/boot/baremetal_stubs.c by
 * riscv32_runtime_lang_and_heap_test.shs (host ASan+UBSan). */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "simpleos_reclaim_heap.h"
#include "extracted.c"

static int g_failures;

static void check_eq_i64(const char *name, int64_t got, int64_t want)
{
    if (got == want) return;
    g_failures++;
    fprintf(stderr, "FAIL %s: got %lld (0x%llx), want %lld (0x%llx)\n",
            name, (long long)got, (unsigned long long)got,
            (long long)want, (unsigned long long)want);
}

static void check_true(const char *name, int cond)
{
    if (cond) return;
    g_failures++;
    fprintf(stderr, "FAIL %s\n", name);
}

typedef struct {
    HeapHeader hdr;
    uint32_t len;
    uint32_t cap;
    RuntimeValue *items;
} TestArray;

static void test_heap_many_arrays(void)
{
    /* 1. 4 MiB reclaim heap (matching linker.ld .heap path): >500 arrays
     *    (1000 arrays with 8-slot backing blocks, well past old 117 ceiling). */
    static _Alignas(16) unsigned char heap_4m[4U * 1024U * 1024U];
    SimpleosReclaimHeap h4 = {0};
    h4.storage = heap_4m;
    h4.capacity = sizeof(heap_4m);

    enum { N_BIG = 1000 };
    static TestArray *arrs[N_BIG];
    for (uint32_t i = 0; i < N_BIG; i++) {
        TestArray *a = (TestArray *)simpleos_reclaim_alloc(&h4, sizeof(TestArray));
        check_true("4m array hdr alloc", a != NULL);
        if (!a) return;
        RuntimeValue *items = (RuntimeValue *)simpleos_reclaim_alloc(&h4, 9U * sizeof(RuntimeValue));
        check_true("4m array items alloc", items != NULL);
        if (!items) return;
        a->hdr.type = HEAP_ARRAY;
        a->hdr.size = (uint32_t)sizeof(TestArray);
        a->len = 4U;
        a->cap = 8U;
        a->items = items + 1;
        a->items[-1] = (RuntimeValue)(uintptr_t)a;
        for (uint32_t j = 0; j < 4U; j++) a->items[j] = ENCODE_INT((int64_t)(i * 10U + j));
        arrs[i] = a;
    }
    for (uint32_t i = 0; i < N_BIG; i++) {
        check_eq_i64("4m array len", arrs[i]->len, 4);
        for (uint32_t j = 0; j < 4U; j++) {
            check_eq_i64("4m array elem", DECODE_INT(arrs[i]->items[j]), (int64_t)(i * 10U + j));
        }
    }
    check_true("4m live_bytes <= cap", h4.live_bytes <= h4.capacity);
    for (uint32_t i = 0; i < N_BIG; i++) {
        simpleos_reclaim_free(&h4, arrs[i]->items - 1);
        simpleos_reclaim_free(&h4, arrs[i]);
    }
    check_eq_i64("4m live_bytes reclaimed to 0", (int64_t)h4.live_bytes, 0);
    check_eq_i64("4m used coalesced to 0", (int64_t)h4.used, 0);

    /* 2. 64 KiB static fallback size (matching g_heap[64 * 1024] for
     *    linker_tiny64.ld): verify reclaim heap + 8-slot arrays already hold
     *    far more than the old 117-array bump ceiling. */
    static _Alignas(16) unsigned char heap_64k[64U * 1024U];
    SimpleosReclaimHeap h64 = {0};
    h64.storage = heap_64k;
    h64.capacity = sizeof(heap_64k);

    enum { N_TINY = 250 };
    static TestArray *tiny[N_TINY];
    for (uint32_t i = 0; i < N_TINY; i++) {
        TestArray *a = (TestArray *)simpleos_reclaim_alloc(&h64, sizeof(TestArray));
        RuntimeValue *items = (RuntimeValue *)simpleos_reclaim_alloc(&h64, 9U * sizeof(RuntimeValue));
        check_true("64k array alloc", a != NULL && items != NULL);
        if (!a || !items) return;
        a->len = 1U;
        a->cap = 8U;
        a->items = items + 1;
        a->items[0] = ENCODE_INT((int64_t)i);
        tiny[i] = a;
    }
    for (uint32_t i = 0; i < N_TINY; i++) {
        check_eq_i64("64k array elem", DECODE_INT(tiny[i]->items[0]), (int64_t)i);
    }
    for (uint32_t i = 0; i < N_TINY; i++) {
        simpleos_reclaim_free(&h64, tiny[i]->items - 1);
        simpleos_reclaim_free(&h64, tiny[i]);
    }
    check_eq_i64("64k live_bytes reclaimed to 0", (int64_t)h64.live_bytes, 0);
}

static RuntimeValue sample_add_capture(RuntimeValue closure, RuntimeValue arg)
{
    RuntimeValue cap0 = rt_closure_get_capture(closure, 0U);
    return ENCODE_INT(DECODE_INT(cap0) + DECODE_INT(arg));
}

static RuntimeValue sample_double(RuntimeValue closure, RuntimeValue arg)
{
    (void)closure;
    return ENCODE_INT(DECODE_INT(arg) * 2);
}

static void test_closures(void)
{
    const RuntimeValue fn = (RuntimeValue)(uintptr_t)&sample_add_capture;
    const RuntimeValue fn2 = (RuntimeValue)(uintptr_t)&sample_double;

    /* Invalid constructions fail closed with NIL_VALUE. */
    check_eq_i64("closure null fn", (int64_t)rt_closure_new(0, 2U), (int64_t)NIL_VALUE);
    check_eq_i64("closure count > 4096", (int64_t)rt_closure_new(fn, 4097U), (int64_t)NIL_VALUE);
    check_eq_i64("closure count u32 max", (int64_t)rt_closure_new(fn, 0xFFFFFFFFU), (int64_t)NIL_VALUE);

    /* Zero-capture closure. */
    RuntimeValue c0 = rt_closure_new(fn2, 0U);
    check_true("closure0 is heap", IS_HEAP(c0));
    check_eq_i64("closure0 func_ptr", (int64_t)rt_closure_func_ptr(c0), (int64_t)fn2);
    check_eq_i64("closure0 get oob", (int64_t)rt_closure_get_capture(c0, 0U), (int64_t)NIL_VALUE);
    check_eq_i64("closure0 set oob", rt_closure_set_capture(c0, 0U, ENCODE_INT(7)), 0);
    check_eq_i64("closure0 call", DECODE_INT(rt_closure_call(c0, ENCODE_INT(21))), 42);

    /* Multi-capture closure: NIL-initialized, read/write, overwrite, OOB checked. */
    RuntimeValue c3 = rt_closure_new(fn, 3U);
    check_true("closure3 is heap", IS_HEAP(c3));
    check_eq_i64("closure3 func_ptr", (int64_t)rt_closure_func_ptr(c3), (int64_t)fn);
    check_eq_i64("closure3 init[0]", (int64_t)rt_closure_get_capture(c3, 0U), (int64_t)NIL_VALUE);
    check_eq_i64("closure3 init[1]", (int64_t)rt_closure_get_capture(c3, 1U), (int64_t)NIL_VALUE);
    check_eq_i64("closure3 init[2]", (int64_t)rt_closure_get_capture(c3, 2U), (int64_t)NIL_VALUE);

    int64_t wide_cap = rt_value_int_wide((int64_t)0x8000000000000000ULL);
    check_eq_i64("closure3 set[0]", rt_closure_set_capture(c3, 0U, ENCODE_INT(100)), 1);
    check_eq_i64("closure3 set[1]", rt_closure_set_capture(c3, 1U, (RuntimeValue)wide_cap), 1);
    check_eq_i64("closure3 set[2]", rt_closure_set_capture(c3, 2U, TRUE_VALUE), 1);
    check_eq_i64("closure3 call with capture", DECODE_INT(rt_closure_call(c3, ENCODE_INT(23))), 123);
    check_eq_i64("closure3 get[1] wide", rt_value_as_int_wide((int64_t)rt_closure_get_capture(c3, 1U)),
                 (int64_t)0x8000000000000000ULL);
    check_eq_i64("closure3 get[2]", (int64_t)rt_closure_get_capture(c3, 2U), (int64_t)TRUE_VALUE);

    check_eq_i64("closure3 overwrite[0]", rt_closure_set_capture(c3, 0U, ENCODE_INT(-5)), 1);
    check_eq_i64("closure3 call after overwrite", DECODE_INT(rt_closure_call(c3, ENCODE_INT(10))), 5);
    check_eq_i64("closure3 set oob 3", rt_closure_set_capture(c3, 3U, ENCODE_INT(1)), 0);
    check_eq_i64("closure3 get oob 3", (int64_t)rt_closure_get_capture(c3, 3U), (int64_t)NIL_VALUE);
    check_eq_i64("closure3 set oob max", rt_closure_set_capture(c3, 0xFFFFFFFFU, ENCODE_INT(1)), 0);
    check_eq_i64("closure3 get oob max", (int64_t)rt_closure_get_capture(c3, 0xFFFFFFFFU), (int64_t)NIL_VALUE);

    /* rt_closure_bind. */
    check_eq_i64("closure_bind null", (int64_t)rt_closure_bind(0), (int64_t)NIL_VALUE);
    RuntimeValue cb = rt_closure_bind(fn2);
    check_true("closure_bind is heap", IS_HEAP(cb));
    check_eq_i64("closure_bind func_ptr", (int64_t)rt_closure_func_ptr(cb), (int64_t)fn2);
    check_eq_i64("closure_bind call", DECODE_INT(rt_closure_call(cb, ENCODE_INT(9))), 18);

    /* Non-closure handles rejected safely. */
    RuntimeValue not_closure = rt_enum_new(7, 1, ENCODE_INT(5));
    check_eq_i64("func_ptr nil", (int64_t)rt_closure_func_ptr(NIL_VALUE), 0);
    check_eq_i64("func_ptr zero", (int64_t)rt_closure_func_ptr(0), 0);
    check_eq_i64("func_ptr int", (int64_t)rt_closure_func_ptr(ENCODE_INT(42)), 0);
    check_eq_i64("func_ptr enum", (int64_t)rt_closure_func_ptr(not_closure), 0);
    check_eq_i64("func_ptr heap-null", (int64_t)rt_closure_func_ptr((RuntimeValue)TAG_HEAP), 0);
    check_eq_i64("get nil", (int64_t)rt_closure_get_capture(NIL_VALUE, 0U), (int64_t)NIL_VALUE);
    check_eq_i64("get enum", (int64_t)rt_closure_get_capture(not_closure, 0U), (int64_t)NIL_VALUE);
    check_eq_i64("set nil", rt_closure_set_capture(NIL_VALUE, 0U, ENCODE_INT(1)), 0);
    check_eq_i64("set enum", rt_closure_set_capture(not_closure, 0U, ENCODE_INT(1)), 0);
    check_eq_i64("call nil", (int64_t)rt_closure_call(NIL_VALUE, ENCODE_INT(1)), (int64_t)NIL_VALUE);
    check_eq_i64("call enum", (int64_t)rt_closure_call(not_closure, ENCODE_INT(1)), (int64_t)NIL_VALUE);
}

static void test_wide_ints(void)
{
    const int64_t max_inline = ((int64_t)1 << 60) - 1;
    const int64_t min_inline = -((int64_t)1 << 60);

    const int64_t inline_vals[] = {
        0, 1, -1, 42, -42, max_inline, min_inline,
        (int64_t)0xFEDCBA9876543210ULL
    };
    for (size_t i = 0; i < sizeof(inline_vals) / sizeof(inline_vals[0]); i++) {
        int64_t v = inline_vals[i];
        int64_t boxed = rt_value_int_wide(v);
        check_true("inline stays tagged int", IS_INT((RuntimeValue)boxed));
        check_eq_i64("inline DECODE_INT", DECODE_INT((RuntimeValue)boxed), v);
        check_eq_i64("inline rt_value_as_int_wide", rt_value_as_int_wide(boxed), v);
    }

    const int64_t wide_vals[] = {
        max_inline + 1,
        min_inline - 1,
        (int64_t)0x8000000000000000ULL, /* INT64_MIN */
        (int64_t)0x7FFFFFFFFFFFFFFFULL, /* INT64_MAX */
        (int64_t)0x123456789ABCDEF0ULL,
        (int64_t)0xEEDCBA9876543210ULL
    };
    for (size_t i = 0; i < sizeof(wide_vals) / sizeof(wide_vals[0]); i++) {
        int64_t v = wide_vals[i];
        int64_t boxed = rt_value_int_wide(v);
        check_true("wide is heap boxed", IS_HEAP((RuntimeValue)boxed));
        check_eq_i64("wide rt_value_as_int_wide", rt_value_as_int_wide(boxed), v);
    }

    check_eq_i64("nil -> 0", rt_value_as_int_wide((int64_t)NIL_VALUE), 0);
    check_eq_i64("true -> 1", rt_value_as_int_wide((int64_t)TRUE_VALUE), 1);
    check_eq_i64("false -> 0", rt_value_as_int_wide((int64_t)FALSE_VALUE), 0);
    RuntimeValue e = rt_enum_new(3, 1, ENCODE_INT(9));
    check_eq_i64("non-int heap passes through", rt_value_as_int_wide((int64_t)e), (int64_t)e);
    check_eq_i64("heap-null passes through", rt_value_as_int_wide((int64_t)TAG_HEAP), (int64_t)TAG_HEAP);

    static _Alignas(16) RuntimeWideUInt u;
    u.hdr.type = HEAP_WIDE_UINT;
    u.hdr.size = (uint32_t)sizeof(RuntimeWideUInt);
    u.value = 0x8000000000000000ULL;
    check_eq_i64("wide uint 2^63", rt_value_as_int_wide((int64_t)ENCODE_PTR(&u)),
                 (int64_t)0x8000000000000000ULL);
    u.value = 0xFFFFFFFFFFFFFFFFULL;
    check_eq_i64("wide uint max", rt_value_as_int_wide((int64_t)ENCODE_PTR(&u)),
                 (int64_t)0xFFFFFFFFFFFFFFFFULL);
}

static void test_enum_check_variant(void)
{
    const uint32_t hash_some = 4053299545u;
    const uint32_t hash_none = 2371748697u;
    const uint32_t hash_ok = 2405352012u;
    const uint32_t hash_err = 4200179024u;

    RuntimeValue opt_some = rt_enum_new(1, (int32_t)hash_some, ENCODE_INT(123));
    RuntimeValue opt_none = rt_enum_new(1, (int32_t)hash_none, 0);
    RuntimeValue res_ok = rt_enum_new(0, (int32_t)hash_ok, ENCODE_INT(7));
    RuntimeValue res_err = rt_enum_new(0, (int32_t)hash_err, ENCODE_INT(1));
    RuntimeValue typed = rt_enum_new(7, 2, ENCODE_INT(55));
    RuntimeValue closure = rt_closure_new((RuntimeValue)(uintptr_t)&sample_double, 1U);
    RuntimeValue wide = (RuntimeValue)rt_value_int_wide((int64_t)0x7FFFFFFFFFFFFFFFULL);

    check_eq_i64("opt Some id", rt_enum_id(opt_some), 1);
    check_eq_i64("opt Some disc", rt_enum_discriminant(opt_some), (int64_t)hash_some);
    check_eq_i64("opt Some payload", DECODE_INT(rt_enum_payload(opt_some)), 123);
    check_eq_i64("opt Some check_disc ok", rt_enum_check_discriminant(opt_some, (RuntimeValue)hash_some), 1);
    check_eq_i64("opt Some check_disc bad", rt_enum_check_discriminant(opt_some, (RuntimeValue)hash_none), 0);

    check_eq_i64("opt Some match", rt_enum_check_variant((int64_t)opt_some, 1, (int64_t)hash_some), 1);
    check_eq_i64("opt Some wrong disc", rt_enum_check_variant((int64_t)opt_some, 1, (int64_t)hash_none), 0);
    check_eq_i64("opt Some wrong enum_id", rt_enum_check_variant((int64_t)opt_some, 2, (int64_t)hash_some), 0);
    check_eq_i64("opt Some wildcard id", rt_enum_check_variant((int64_t)opt_some, 0, (int64_t)hash_some), 1);
    check_eq_i64("opt None match", rt_enum_check_variant((int64_t)opt_none, 1, (int64_t)hash_none), 1);

    check_eq_i64("res Ok wildcard", rt_enum_check_variant((int64_t)res_ok, 0, (int64_t)hash_ok), 1);
    check_eq_i64("res Ok vs Err", rt_enum_check_variant((int64_t)res_ok, 0, (int64_t)hash_err), 0);
    check_eq_i64("res Err wildcard", rt_enum_check_variant((int64_t)res_err, 0, (int64_t)hash_err), 1);
    check_eq_i64("res Ok legacy typed", rt_enum_check_variant((int64_t)res_ok, 7, (int64_t)hash_ok), 1);

    check_eq_i64("typed match", rt_enum_check_variant((int64_t)typed, 7, 2), 1);
    check_eq_i64("typed wrong disc", rt_enum_check_variant((int64_t)typed, 7, 3), 0);
    check_eq_i64("typed wrong id", rt_enum_check_variant((int64_t)typed, 8, 2), 0);
    check_eq_i64("typed wide id no trunc", rt_enum_check_variant((int64_t)typed, 4294967713LL, 2), 0);
    check_eq_i64("typed wildcard id", rt_enum_check_variant((int64_t)typed, 0, 2), 1);

    check_eq_i64("non-enum id", rt_enum_id(NIL_VALUE), -1);
    check_eq_i64("non-enum disc", rt_enum_discriminant(ENCODE_INT(2)), -1);
    check_eq_i64("nil", rt_enum_check_variant((int64_t)NIL_VALUE, 0, 0), 0);
    check_eq_i64("zero", rt_enum_check_variant(0, 0, 0), 0);
    check_eq_i64("tagged int", rt_enum_check_variant((int64_t)ENCODE_INT(2), 7, 2), 0);
    check_eq_i64("heap-null", rt_enum_check_variant((int64_t)TAG_HEAP, 0, 0), 0);
    check_eq_i64("closure", rt_enum_check_variant((int64_t)closure, 0, 0), 0);
    check_eq_i64("wide int", rt_enum_check_variant((int64_t)wide, 0, 0), 0);
}

static void test_memmove(void)
{
    enum { GUARD = 16, CAP = 192 };
    _Alignas(16) unsigned char buf[GUARD + CAP + GUARD];
    _Alignas(16) unsigned char exp[GUARD + CAP + GUARD];

    for (size_t i = 0; i < sizeof(buf); i++) buf[i] = (unsigned char)(0xA5U ^ (i & 0xFFU));
    for (size_t i = 0; i < sizeof(exp); i++) exp[i] = buf[i];

    /* Sweep forward overlap, backward overlap, unaligned src/dst, and self-copy. */
    const size_t lens[] = {0, 1, 2, 3, 4, 5, 7, 8, 15, 16, 17, 31, 32, 33, 64, 67, 99};
    const int shifts[] = {-20, -16, -8, -4, -3, -2, -1, 0, 1, 2, 3, 4, 8, 12, 16, 20, 72, -72};
    for (size_t base_off = 0; base_off < 4; base_off++) {
        for (size_t li = 0; li < sizeof(lens) / sizeof(lens[0]); li++) {
            size_t len = lens[li];
            for (size_t si = 0; si < sizeof(shifts) / sizeof(shifts[0]); si++) {
                int sh = shifts[si];
                size_t src_off = GUARD + 80 + base_off;
                size_t dst_off = (size_t)((ptrdiff_t)src_off + sh);
                if (dst_off < GUARD || dst_off + len > GUARD + CAP) continue;
                for (size_t i = 0; i < sizeof(buf); i++) {
                    buf[i] = (unsigned char)((i * 37U + 13U) & 0xFFU);
                    exp[i] = buf[i];
                }
                void *ret = rv32_memmove(buf + dst_off, buf + src_off, len);
                memmove(exp + dst_off, exp + src_off, len);
                check_true("memmove return ptr", ret == (void *)(buf + dst_off));
                check_true("memmove bytes + canaries", memcmp(buf, exp, sizeof(buf)) == 0);
            }
        }
    }
}

int main(void)
{
    g_failures = 0;
    test_heap_many_arrays();
    test_closures();
    test_wide_ints();
    test_enum_check_variant();
    test_memmove();
    if (g_failures) return 1;
    printf("ok\n");
    return 0;
}
