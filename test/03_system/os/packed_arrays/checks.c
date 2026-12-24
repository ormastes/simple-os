/* Linked into a real x86_64 kernel by packed_arrays.shs, so every rt_ function
 * here is the one the kernel runs. (Compiled Simple reads an array inline and
 * would not call most of them.) Each check runs on a packed [u8] and on an
 * array of tagged slots with the same 16 elements 1..16. */
#include <stddef.h>
#include <stdint.h>
#include "../../common/baremetal_runtime.h"

extern RuntimeValue rt_array_new(RuntimeValue), rt_bytes_alloc_packed_cap(RuntimeValue), rt_array_len(RuntimeValue), rt_len(RuntimeValue);
extern RuntimeValue rt_array_get(RuntimeValue, int64_t), rt_index_get(RuntimeValue, RuntimeValue), rt_tuple_get(RuntimeValue, int64_t);
extern RuntimeValue rt_array_first(RuntimeValue), rt_array_last(RuntimeValue), array_get(RuntimeValue, int64_t);
extern int8_t rt_array_push(RuntimeValue, RuntimeValue), rt_array_set(RuntimeValue, int64_t, RuntimeValue);
extern RuntimeValue rt_index_set(RuntimeValue, RuntimeValue, RuntimeValue), rt_tuple_set(RuntimeValue, int64_t, RuntimeValue);
extern RuntimeValue array_set(RuntimeValue, int64_t, RuntimeValue);
extern RuntimeValue rt_array_pop(RuntimeValue), rt_pop(RuntimeValue), rt_push(RuntimeValue, RuntimeValue), rt_array_remove(RuntimeValue, int64_t);
extern RuntimeValue rt_array_slice(RuntimeValue, int64_t, int64_t), rt_slice(RuntimeValue, int64_t, int64_t, int64_t), rt_bytes_slice(RuntimeValue, int64_t, int64_t);
extern RuntimeValue rt_array_concat(RuntimeValue, RuntimeValue), rt_bytes_concat(RuntimeValue, RuntimeValue);
extern RuntimeValue rt_array_copy(RuntimeValue), rt_array_clone(RuntimeValue), rt_array_clear(RuntimeValue);
extern RuntimeValue rt_native_eq(RuntimeValue, RuntimeValue), rt_native_neq(RuntimeValue, RuntimeValue);
extern RuntimeValue rt_contains(RuntimeValue, RuntimeValue), rt_array_contains(RuntimeValue, RuntimeValue);
extern RuntimeValue rt_array_index_of(RuntimeValue, RuntimeValue), rt_array_last_index_of(RuntimeValue, RuntimeValue);
extern int64_t rt_bytes_u8_at(RuntimeValue, int64_t), rt_bytes_u16_be_at(RuntimeValue, int64_t), rt_bytes_u24_be_at(RuntimeValue, int64_t);
extern RuntimeValue rt_string_from_byte_array(RuntimeValue);
extern void serial_puts(const char *);

#define N 16
#define GUARD 0x5A
static int packed;

static void check(const char *name, int ok)
{
    serial_puts("[packed] "); serial_puts(packed ? "packed " : "slots "); serial_puts(name);
    serial_puts(ok ? " ok\r\n" : " BAD\r\n");
}

static RuntimeArray *arr(RuntimeValue v) { return (RuntimeArray *)DECODE_PTR(v); }

/* The element as it lies in memory, also behind the length. */
static int64_t raw(RuntimeValue v, int i)
{
    return packed ? ((uint8_t *)arr(v)->items)[i] : DECODE_INT(arr(v)->items[i]);
}

/* 1..16, then 16 guard elements directly behind the last one. */
static RuntimeValue make(void)
{
    RuntimeValue v = packed ? rt_bytes_alloc_packed_cap(ENCODE_INT(2 * N)) : rt_array_new(ENCODE_INT(2 * N));
    for (int i = 0; i < 2 * N; i++) {
        int64_t x = i < N ? i + 1 : GUARD;
        if (packed) ((uint8_t *)arr(v)->items)[i] = (uint8_t)x; else arr(v)->items[i] = ENCODE_INT(x);
    }
    arr(v)->len = N;
    return v;
}

/* len elements 1,2,.. except `at`, which is `x`; everything behind is guard. */
static int is(RuntimeValue v, int len, int at, int64_t x)
{
    if (!IS_HEAP(v) || arr(v)->len != (uint64_t)len) return 0;
    for (int i = 0; i < len; i++) if (raw(v, i) != (i == at ? x : i + 1)) return 0;
    for (int i = len; i < 2 * N; i++) if (raw(v, i) != GUARD) return 0;
    return 1;
}
/* The same without guard elements, for results with their own storage. */
static int holds(RuntimeValue v, int first, int len)
{
    if (!IS_HEAP(v) || arr(v)->len != (uint64_t)len) return 0;
    if (packed != ((arr(v)->hdr.gc_flags & 8) != 0)) return 0;
    for (int i = 0; i < len; i++) if (raw(v, i) != first + i) return 0;
    return 1;
}

/* rt_array_get answers a packed byte without a tag, as the compiler does inline
 * and the hosted C runtime does. So byte 3 and "no such element" (nil, 3) look
 * the same there; rt_index_get and rt_tuple_get tag the byte and are clear. */
static RuntimeValue got(int64_t x) { return packed ? x : ENCODE_INT(x); }

static const int64_t outside[] = {N, N + 1, -N - 1, 0x100000000LL, 0x100000001LL, 0xFFFFFFFFLL, INT64_MAX, INT64_MIN};
#define OUTSIDE (sizeof outside / sizeof *outside)

static void run(void)
{
    RuntimeValue a = make(), b = make(), c = make();
    int ok;

    /* Two secrets of equal length that differ in one element. */
    if (packed) ((uint8_t *)arr(c)->items)[N - 1] = 99; else arr(c)->items[N - 1] = ENCODE_INT(99);
    check("different-by-elements", rt_array_len(a) == N && rt_array_len(c) == N && rt_array_get(a, N - 1) != rt_array_get(c, N - 1));
    ok = 1;
    for (int i = 0; i < N; i++) ok &= rt_array_get(a, i) == rt_array_get(b, i) && rt_array_get(a, i) == got(i + 1) && rt_index_get(a, ENCODE_INT(i)) == ENCODE_INT(i + 1);
    check("equal-by-elements", ok);
    check("eq-different", rt_native_eq(a, c) == 0 && rt_native_neq(a, c) == 1);
    check("eq-same", rt_native_eq(a, b) == 1 && rt_native_neq(a, b) == 0);

    check("len", rt_array_len(a) == N && rt_len(a) == N);
    check("get-last", rt_array_get(a, N - 1) == got(N) && rt_index_get(a, ENCODE_INT(N - 1)) == ENCODE_INT(N) &&
                      rt_tuple_get(a, N - 1) == ENCODE_INT(N) && array_get(a, N - 1) == ENCODE_INT(N));
    check("get-negative", rt_array_get(a, -1) == got(N) && rt_array_get(a, -N) == got(1));
    ok = 1;
    for (unsigned i = 0; i < OUTSIDE; i++) ok &= rt_array_get(a, outside[i]) == NIL_VALUE;
    check("get-outside", ok);
    ok = rt_index_get(a, ENCODE_INT(N)) == NIL_VALUE && rt_index_get(a, ENCODE_INT(0x100000000LL)) == NIL_VALUE;
    for (unsigned i = 0; i < OUTSIDE; i++) ok &= rt_tuple_get(a, outside[i]) == NIL_VALUE && array_get(a, outside[i]) == NIL_VALUE;
    check("get-outside-other", ok);
    check("first-last", rt_array_first(a) == ENCODE_INT(1) && rt_array_last(a) == ENCODE_INT(N));
    check("bytes-at", rt_bytes_u8_at(a, N - 1) == N && rt_bytes_u16_be_at(a, N - 2) == 0x0F10 && rt_bytes_u24_be_at(a, N - 3) == 0x0E0F10);
    ok = 1;
    for (unsigned i = 0; i < OUTSIDE; i++)
        ok &= rt_bytes_u8_at(a, outside[i]) == 0 && rt_bytes_u16_be_at(a, outside[i]) == 0 && rt_bytes_u24_be_at(a, outside[i]) == 0;
    check("bytes-at-outside", ok && rt_bytes_u16_be_at(a, N - 1) == 0 && rt_bytes_u24_be_at(a, N - 2) == 0);

    a = make(); check("set-last", rt_array_set(a, N - 1, ENCODE_INT(200)) == 1 && is(a, N, N - 1, 200));
    a = make(); check("set-negative", rt_array_set(a, -1, ENCODE_INT(200)) == 1 && is(a, N, N - 1, 200));
    a = make(); check("index-set-last", rt_index_set(a, ENCODE_INT(N - 1), ENCODE_INT(200)) == 1 && is(a, N, N - 1, 200));
    a = make(); check("tuple-set-last", rt_tuple_set(a, N - 1, ENCODE_INT(200)) == 1 && is(a, N, N - 1, 200));
    a = make(); check("helper-set-last", array_set(a, N - 1, ENCODE_INT(200)) != NIL_VALUE && is(a, N, N - 1, 200));
    a = make(); ok = 1;
    for (unsigned i = 0; i < OUTSIDE; i++) {
        ok &= rt_array_set(a, outside[i], ENCODE_INT(200)) == 0 && rt_tuple_set(a, outside[i], ENCODE_INT(200)) == 0;
        ok &= array_set(a, outside[i], ENCODE_INT(200)) == NIL_VALUE;
    }
    check("set-outside", ok && rt_index_set(a, ENCODE_INT(N), ENCODE_INT(200)) == 0 && is(a, N, -1, 0));

    a = make(); rt_array_push(a, ENCODE_INT(200)); check("push", is(a, N + 1, N, 200));
    a = make(); rt_push(a, ENCODE_INT(200)); check("push-generic", is(a, N + 1, N, 200));
    /* Full storage moves on the next push; the array behind it stays whole. */
    a = make(); b = make(); arr(a)->cap = N; rt_array_push(a, ENCODE_INT(N + 1)); check("push-full", holds(a, 1, N + 1) && is(b, N, -1, 0));
    a = make(); check("pop", rt_array_pop(a) == ENCODE_INT(N) && rt_pop(a) == ENCODE_INT(N - 1) && rt_array_len(a) == N - 2);
    arr(a)->len = 0; check("pop-empty", rt_array_pop(a) == NIL_VALUE && rt_pop(a) == NIL_VALUE && rt_array_len(a) == 0);
    a = make(); check("remove", rt_array_remove(a, 0) == ENCODE_INT(1) && holds(a, 2, N - 1));
    a = make(); check("remove-outside", rt_array_remove(a, N) == NIL_VALUE && rt_array_remove(a, -1) == NIL_VALUE && is(a, N, -1, 0));

    check("slice", holds(rt_array_slice(a, 3, 7), 4, 4) && holds(rt_slice(a, 3, 7, 1), 4, 4) && holds(rt_bytes_slice(a, 3, 4), 4, 4));
    check("slice-end", holds(rt_array_slice(a, N - 1, N + 5), N, 1) && holds(rt_bytes_slice(a, N - 1, INT64_MAX), N, 1) &&
                       rt_array_len(rt_array_slice(a, N, N + 9)) == 0 && rt_array_len(rt_bytes_slice(a, 0x100000000LL, 4)) == 0);
    b = make(); for (int i = 0; i < N; i++) rt_array_set(b, i, ENCODE_INT(N + 1 + i));
    check("concat", holds(rt_array_concat(a, b), 1, 2 * N) && holds(rt_bytes_concat(a, b), 1, 2 * N));
    c = rt_array_copy(a); b = rt_array_clone(a); rt_array_set(a, 0, ENCODE_INT(77));
    check("copy", holds(c, 1, N) && holds(b, 1, N) && rt_array_get(a, 0) == got(77));
    a = make();
    check("contains", rt_contains(a, ENCODE_INT(N)) == 1 && rt_array_contains(a, ENCODE_INT(N)) == 1 &&
                      rt_contains(a, ENCODE_INT(GUARD)) == 0 && rt_array_contains(a, ENCODE_INT(GUARD)) == 0);
    check("index-of", rt_array_index_of(a, ENCODE_INT(5)) == 4 && rt_array_last_index_of(a, ENCODE_INT(5)) == 4 && rt_array_index_of(a, ENCODE_INT(99)) == -1);
    c = rt_string_from_byte_array(a);
    ok = IS_HEAP(c) && ((RuntimeString *)DECODE_PTR(c))->len == N;
    for (int i = 0; ok && i < N; i++) ok = ((RuntimeString *)DECODE_PTR(c))->data[i] == i + 1;
    check("to-text", ok);
    rt_array_clear(a); check("clear", rt_array_len(a) == 0 && rt_array_get(a, 0) == NIL_VALUE);
}

/* Functions that once answered a constant. */
extern RuntimeValue rt_enum_new(RuntimeValue, RuntimeValue, RuntimeValue), rt_enum_new_none(int32_t, int32_t, RuntimeValue);
extern RuntimeValue rt_is_none(RuntimeValue), rt_unwrap_or_self(RuntimeValue), rt_enum_payload(RuntimeValue);
extern int8_t rt_is_none_variant(RuntimeValue);
extern RuntimeValue rt_string_from_cstr(const char *);
extern RuntimeValue rt_string_find(RuntimeValue, RuntimeValue), rt_string_rfind(RuntimeValue, RuntimeValue);
extern RuntimeValue rt_text_to_lower_ascii(RuntimeValue), rt_text_to_upper_ascii(RuntimeValue);
extern int8_t rt_utf8_validate(RuntimeValue);
extern int64_t rt_utf8_find_invalid(RuntimeValue), rt_env_get_i64(RuntimeValue, int64_t);

static void once(const char *name, int ok)
{
    serial_puts("[packed] function "); serial_puts(name); serial_puts(ok ? " ok\r\n" : " BAD\r\n");
}
#define TEXT(s) rt_string_from_cstr(s)

static int utf8(const char *bytes, int len, int64_t bad_at)
{
    RuntimeValue v = rt_bytes_alloc_packed_cap(ENCODE_INT(8));
    for (int i = 0; i < len; i++) rt_array_push(v, ENCODE_INT((uint8_t)bytes[i]));
    return rt_utf8_validate(v) == (bad_at < 0) && rt_utf8_find_invalid(v) == bad_at;
}

/* `state == State.Closed` builds the right side each time. */
extern RuntimeValue rt_x86_64_heap_used_bytes(void);
static int comparisons_keep_the_heap(void)
{
    RuntimeValue state = rt_enum_new(77, 3, NIL_VALUE), other = rt_enum_new(77, 4, NIL_VALUE);
    int equal = 0, unequal = 0;
    RuntimeValue before = rt_x86_64_heap_used_bytes();
    for (int i = 0; i < 1000; i++) {
        equal += rt_native_eq(state, rt_enum_new(77, 3, NIL_VALUE)) == 1;
        unequal += rt_native_eq(state, rt_enum_new(77, 4, NIL_VALUE)) == 0;
    }
    return other != state && equal == 1000 && unequal == 1000 && rt_x86_64_heap_used_bytes() == before;
}

static void functions(void)
{
    RuntimeValue none = rt_enum_new_none(1, 1, NIL_VALUE), other = rt_enum_new_none(77, 5, NIL_VALUE);
    RuntimeValue some0 = rt_enum_new(1, 0, ENCODE_INT(0)), idle = rt_enum_new(77, 0, NIL_VALUE);
    once("none", IS_HEAP(none) && rt_is_none(none) == 1 && rt_is_none_variant(none) == 1 && rt_unwrap_or_self(none) == NIL_VALUE);
    once("none-of-other-enum", IS_HEAP(other) && rt_is_none_variant(other) == 1 && rt_unwrap_or_self(other) == other);
    once("some-zero", rt_is_none(some0) == 0 && rt_is_none_variant(some0) == 0 && rt_unwrap_or_self(some0) == 0);
    once("variant-without-payload", rt_is_none(idle) == 0 && rt_is_none_variant(idle) == 0);
    once("enum-comparisons-keep-the-heap", comparisons_keep_the_heap());
    once("none-is-not-zero", rt_native_eq(none, some0) == 0 && rt_native_eq(none, 0) == 0);
    once("find", rt_string_find(TEXT("a--b--c"), TEXT("--")) == 1 && rt_string_find(TEXT("abc"), TEXT("x")) == -1);
    once("rfind", rt_string_rfind(TEXT("a--b--c"), TEXT("--")) == 4 && rt_string_rfind(TEXT("abc"), TEXT("x")) == -1);
    once("ascii-case", rt_native_eq(rt_text_to_lower_ascii(TEXT("A@Z[z\xC3\x84")), TEXT("a@z[z\xC3\x84")) &&
                       rt_native_eq(rt_text_to_upper_ascii(TEXT("a`z{Z")), TEXT("A`Z{Z")));
    once("utf8-good", utf8("a\xC3\xA9", 3, -1) && utf8("\xE2\x82\xAC", 3, -1) && utf8("\xF0\x9F\x98\x80", 4, -1) && utf8("\xF4\x8F\xBF\xBF", 4, -1) && utf8("", 0, -1));
    once("utf8-bad", utf8("a\x80", 2, 1) && utf8("\xC0\xAF", 2, 0) && utf8("\xE0\x80\xAF", 3, 0) && utf8("\xED\xA0\x80", 3, 0) &&
                     utf8("\xF4\x90\x80\x80", 4, 0) && utf8("ab\xE2\x82", 4, 2) && utf8("\xFF", 1, 0) && utf8("\xC3(", 2, 0));
    once("env-default", rt_env_get_i64(TEXT("X"), -5) == -5);
}

int64_t packed_array_checks(void)
{
    for (packed = 1; packed >= 0; packed--) run();
    functions();
    return 0;
}
