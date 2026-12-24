/* Texts, enums and repeated arrays, asked the way compiled code asks. */
#include <stdint.h>
typedef int64_t i64;
extern i64 serial_println(const char *);
extern i64 rt_string_new(i64, i64), rt_string_len(i64), rt_string_data(i64), rt_string_bytes(i64);
extern i64 rt_string_char_count(i64), rt_string_char_code_at(i64, i64), __simple_rt_string_char_code_at(i64, i64);
extern i64 rt_enum_new(i64, i64, i64), rt_enum_id(i64), rt_enum_discriminant(i64);
extern i64 rt_array_repeat(i64, i64), rt_array_len(i64), rt_array_get(i64, i64), rt_bytes_u8_at(i64, i64);
extern int8_t rt_array_set(i64, i64, i64);
extern void rt_free(void *);
#define NIL 3
#define INT(n) ((i64)(n) << 3)
#define RAW(s) ((i64)(uintptr_t)(s))
#define TEXT(s) rt_string_new(RAW(s), sizeof(s) - 1)
#define CODE __simple_rt_string_char_code_at
#define CHECK(test) do { if (!(test)) { serial_println("RV64_CALLS_FAIL " #test); return 1; } } while (0)

static int texts(void)
{
    /* 1, 2, 3 and 4 bytes, a zero byte, and P: its number divides by 8. */
    static const char bytes[] = "h\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80\0P";
    static const i64 codes[] = {'h', 0xe9, 0x20ac, 0x1f600, 0, 'P'};
    i64 word = TEXT(bytes), list = rt_string_bytes(word);
    CHECK(rt_string_len(word) == 12 && rt_string_char_count(word) == 6);
    CHECK(((const char *)rt_string_data(word))[11] == 'P');
    CHECK(rt_array_len(list) == 12);
    for (int i = 0; i < 12; i++) CHECK(rt_bytes_u8_at(list, i) == (unsigned char)bytes[i]);
    CHECK(rt_array_get(list, 11) == INT('P'));
    for (int i = 0; i < 6; i++) CHECK(CODE(word, i) == codes[i] && rt_string_char_code_at(word, i) == codes[i]);
    static const i64 outside[] = {6, 11, 12, -1, -6, 1LL << 32, (1LL << 32) + 1, INT64_MAX, INT64_MIN};
    for (int i = 0; i < 9; i++) CHECK(CODE(word, outside[i]) == 0);

    /* Long enough for whole words of ASCII, and at every alignment. */
    static const char line[] __attribute__((aligned(8))) = "0123456789abcdefghijklmnopqrstuvwxyz\xc3\xa9Z";
    for (int skip = 0; skip < 9; skip++) {
        i64 rest = RAW(line + skip);
        CHECK(rt_string_len(rest) == 39 - skip && rt_string_data(rest) == rest);
        for (int i = 0; i + skip < 36; i++) CHECK(CODE(rest, i) == line[skip + i]);
        CHECK(CODE(rest, 36 - skip) == 0xe9 && CODE(rest, 37 - skip) == 'Z' && CODE(rest, 38 - skip) == 0);
    }
    /* A character that is cut off counts byte by byte. */
    CHECK(CODE(TEXT("a\xe2\x82"), 1) == 0xe2 && CODE(TEXT("a\xe2\x82"), 2) == 0x82);

    i64 none[] = {TEXT(""), RAW(""), NIL, 0, INT(5), rt_enum_new(1, 0, NIL)};
    for (int i = 0; i < 6; i++) {
        CHECK(rt_string_len(none[i]) == 0 && CODE(none[i], 0) == 0 && CODE(none[i], -1) == 0);
        CHECK(rt_array_len(rt_string_bytes(none[i])) == 0);
        if (i > 1) CHECK(rt_string_data(none[i]) == 0);
    }
    return 0;
}

static int enums(void)
{
    i64 value = rt_enum_new(17, 2371748697U, NIL);
    CHECK(rt_enum_id(value) == 17 && rt_enum_discriminant(value) == 2371748697LL);
    CHECK(rt_enum_id(rt_enum_new(0, 0, NIL)) == 0 && rt_enum_discriminant(rt_enum_new(0, 0, NIL)) == 0);
    /* 0 is an answer of its own, so a value that is no enum gives -1. */
    i64 other[] = {NIL, 0, INT(5), TEXT("enum"), RAW("enum"), RAW("enum" + 1), rt_array_repeat(NIL, 1), 0x7ffffff1};
    for (int i = 0; i < 8; i++) CHECK(rt_enum_id(other[i]) == -1 && rt_enum_discriminant(other[i]) == -1);
    return 0;
}

static int arrays(void)
{
    /* 40 is past the smallest array; 800 reads as 100 when taken for a tagged number. */
    static const i64 counts[] = {0, 1, 8, 16, 17, 40, 800};
    for (int c = 0; c < 7; c++) {
        i64 list = rt_array_repeat(INT(7), counts[c]);
        CHECK(rt_array_len(list) == counts[c] && rt_array_get(list, counts[c]) == NIL);
        for (i64 i = 0; i < counts[c]; i++) CHECK(rt_array_get(list, i) == INT(7));
    }
    CHECK(rt_array_len(rt_array_repeat(INT(7), -1)) == 0 && rt_array_len(rt_array_repeat(INT(7), INT64_MIN)) == 0);
    i64 list = rt_array_repeat(TEXT("a"), 3);
    CHECK(rt_array_set(list, 1, INT(9)) && rt_array_get(list, 0) == rt_array_get(list, 2) && rt_array_get(list, 1) == INT(9));
    /* The heap takes nothing back; what was given back must not harm the rest. */
    rt_free((void *)(uintptr_t)(list & ~7LL));
    rt_free(0);
    i64 next = rt_array_repeat(INT(1), 3);
    CHECK(next != list && rt_array_len(next) == 3 && rt_array_get(next, 2) == INT(1));
    return 0;
}

i64 spl_start(void)
{
    if (texts() || enums() || arrays()) return 1;
    serial_println("RV64_CALLS_OK");
    /* Longer than the heap: this must stop and not come back. */
    rt_array_repeat(INT(7), 1LL << 61);
    serial_println("RV64_CALLS_RETURNED");
    return 0;
}
