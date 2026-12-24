/* Built by x86_64_value_helpers_kinds_test.shs with the real function bodies. */
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

typedef int64_t V;
#define INT(v) ((V)((uint64_t)(int64_t)(v) << 3))
#define NIL 3
#define YES 11
#define NO 19

V rt_value_int(V), rt_value_u64(V), rt_value_as_int(V), rt_string_from_cstr(const char *), rt_value_to_string(V), rt_string_data(V);
V rt_array_new(V), rt_array_new_with_cap_u64(int64_t), rt_array_get(V, V), rt_value_format_string(V, V, V);
int8_t rt_array_push(V, V), rt_typed_words_u64_push(V, int64_t), rt_array_set_len_known(V, int64_t);
V rt_any_add(V, V), rt_native_eq(V, V), rt_native_cmp(V, V);

static char out[1 << 16];
static size_t used;
void serial_putchar(char c) { if (used + 1 < sizeof out) { out[used++] = c; out[used] = 0; } }
void serial_puts(const char *s) { while (*s) serial_putchar(*s++); }
void serial_put_hex(uint64_t v) { char b[20]; snprintf(b, sizeof b, "%llx", (unsigned long long)v); serial_puts(b); }
void rt_array_range_fail(void) { abort(); }
V rt_bytes_alloc_packed_cap(V), rt_array_slice(V, int64_t, int64_t), rt_slice(V, V, V, V), rt_array_concat(V, V);
int8_t rt_array_set(V, V, V);
V rt_index_get(V, V);
int pushes;

static int checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("BAD line %d: %s\n", __LINE__, #c); } } while (0)
static int is(V text, const char *want) { return (text & 7) == 1 && !strcmp((const char *)(uintptr_t)rt_string_data(text), want); }
static V fmt(V v, const char *spec) { return rt_value_format_string(v, (V)(uintptr_t)spec, (V)strlen(spec)); }

#define ONE(X) X(rt_string_len) X(rt_string_data) X(rt_value_to_string) X(rt_to_string) X(rt_is_int) X(rt_print) X(rt_debug_dump) \
    X(rt_not) X(rt_bitnot) X(rt_neg) X(rt_type_of) X(rt_to_int) X(rt_to_bool) X(rt_hash) X(rt_value_as_int) X(rt_value_as_bool) \
    X(rt_value_truthy) X(rt_value_is_int) X(rt_value_type) X(rt_value_as_u64) X(rt_value_unbox_int) X(rt_array_min) X(rt_array_max) X(rt_array_sort)
#define TWO(X) X(rt_string_concat) X(rt_string_eq) X(rt_any_add) X(rt_add) X(rt_sub) X(rt_mul) X(rt_div) X(rt_mod) X(rt_eq) X(rt_ne) \
    X(rt_lt) X(rt_gt) X(rt_le) X(rt_ge) X(rt_and) X(rt_or) X(rt_shl) X(rt_shr) X(rt_bitand) X(rt_bitor) X(rt_bitxor) \
    X(rt_native_eq) X(rt_native_cmp) X(rt_value_compare) X(rt_text_cmp_any) X(rt_hash_combine) X(rt_index_get) \
    X(rt_value_lt) X(rt_value_add) X(rt_value_sub) X(rt_value_mul) X(rt_value_div) X(rt_array_contains) X(rt_array_index_of) X(rt_array_concat)
#define DECLARE1(f) V f(V);
#define DECLARE2(f) V f(V, V);
ONE(DECLARE1) TWO(DECLARE2)
void rt_print_value(V), rt_print_int(V);
V rt_pow(V, V), rt_index_set(V, V, V);

/* A number of the test as the kernel's compiler would hand it over. */
typedef struct { int is_unsigned; int64_t bits; } Number;
static V make(Number n) { return n.is_unsigned ? rt_value_u64(n.bits) : rt_value_int(n.bits); }
static __int128 exact(Number n) { return n.is_unsigned ? (__int128)(uint64_t)n.bits : (__int128)n.bits; }

/* Slices and concatenations of every element kind. */
enum { BYTES, WORDS, SLOTS, STORAGES, LONG = 70 };
/* Slots hold small and boxed integers and text; words use all 64 bits. */
static V element(int storage, int i)
{
    if (storage == BYTES) return INT((i * 37 + 1) & 0xFF);
    if (storage == WORDS) return rt_value_u64((uint64_t)(i + 1) * 0x9E3779B97F4A7C15ULL);
    return i % 3 == 0 ? INT(-i) : i % 3 == 1 ? rt_value_int((1LL << 62) + i) : rt_string_from_cstr("abc");
}
static V filled(int storage, int count)
{
    V a = storage == BYTES ? rt_bytes_alloc_packed_cap(INT(count)) : storage == WORDS ? rt_array_new_with_cap_u64(count) : rt_array_new(INT(count));
    for (int i = 0; i < count; i++) rt_array_push(a, element(storage, i));
    return a;
}
static uint64_t length(V a) { return ((uint64_t *)(uintptr_t)(a & ~7LL))[1]; }
static void *storage_of(V a) { return ((void **)(uintptr_t)(a & ~7LL))[3]; }
static int kind_of(V a) { int flags = ((uint8_t *)(uintptr_t)(a & ~7LL))[1]; return flags & 8 ? BYTES : flags & 16 ? WORDS : SLOTS; }
/* got[at..at + count] is the source's elements from `from` on. */
static int same(V got, int at, int storage, int from, int count)
{
    for (int i = 0; i < count; i++) {
        V want = element(storage, from + i), have = rt_index_get(got, INT(at + i));
        if (!rt_native_eq(have, want)) return 0;
    }
    return 1;
}
static int stops(V a, V b)
{
    fflush(stdout);
    pid_t child = fork();
    if (!child) { close(2); rt_array_concat(a, b); _exit(0); }
    int status = 0;
    waitpid(child, &status, 0);
    return WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT;
}
static void copies(void)
{
    int bad = 0;
    for (int s = 0; s < STORAGES; s++) {
        V a = filled(s, LONG);
        for (int from = 0; from <= LONG; from++) for (int to = 0; to <= LONG + 2; to++) {
            int end = to > LONG ? LONG : to, count = end > from ? end - from : 0;
            V got[] = { rt_array_slice(a, from, to), rt_slice(a, from, to, 1) };
            for (int g = 0; g < 2; g++)
                bad += length(got[g]) != (uint64_t)count || kind_of(got[g]) != s || storage_of(got[g]) == storage_of(a) || !same(got[g], 0, s, from, count);
        }
        /* The whole array is a copy: a write to one does not reach the other. */
        V whole = rt_array_slice(a, 0, LONG);
        rt_array_set(whole, 5, INT(9));
        bad += !same(a, 0, s, 0, LONG) || rt_value_as_int(rt_index_get(whole, INT(5))) != 9;
        rt_array_push(whole, INT(1));
        bad += length(whole) != LONG + 1 || length(a) != LONG;
        V back = rt_slice(a, LONG - 1, 0, -1), third = rt_slice(a, 0, LONG, 3), last = rt_slice(a, -4, LONG, 1);
        bad += length(back) != LONG - 1 || !rt_native_eq(rt_index_get(back, 0), element(s, LONG - 1));
        bad += length(third) != LONG / 3 + 1 || !rt_native_eq(rt_index_get(third, INT(2)), element(s, 6)) || length(last) != 4 || !same(last, 0, s, LONG - 4, 4);
        for (int t = 0; t < STORAGES; t++) {
            int sizes[] = { 0, 1, 7, 8, 33, LONG };
            for (int i = 0; i < 6; i++) for (int k = 0; k < 6; k++) {
                V x = filled(s, sizes[i]), y = filled(t, sizes[k]), both = rt_array_concat(x, y);
                bad += length(both) != (uint64_t)(sizes[i] + sizes[k]) || kind_of(both) != (s == BYTES ? t : s);
                bad += storage_of(both) == storage_of(x) || storage_of(both) == storage_of(y);
                /* Text has no place in packed storage. */
                if (s == t || (s != SLOTS && t != SLOTS)) bad += !same(both, 0, s, 0, sizes[i]) || !same(both, sizes[i], t, 0, sizes[k]);
            }
            V x = filled(s, 3), y = filled(t, 3);
            uint64_t *len = (uint64_t *)(uintptr_t)(y & ~7LL) + 1;
            *len = UINT64_MAX - 1; bad += !stops(x, y); /* the sum wraps to 1 */
            *len = 1ULL << 60; bad += !stops(x, y);     /* the size wraps */
        }
        V twice = rt_array_concat(a, a);
        bad += !same(twice, 0, s, 0, LONG) || !same(twice, LONG, s, 0, LONG);
    }
    CHECK(!bad);
    if (bad) printf("%d bad copies\n", bad);
    V bytes = filled(BYTES, LONG), words = filled(WORDS, LONG), slots = filled(SLOTS, LONG);
    pushes = 0;
    rt_array_slice(bytes, 1, LONG); rt_slice(bytes, 1, LONG, 1); rt_array_concat(bytes, bytes);
    CHECK(pushes == 0);
    pushes = 0;
    rt_array_slice(words, 1, LONG); rt_slice(words, 1, LONG, 1); rt_array_concat(words, words);
    CHECK(pushes == 0);
    pushes = 0;
    rt_array_slice(slots, 1, LONG); rt_slice(slots, 1, LONG, 1); rt_array_concat(slots, slots);
    CHECK(pushes == 2 * (LONG - 1) + 2 * LONG);
}

int main(int argc, char **argv)
{
    int numbers_only = argc > 1 && !strcmp(argv[1], "numbers");
    V text = rt_string_from_cstr("abc"), words = rt_array_new_with_cap_u64(4), slots = rt_array_new(INT(4));
    rt_typed_words_u64_push(words, 3); rt_typed_words_u64_push(words, -1); rt_typed_words_u64_push(words, 1LL << 62);
    rt_array_push(slots, INT(3)); rt_array_push(slots, rt_value_int(-(1LL << 62))); rt_array_push(slots, INT(5));
    /* 48 and 2^62+48: as the length of a text, a copy past the object. */
    V kind[] = { INT(0), INT(7), INT(-7), rt_value_int((1LL << 62) + 48), rt_value_int(INT64_MIN), rt_value_u64(48), rt_value_u64(-1), text, words, slots, NIL, YES, NO };
    enum { KINDS = sizeof kind / sizeof *kind };
    int calls = 0;
    for (int i = 0; i < KINDS && !numbers_only; i++) {
#define CALL1(f) f(kind[i]); calls++;
        ONE(CALL1)
        rt_print_value(kind[i]); rt_print_int(kind[i]); calls += 2;
        for (const char *s = "dxXobfs"; *s; s++) { char spec[2] = { *s, 0 }; fmt(kind[i], spec); calls++; }
        for (int k = 0; k < KINDS; k++) {
#define CALL2(f) f(kind[i], kind[k]); calls++;
            TWO(CALL2)
        }
        rt_pow(kind[i], INT(3)); rt_index_set(kind[i], INT(0), INT(3)); calls += 2;
    }

    /* Numbers: every operator against 128-bit arithmetic. */
    Number n[] = { {0, 0}, {0, 1}, {0, -1}, {0, 48}, {0, (1LL << 60) - 1}, {0, 1LL << 60}, {0, -(1LL << 60) - 1}, {0, (1LL << 62) + 48},
                   {0, INT64_MAX}, {0, INT64_MIN}, {1, 0}, {1, 48}, {1, INT64_MAX}, {1, INT64_MIN}, {1, -1} };
    int wrong = 0;
    for (size_t i = 0; i < sizeof n / sizeof *n; i++) for (size_t k = 0; k < sizeof n / sizeof *n; k++) {
        V a = make(n[i]), b = make(n[k]);
        __int128 x = exact(n[i]), y = exact(n[k]);
        uint64_t p = (uint64_t)n[i].bits, q = (uint64_t)n[k].bits;
        int sign = x < y ? -1 : x > y;
#define SAME(call, want) do { if (rt_value_as_int(call) != (int64_t)(want)) { wrong++; if (wrong < 20) printf("BAD %s of %zu, %zu\n", #call, i, k); } } while (0)
        SAME(rt_add(a, b), p + q); SAME(rt_any_add(a, b), p + q); SAME(rt_value_add(a, b), p + q);
        SAME(rt_sub(a, b), p - q); SAME(rt_value_sub(a, b), p - q); SAME(rt_mul(a, b), p * q); SAME(rt_value_mul(a, b), p * q);
        SAME(rt_bitand(a, b), p & q); SAME(rt_bitor(a, b), p | q); SAME(rt_bitxor(a, b), p ^ q);
        SAME(rt_shl(a, b), p << (q & 63)); SAME(rt_neg(a), 0 - p); SAME(rt_bitnot(a), ~p); SAME(rt_to_int(a), p);
        if (p != q && x >= 0 && y > 0) { SAME(rt_div(a, b), x / y); SAME(rt_mod(a, b), x % y); SAME(rt_value_div(a, b), x / y); }
#define TRUTH(call, want) do { V got = call; if (got != (want)) { wrong++; if (wrong < 20) printf("BAD %s of %zu, %zu\n", #call, i, k); } } while (0)
        TRUTH(rt_native_cmp(a, b), sign); TRUTH(rt_value_compare(a, b), sign); TRUTH(rt_native_eq(a, b), sign == 0);
        TRUTH(rt_eq(a, b), sign ? NO : YES); TRUTH(rt_ne(a, b), sign ? YES : NO);
        TRUTH(rt_lt(a, b), sign < 0 ? YES : NO); TRUTH(rt_gt(a, b), sign > 0 ? YES : NO); TRUTH(rt_value_lt(a, b), sign < 0);
        TRUTH(rt_le(a, b), sign <= 0 ? YES : NO); TRUTH(rt_ge(a, b), sign >= 0 ? YES : NO);
        TRUTH(rt_not(a), p ? NO : YES); TRUTH(rt_value_truthy(a), p != 0); TRUTH(rt_to_bool(a), p ? YES : NO);
        TRUTH(rt_and(a, b), p && q ? YES : NO); TRUTH(rt_or(a, b), p || q ? YES : NO);
        if (sign == 0) TRUTH(rt_hash(a), rt_hash(b));
    }
    CHECK(!wrong);
    if (numbers_only) { printf("%d wrong numbers\n", wrong); return wrong != 0; }

    V big = rt_value_int((1LL << 62) + 48);
    CHECK(is(rt_any_add(text, big), "abc4611686018427387952"));
    CHECK(is(rt_any_add(INT(-5), text), "-5abc"));
    CHECK(is(rt_any_add(text, text), "abcabc") && is(rt_any_add(text, NIL), "abc"));
    CHECK(is(rt_value_to_string(rt_value_u64(-1)), "18446744073709551615") && is(rt_value_to_string(rt_value_u64(48)), "48"));
    CHECK(is(fmt(rt_value_u64(255), "x"), "ff") && is(fmt(rt_value_u64(255), "d"), "255"));
    CHECK(is(fmt(big, "x"), "4000000000000030") && is(fmt(big, "d"), "4611686018427387952"));
    CHECK(is(fmt(rt_value_u64(-1), "d"), "18446744073709551615") && is(fmt(rt_value_int(INT64_MIN), "d"), "-9223372036854775808"));
    CHECK(is(rt_value_type(big), "int") && is(rt_type_of(big), "int"));
    CHECK(rt_value_as_bool(NO) == 0 && rt_value_as_bool(YES) == 1);
    used = 0; rt_print_value(big); CHECK(!strcmp(out, "4611686018427387952"));
    used = 0; rt_print(rt_value_u64(-1)); CHECK(!strcmp(out, "18446744073709551615"));

    /* The word 3 is a number like any other, but not one nobody stored. */
    V fresh = rt_array_new_with_cap_u64(40);
    CHECK(rt_array_set_len_known(fresh, 40) == 1);
    int left = 0;
    for (int i = 0; i < 40; i++) left += rt_value_as_int(rt_array_get(fresh, i)) != 0;
    CHECK(!left);
    copies();
    printf("%s x86_64 value helpers: %d calls, %d checks, %d wrong results\n", fails ? "FAIL" : "PASS", calls, checks, wrong);
    return fails != 0;
}
