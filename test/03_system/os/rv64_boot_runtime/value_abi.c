/* Link as a separate translation unit to exercise the LLVM runtime ABI. */
#include <stdint.h>
extern int64_t rt_enum_new(int64_t, int64_t, int64_t);
extern int64_t rt_enum_new_none(int64_t, int64_t, int64_t);
extern int8_t rt_is_none(int64_t), rt_is_none_variant(int64_t), rt_is_some(int64_t);
extern int64_t rt_unwrap_or_self(int64_t);
extern int64_t rt_value_int_wide(int64_t), rt_value_as_int_wide(int64_t);
extern int64_t rt_value_u64_compact(int64_t), rt_value_as_u64(int64_t);
extern int64_t __simple_intrinsic_bounds_check(int64_t, int64_t);
extern int64_t rt_dict_new(int64_t), rt_dict_get(int64_t, int64_t), rt_dict_len(int64_t);
extern int8_t rt_dict_set(int64_t, int64_t, int64_t);
extern int64_t rt_len(int64_t), rt_raw_i64_to_string(int64_t), rt_strcat_tagged(int64_t, int64_t);
extern int64_t rt_string_new(int64_t, int64_t), rt_string_eq(int64_t, int64_t), rt_string_to_int(int64_t);
extern int64_t rt_array_new(int64_t), rt_bytes_u8_at(int64_t, int64_t), rt_typed_words_u64_at(int64_t, int64_t);
extern int8_t rt_array_push(int64_t, int64_t);

static void say(const char *p)
{
    volatile uint8_t *uart = (volatile uint8_t *)0x10000000;
    while (*p) {
        while (!(uart[5] & 32U)) {}
        uart[0] = *p++;
    }
}

int64_t spl_start(void)
{
    const int64_t nil = 3;
    const int64_t value = 42 << 3;
    int64_t some = rt_enum_new(1, 0, value);
    int64_t absent = rt_enum_new(1, 1, nil);
    int64_t hashed = rt_enum_new(1, 2371748697U, nil);
    int64_t ordinary = rt_enum_new(17, 1, nil);
    int64_t named = rt_enum_new_none(17, 9, nil);
    if (absent == nil || hashed == nil || named == nil || ordinary == nil ||
        !rt_is_none(nil) || !rt_is_none(absent) || !rt_is_none(hashed) ||
        rt_is_none(some) || !rt_is_some(some) || rt_is_some(absent) ||
        !rt_is_none_variant(named) || rt_is_none(named) || rt_is_none_variant(ordinary) ||
        rt_unwrap_or_self(ordinary) != ordinary || rt_unwrap_or_self(some) != value ||
        rt_unwrap_or_self(value) != value || rt_value_as_int_wide(some) != some)
        return 1;
    const int64_t limit = INT64_C(1) << 60;
    const int64_t cases[] = {INT64_MIN, -limit-1, -limit, -1, 0, limit-1, limit, INT64_MAX};
    for (int i = 0; i < 8; ++i) {
        int64_t tagged = rt_value_int_wide(cases[i]);
        if (rt_value_as_int_wide(tagged) != cases[i]) return 2;
        if ((tagged & 7) != (cases[i] < -limit || cases[i] >= limit)) return 3;
    }
    const uint64_t unsigned_cases[] = {0, 42, (uint64_t)limit - 1, (uint64_t)limit, INT64_MAX, UINT64_C(1) << 63, UINT64_MAX};
    for (int i = 0; i < 7; ++i) {
        int64_t tagged = rt_value_u64_compact((int64_t)unsigned_cases[i]);
        if ((uint64_t)rt_value_as_u64(tagged) != unsigned_cases[i]) return 9;
        /* A number below 2^60 stays in the word; a larger one is a heap box. */
        if ((tagged & 7) != (unsigned_cases[i] >= (uint64_t)limit)) return 10;
    }
    if (__simple_intrinsic_bounds_check(0, 1)) return 4;
    int64_t text = rt_raw_i64_to_string(INT64_MIN);
    int64_t same = rt_strcat_tagged((int64_t)(uintptr_t)"-9223372036", rt_string_new((int64_t)(uintptr_t)"854775808", 9));
    if (!rt_string_eq(text, same) || rt_len(text) != 20 || rt_string_to_int(rt_raw_i64_to_string(-71)) != -71) return 6;
    int64_t dict = rt_dict_new(0);
    if (!rt_dict_set(dict, text, value) || !rt_dict_set(dict, same, 43 << 3) || rt_dict_len(dict) != 1 ||
        rt_len(dict) != 1 || rt_dict_get(dict, text) != 43 << 3 || rt_dict_get(dict, value) != nil) return 7;
    int64_t words = rt_array_new(4 << 3);
    rt_array_push(words, 300 << 3);
    if (rt_typed_words_u64_at(words, 0) != 300 || rt_bytes_u8_at(words, 0) != (300 & 255) || rt_bytes_u8_at(words, 1)) return 8;
    say("RV64_VALUE_ABI_OK\n");
    __simple_intrinsic_bounds_check(-1, 1);
    say("RV64_BOUNDS_RETURNED\n");
    return 5;
}
