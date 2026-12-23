/* Linked into a real x86_64 kernel by wide_values.shs: 64-bit integers as
 * tagged values and in the arrays that compiled code hands to the runtime. */
#include <stddef.h>
#include <stdint.h>
#include "../../common/baremetal_runtime.h"

extern RuntimeValue rt_value_int(RuntimeValue), rt_value_as_int(RuntimeValue), rt_value_unbox_int(RuntimeValue);
extern RuntimeValue rt_value_u64(RuntimeValue), rt_value_as_u64(RuntimeValue), rt_value_to_string(RuntimeValue);
extern RuntimeValue rt_native_eq(RuntimeValue, RuntimeValue), rt_hash(RuntimeValue), rt_value_is_int(RuntimeValue), rt_is_int(RuntimeValue);
extern RuntimeValue rt_lt(RuntimeValue, RuntimeValue), rt_sub(RuntimeValue, RuntimeValue);
extern RuntimeValue rt_array_new(RuntimeValue), rt_array_new_with_cap_u64(int64_t), rt_array_get(RuntimeValue, int64_t);
extern RuntimeValue rt_array_min(RuntimeValue), rt_array_max(RuntimeValue), rt_array_sort(RuntimeValue), rt_array_copy(RuntimeValue);
extern RuntimeValue rt_array_concat(RuntimeValue, RuntimeValue), rt_array_remove(RuntimeValue, int64_t), rt_slice(RuntimeValue, int64_t, int64_t, int64_t);
extern int8_t rt_array_push(RuntimeValue, RuntimeValue), rt_typed_words_u64_push(RuntimeValue, int64_t), rt_typed_words_u64_set(RuntimeValue, int64_t, int64_t);
extern int64_t rt_array_write_span(RuntimeValue, RuntimeValue, int64_t, int64_t, int64_t), rt_array_fill_span(RuntimeValue, int64_t, int64_t, int64_t);
extern RuntimeValue rt_string_from_cstr(const char *), rt_typed_words_u32_at(RuntimeValue, RuntimeValue);
extern void serial_puts(const char *);

static void check(const char *name, int ok)
{
    serial_puts("[wide] "); serial_puts(name); serial_puts(ok ? " ok\r\n" : " BAD\r\n");
}

/* Every power of two, its neighbours and their negatives; no two are equal
 * for i > 1. */
#define N 256
static int64_t sample(int i)
{
    uint64_t bit = 1ULL << (i % 64);
    return (int64_t)(i < 64 ? bit : i < 128 ? 0 - bit : i < 192 ? bit - 1 : ~bit);
}
static int64_t word(RuntimeValue v, int64_t i) { return rt_value_as_u64(rt_array_get(v, i)); }
static int is(RuntimeValue v, int64_t i, const char *s) { return rt_native_eq(rt_value_to_string(rt_array_get(v, i)), rt_string_from_cstr(s)) != 0; }

static int all(RuntimeValue v)
{
    int wrong = 0;
    for (int i = 0; i < N; i++) wrong += word(v, i) != sample(i);
    return !wrong;
}

/* words: raw [u64] storage; otherwise tagged slots. */
static RuntimeValue make(int words)
{
    RuntimeValue v = words ? rt_array_new_with_cap_u64(0) : rt_array_new(ENCODE_INT(0));
    for (int i = 0; i < N; i++) if (words) rt_typed_words_u64_push(v, sample(i)); else rt_array_push(v, rt_value_int(sample(i)));
    return v;
}

int64_t wide_value_checks(void)
{
    int as_int = 0, unboxed = 0, kinds = 0, equal = 0, hash = 0;
    for (int i = 0; i < N; i++) {
        RuntimeValue v = rt_value_int(sample(i)), u = rt_value_u64(sample(i));
        as_int += rt_value_as_int(v) != sample(i);
        unboxed += rt_value_unbox_int(v) != sample(i);
        kinds += rt_value_is_int(v) != 1 || rt_is_int(v) != 1;
        equal += !rt_native_eq(v, u) || !rt_native_eq(u, v) || rt_native_eq(v, rt_value_int(sample(i) ^ (1LL << 62)));
        hash += rt_hash(v) != rt_hash(u);
    }
    check("value-as-int", !as_int);
    check("value-unbox-int", !unboxed);
    check("value-is-int", !kinds);
    check("value-equal", !equal);
    check("value-hash", !hash);
    check("negative-less", rt_lt(ENCODE_INT(-5), ENCODE_INT(3)) == TRUE_VALUE && rt_lt(ENCODE_INT(3), ENCODE_INT(-5)) == FALSE_VALUE);
    check("negative-sub", rt_sub(ENCODE_INT(-5), ENCODE_INT(3)) == ENCODE_INT(-8));

    RuntimeValue slots = make(0), words = make(1);
    check("slots", all(slots));
    check("words", all(words));
    check("text-signed", is(slots, 62, "4611686018427387904") && is(slots, 64 + 62, "-4611686018427387904") && is(slots, 64, "-1"));
    check("text-unsigned", is(words, 63, "9223372036854775808") && is(words, 64, "18446744073709551615"));
    check("copy", all(rt_array_copy(slots)) && all(rt_array_copy(words)));
    check("slice", all(rt_slice(words, 0, N, 1)) && all(rt_slice(slots, 0, N, 1)));
    RuntimeValue joined = rt_array_concat(words, words);
    check("concat", all(joined) && all(rt_slice(joined, N, 2 * N, 1)));
    check("remove", rt_value_as_u64(rt_array_remove(joined, 63)) == sample(63) && word(joined, 63) == sample(64));
    RuntimeValue to_slots = rt_array_copy(slots), to_words = rt_array_copy(words);
    rt_array_fill_span(to_slots, 0, N, 7); rt_array_fill_span(to_words, 0, N, 1LL << 63);
    check("fill", word(to_slots, 9) == 7 && word(to_words, 9) == INT64_MIN);
    rt_array_write_span(to_slots, words, 0, 0, N); rt_array_write_span(to_words, slots, 0, 0, N);
    check("write-span", all(to_slots) && all(to_words));
    check("set", rt_typed_words_u64_set(to_slots, 3, 1LL << 61) == 1 && rt_typed_words_u64_set(to_words, 3, -1) == 1 &&
                 word(to_slots, 3) == 1LL << 61 && word(to_words, 3) == -1);
    check("u32-at", rt_typed_words_u32_at(words, 31) == 0x80000000LL && rt_typed_words_u32_at(words, 128 + 40) == 0xFFFFFFFFLL &&
                    rt_typed_words_u32_at(slots, 128 + 62) == 0xFFFFFFFFLL);
    check("min-max", rt_value_as_int(rt_array_min(slots)) == INT64_MIN && rt_value_as_int(rt_array_max(slots)) == INT64_MAX &&
                     rt_value_as_u64(rt_array_min(words)) == 0 && rt_value_as_u64(rt_array_max(words)) == -1);
    rt_array_sort(slots); rt_array_sort(words);
    int order = 0;
    for (int i = 1; i < N; i++) order += word(slots, i - 1) > word(slots, i) || (uint64_t)word(words, i - 1) > (uint64_t)word(words, i);
    check("sort", !order);
    return 0;
}
