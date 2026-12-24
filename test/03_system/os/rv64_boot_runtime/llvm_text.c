/* Exercise the LLVM ABI against the real RV64 runtime and firmware entry. */
#include <stdint.h>
#include <stddef.h>

/* Keep the caller separate so the test crosses the runtime ABI. */
typedef int64_t RuntimeValue;
#define NIL_VALUE ((RuntimeValue)3)
extern RuntimeValue serial_println(const char *);
extern RuntimeValue rt_string_new(RuntimeValue, RuntimeValue);
extern RuntimeValue rt_string_len(RuntimeValue);
extern RuntimeValue rt_array_new(RuntimeValue);
extern int8_t rt_array_push(RuntimeValue, RuntimeValue);
extern RuntimeValue rt_native_eq(RuntimeValue, RuntimeValue);
extern const char *rt_interp_cstr(RuntimeValue);
extern int64_t rt_string_char_count(RuntimeValue);
extern int64_t rt_strlen(const char *);
extern int64_t rt_strcat_tagged(int64_t, int64_t);
extern int64_t __simple_rt_string_byte_at(int64_t, int64_t);
extern int64_t rt_string_contains(int64_t, int64_t);
extern int64_t rt_string_to_int_lenient(int64_t);
extern int64_t rt_array_join_any(int64_t, int64_t);

extern int64_t rt_bytes_u8_at(int64_t, int64_t);
extern int64_t rt_atomic_int_new(int64_t);
extern int64_t rt_atomic_int_load(int64_t);
extern void rt_atomic_int_free(int64_t);
#define CHECK(test) do { if (!(test)) { serial_println("RV64_TEXT_FAIL " #test); return 1; } } while (0)
#define RAW(s) ((RuntimeValue)(uintptr_t)(s))

RuntimeValue spl_start(void)
{
    RuntimeValue device = rt_string_new(RAW("virtio,mmio"), 11);
    CHECK(rt_string_char_count(RAW(rt_interp_cstr(device))) == 11);
    CHECK(rt_string_char_count(device) == 11);
    CHECK(rt_string_char_count(RAW("virtio,mmio")) == 11);
    RuntimeValue utf8 = rt_string_new(RAW("\xc3\xa9\0Z"), 4);
    CHECK(rt_string_char_count(utf8) == 3);
    CHECK(rt_string_char_count(RAW(rt_interp_cstr(utf8))) == 3);
    CHECK(rt_string_char_count(RAW("")) == 0);
    CHECK(rt_string_char_count(NIL_VALUE) == 0);
    static const char raw[] __attribute__((aligned(8))) = "xHello";
    RuntimeValue counted = rt_string_new(RAW("A\0B\377"), 4);
    const char *borrowed = rt_interp_cstr(counted);
    CHECK(rt_strlen(borrowed) == 4);
    CHECK(rt_strlen(raw + 1) == 5);
    CHECK(rt_strlen(NULL) == 0);
    CHECK(__simple_rt_string_byte_at(counted, 3) == 255);
    CHECK(__simple_rt_string_byte_at(RAW(borrowed), 2) == 'B');
    CHECK(__simple_rt_string_byte_at(counted, -1) == 0);
    CHECK(__simple_rt_string_byte_at(counted, 4294967296LL) == 0);
    CHECK(rt_string_contains(counted, rt_string_new(RAW("\0B"), 2)));
    CHECK(!rt_string_contains(counted, RAW("AB")));
    CHECK(rt_string_contains(RAW(raw + 1), RAW("")));
    CHECK(!rt_string_contains(NIL_VALUE, RAW("")));
    CHECK(rt_string_to_int_lenient(rt_string_new(RAW(" \t-42.75"), 8)) == -42);
    CHECK(rt_string_to_int_lenient(RAW("+17x")) == 17);
    CHECK(rt_string_to_int_lenient(RAW("-")) == 0);
    CHECK(rt_string_to_int_lenient(RAW("-9223372036854775808")) == INT64_MIN);
    CHECK(rt_string_to_int_lenient(RAW("92233720368547758080")) == INT64_MAX);
    CHECK(rt_string_to_int_lenient(RAW("-92233720368547758090")) == INT64_MIN);

    RuntimeValue concatenated = rt_strcat_tagged(RAW(raw + 1), counted);
    CHECK(rt_string_len(concatenated) == 9);
    CHECK(rt_string_contains(concatenated, rt_string_new(RAW("oA\0B"), 4)));
    RuntimeValue array = rt_array_new(0);
    CHECK(rt_string_len(rt_array_join_any(array, RAW(","))) == 0);
    CHECK(rt_array_push(array, counted));
    CHECK(rt_array_push(array, RAW(raw + 1)));
    CHECK(rt_array_push(array, RAW(borrowed)));
    RuntimeValue joined = rt_array_join_any(array, rt_string_new(RAW(":\0"), 2));
    RuntimeValue expected = rt_string_new(RAW("A\0B\377:\0Hello:\0A\0B\377"), 17);
    CHECK(rt_native_eq(joined, expected));
    CHECK(rt_strlen(rt_interp_cstr(joined)) == 17);
    RuntimeValue bytes = rt_array_new(0);
    CHECK(rt_array_push(bytes, 8 << 3));
    CHECK(rt_array_push(bytes, 255 << 3));
    CHECK(rt_bytes_u8_at(bytes, 0) == 8);
    CHECK(rt_bytes_u8_at(bytes, -1) == 255);
    CHECK(rt_bytes_u8_at(bytes, 2) == 0);
    CHECK(rt_bytes_u8_at(bytes, INT64_MIN) == 0);
    /* A malformed external array must never send the reader to MMIO. */
    uint64_t *layout = (uint64_t *)(uintptr_t)(bytes & ~7LL);
    uint64_t saved_cap = layout[2], saved_items = layout[3];
    layout[2] = 1;
    CHECK(rt_bytes_u8_at(bytes, 0) == 0);
    layout[2] = saved_cap;
    layout[3] = 0x10000000;
    CHECK(rt_bytes_u8_at(bytes, 0) == 0);
    layout[3] = saved_items;
    int64_t cell = rt_atomic_int_new(16);
    CHECK(cell && rt_atomic_int_load(cell) == 16);
    rt_atomic_int_free(cell);
    int64_t recycled = rt_atomic_int_new(-8);
    CHECK(recycled == cell && rt_atomic_int_load(recycled) == -8);
    rt_atomic_int_free(recycled);
    serial_println("RV64_LLVM_TEXT_OK");
    return 0;
}
