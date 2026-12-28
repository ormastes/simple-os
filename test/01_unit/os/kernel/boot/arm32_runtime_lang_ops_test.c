/* Unit test for ARM32 C-owned boot runtime closure and wide-int helpers.
 * Included against definitions extracted from
 * examples/simple_os/arch/arm32/boot/baremetal_stubs.c by
 * arm32_runtime_lang_ops_test.shs (host ASan+UBSan, and optional qemu-arm).
 * Note: rt_enum_check_variant is owned by
 * src/os/kernel/arch/arm32/runtime_value_shims.spl and covered by
 * test/01_unit/os/kernel/arch/arm32_runtime_value_shims_spec.spl. */
#include <stddef.h>
#include <stdint.h>
#ifndef ARM32_BAREMETAL_QEMU
#include <stdio.h>
#include <stdlib.h>
#endif

#include "extracted.c"

static int g_failures;

static void check_eq_i64(const char *name, int64_t got, int64_t want)
{
    if (got == want) return;
    g_failures++;
#ifndef ARM32_BAREMETAL_QEMU
    fprintf(stderr, "FAIL %s: got %lld (0x%llx), want %lld (0x%llx)\n",
            name, (long long)got, (unsigned long long)got,
            (long long)want, (unsigned long long)want);
#else
    (void)name;
#endif
}

static void check_true(const char *name, int cond)
{
    if (cond) return;
    g_failures++;
#ifndef ARM32_BAREMETAL_QEMU
    fprintf(stderr, "FAIL %s\n", name);
#else
    (void)name;
#endif
}

static void test_closures(void)
{
    const RuntimeValue fn = (RuntimeValue)0x40001234ULL;
    const RuntimeValue fn2 = (RuntimeValue)0x40005678ULL;

    /* Invalid constructions fail closed with NIL_VALUE. */
    check_eq_i64("closure null fn", (int64_t)rt_closure_new(0, 2), (int64_t)NIL_VALUE);
    check_eq_i64("closure count > 4096", (int64_t)rt_closure_new(fn, 4097U), (int64_t)NIL_VALUE);
    check_eq_i64("closure count u32 max", (int64_t)rt_closure_new(fn, 0xFFFFFFFFU), (int64_t)NIL_VALUE);

    /* Zero-capture closure. */
    RuntimeValue c0 = rt_closure_new(fn, 0U);
    check_true("closure0 is heap", IS_HEAP(c0));
    check_eq_i64("closure0 func_ptr", (int64_t)rt_closure_func_ptr(c0), (int64_t)fn);
    check_eq_i64("closure0 get oob", (int64_t)rt_closure_get_capture(c0, 0U), (int64_t)NIL_VALUE);
    check_eq_i64("closure0 set oob", rt_closure_set_capture(c0, 0U, ENCODE_INT(7)), 0);

    /* Multi-capture closure: NIL-initialized, read/write, OOB checked. */
    RuntimeValue c3 = rt_closure_new(fn2, 3U);
    check_true("closure3 is heap", IS_HEAP(c3));
    check_eq_i64("closure3 func_ptr", (int64_t)rt_closure_func_ptr(c3), (int64_t)fn2);
    check_eq_i64("closure3 init[0]", (int64_t)rt_closure_get_capture(c3, 0U), (int64_t)NIL_VALUE);
    check_eq_i64("closure3 init[1]", (int64_t)rt_closure_get_capture(c3, 1U), (int64_t)NIL_VALUE);
    check_eq_i64("closure3 init[2]", (int64_t)rt_closure_get_capture(c3, 2U), (int64_t)NIL_VALUE);

    int64_t wide_cap = rt_value_int_wide((int64_t)0x8000000000000000ULL);
    check_eq_i64("closure3 set[0]", rt_closure_set_capture(c3, 0U, ENCODE_INT(-42)), 1);
    check_eq_i64("closure3 set[1]", rt_closure_set_capture(c3, 1U, (RuntimeValue)wide_cap), 1);
    check_eq_i64("closure3 set[2]", rt_closure_set_capture(c3, 2U, TRUE_VALUE), 1);
    check_eq_i64("closure3 get[0]", DECODE_INT(rt_closure_get_capture(c3, 0U)), -42);
    check_eq_i64("closure3 get[1] wide", rt_value_as_int_wide((int64_t)rt_closure_get_capture(c3, 1U)),
                 (int64_t)0x8000000000000000ULL);
    check_eq_i64("closure3 get[2]", (int64_t)rt_closure_get_capture(c3, 2U), (int64_t)TRUE_VALUE);

    /* Overwrite and bounds checks. */
    check_eq_i64("closure3 overwrite[0]", rt_closure_set_capture(c3, 0U, ENCODE_INT(99)), 1);
    check_eq_i64("closure3 get[0] after", DECODE_INT(rt_closure_get_capture(c3, 0U)), 99);
    check_eq_i64("closure3 set oob 3", rt_closure_set_capture(c3, 3U, ENCODE_INT(1)), 0);
    check_eq_i64("closure3 get oob 3", (int64_t)rt_closure_get_capture(c3, 3U), (int64_t)NIL_VALUE);
    check_eq_i64("closure3 set oob max", rt_closure_set_capture(c3, 0xFFFFFFFFU, ENCODE_INT(1)), 0);
    check_eq_i64("closure3 get oob max", (int64_t)rt_closure_get_capture(c3, 0xFFFFFFFFU), (int64_t)NIL_VALUE);

    /* Non-closure handles rejected safely. */
    RuntimeValue not_closure = rt_enum_new(7, 1, ENCODE_INT(5));
    check_eq_i64("func_ptr nil", (int64_t)rt_closure_func_ptr(NIL_VALUE), 0);
    check_eq_i64("func_ptr zero", (int64_t)rt_closure_func_ptr(0), 0);
    check_eq_i64("func_ptr int", (int64_t)rt_closure_func_ptr(ENCODE_INT(42)), 0);
    check_eq_i64("func_ptr enum", (int64_t)rt_closure_func_ptr(not_closure), 0);
    check_eq_i64("func_ptr heap-null", (int64_t)rt_closure_func_ptr(TAG_HEAP), 0);
    check_eq_i64("get nil", (int64_t)rt_closure_get_capture(NIL_VALUE, 0U), (int64_t)NIL_VALUE);
    check_eq_i64("get enum", (int64_t)rt_closure_get_capture(not_closure, 0U), (int64_t)NIL_VALUE);
    check_eq_i64("set nil", rt_closure_set_capture(NIL_VALUE, 0U, ENCODE_INT(1)), 0);
    check_eq_i64("set enum", rt_closure_set_capture(not_closure, 0U, ENCODE_INT(1)), 0);
}

static void test_wide_ints(void)
{
    const int64_t max_inline = ((int64_t)1 << 60) - 1;
    const int64_t min_inline = -((int64_t)1 << 60);

    const int64_t inline_vals[] = {
        0, 1, -1, 42, -42, max_inline, min_inline,
        (int64_t)0xFEDCBA9876543210ULL /* -0x0123456789abcdf0 fits signed 61-bit */
    };
    for (size_t i = 0; i < sizeof(inline_vals) / sizeof(inline_vals[0]); i++) {
        int64_t v = inline_vals[i];
        int64_t boxed = rt_value_int_wide(v);
        check_true("inline stays tagged int", IS_INT((RuntimeValue)boxed));
        check_eq_i64("inline DECODE_INT", DECODE_INT((RuntimeValue)boxed), v);
        check_eq_i64("inline rt_value_as_int_wide", rt_value_as_int_wide(boxed), v);
        check_eq_i64("regular ENCODE_INT decode", rt_value_as_int_wide((int64_t)ENCODE_INT(v)), v);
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

    /* Special values and non-int heap objects. */
    check_eq_i64("nil -> 0", rt_value_as_int_wide((int64_t)NIL_VALUE), 0);
    check_eq_i64("true -> 1", rt_value_as_int_wide((int64_t)TRUE_VALUE), 1);
    check_eq_i64("false -> 0", rt_value_as_int_wide((int64_t)FALSE_VALUE), 0);
    RuntimeValue e = rt_enum_new(3, 1, ENCODE_INT(9));
    check_eq_i64("non-int heap passes through", rt_value_as_int_wide((int64_t)e), (int64_t)e);
    check_eq_i64("heap-null passes through", rt_value_as_int_wide((int64_t)TAG_HEAP), (int64_t)TAG_HEAP);

    /* HEAP_WIDE_UINT box decoding. */
    static _Alignas(16) RuntimeWideUInt u;
    u.hdr.type = HEAP_WIDE_UINT;
    u.hdr.size = (uint32_t)sizeof(RuntimeWideUInt);
    u.value = 0x8000000000000000ULL;
    check_eq_i64("wide uint decode", rt_value_as_int_wide((int64_t)ENCODE_PTR(&u)),
                 (int64_t)0x8000000000000000ULL);
    u.value = 0xFFFFFFFFFFFFFFFFULL;
    check_eq_i64("wide uint max decode", rt_value_as_int_wide((int64_t)ENCODE_PTR(&u)),
                 (int64_t)0xFFFFFFFFFFFFFFFFULL);
}

static int run_all(void)
{
    g_failures = 0;
    test_closures();
    test_wide_ints();
    return g_failures;
}

#ifdef ARM32_BAREMETAL_QEMU
__attribute__((noreturn)) static void qemu_exit(int code)
{
    register uint32_t r0 __asm__("r0") = (uint32_t)code;
    register uint32_t r7 __asm__("r7") = 248U; /* ARM Linux exit_group */
    __asm__ volatile("svc #0" :: "r"(r0), "r"(r7) : "memory");
    for (;;) {}
}

__attribute__((noreturn)) void _start(void)
{
    qemu_exit(run_all());
}
#else
int main(void)
{
    int fails = run_all();
    if (fails) return 1;
    printf("ok\n");
    return 0;
}
#endif
