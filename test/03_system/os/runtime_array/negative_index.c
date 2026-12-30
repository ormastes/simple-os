/* One table for every runtime, 64-bit and 32-bit: in the language -1 to -len count from
 * the end (syntax_quick_reference.md of ormastes/simple, "Negative Indexing"), for reads and
 * writes of every element type and for s[i] of a text. Below -len an index is outside, like
 * len itself. check.c and core_runtime_32bit/harness.c call negative_index_table() on an
 * array of 1, 2, 3, 4, 5 with room for 8. The table runs once more with that array empty.
 *
 * A function is compared with its own answers at 0 to 4 and at 5, because the runtimes
 * pack items and answer "outside" differently. One that a runtime lacks is skipped; the
 * caller compares the number of rows with the number it knows. */
typedef long long i64;
typedef unsigned long long u64;
#if defined(__i386__) || (defined(__riscv) && __riscv_xlen == 32)
typedef unsigned Array;   /* an array argument is one register or stack word */
#else
typedef i64 Array;
#endif
#if __SIZEOF_POINTER__ == 4
#define TEXT_DATA 12
#elif !defined(TEXT_DATA)
#define TEXT_DATA 16
#endif
#define WEAK __attribute__((weak))
#define INT(v) ((i64)((u64)(v) << 3))

void negative_index_wrong(const char *what, i64 index);

extern i64 rt_array_get(Array a, i64 i) WEAK, rt_array_get_text(Array a, i64 i) WEAK;
extern i64 rt_bytes_u8_at(Array a, i64 i) WEAK, rt_index_get(i64 a, i64 i) WEAK;
extern i64 rt_typed_words_u32_at(Array a, i64 i) WEAK, rt_typed_words_u64_at(Array a, i64 i) WEAK;
extern double rt_typed_f64_at(Array a, i64 i) WEAK;
/* What a writer answers differs; the table looks at the items. */
extern void rt_array_set(Array a, i64 i, i64 v) WEAK, rt_array_set_text(Array a, i64 i, i64 v) WEAK;
extern void rt_bytes_u8_set(Array a, i64 i, i64 v) WEAK, rt_index_set(i64 a, i64 i, i64 v) WEAK;
extern void rt_typed_words_u32_set(Array a, i64 i, i64 v) WEAK, rt_typed_words_u64_set(Array a, i64 i, i64 v) WEAK;
extern void rt_typed_f64_set(Array a, i64 i, double v) WEAK;
extern i64 rt_tuple_get(i64 a, i64 i) WEAK, rt_string_char_at(i64 s, i64 i) WEAK;
extern void rt_tuple_set(i64 a, i64 i, i64 v) WEAK;

/* Below -len, and values that only look like a small negative index in 32 bits. */
#define SMALLEST (-0x7fffffffffffffffLL - 1)
static const i64 outside[] = { SMALLEST, -6, -8, -10, -11, -1000, -(1LL << 32), -(1LL << 32) - 1, (1LL << 32) - 1, (1LL << 32) - 5 };
#define OUTSIDE (int)(sizeof outside / sizeof *outside)

static int len; /* of the array: 5 or 0 */

/* The smallest number has no tagged form; its bits are the smallest tagged number. */
static i64 tagged(i64 i) { return i == SMALLEST ? i : INT(i); }
static i64 get_index(Array a, i64 i) { return rt_index_get(a, tagged(i)); }
#ifdef STOPS_OUTSIDE
/* This runtime stops the kernel at a write outside an array. The function below takes the
 * place of its stop and goes back to set_index: the stop must come for every index outside
 * and for no other one, and the table then looks whether something was written before it. */
static void *before_stop[5];
static volatile int stops;
i64 __simple_intrinsic_bounds_check(i64 index, i64 length)
{
    if (index >= 0 && index < length) return 0;
    stops++;
    __builtin_longjmp(before_stop, 1);
}
static void set_index(Array a, i64 i, i64 v)
{
    stops = 0;
    if (!__builtin_setjmp(before_stop)) rt_index_set(a, tagged(i), v);
    if (stops != (i < -len || i >= len)) negative_index_wrong("rt_index_set, stop", i);
}
#else
static void set_index(Array a, i64 i, i64 v) { rt_index_set(a, tagged(i), v); }
#endif
__attribute__((noinline)) static i64 get_f64(Array a, i64 i)
{
    union { double number; i64 bits; } f = { rt_typed_f64_at(a, i) };
    return f.bits;
}
__attribute__((noinline)) static void set_f64(Array a, i64 i, i64 v)
{
    union { i64 bits; double number; } f = { (v >> 3) == 9 ? 0x4022000000000000LL : v };
    rt_typed_f64_set(a, i, f.number);
}

static void reads(const char *name, i64 (*get)(Array, i64), Array a)
{
    for (int i = 0; i < len - 1; i++) if (get(a, i) == get(a, i + 1)) negative_index_wrong(name, i);
    for (int i = 1; i <= 5; i++) if (get(a, -i) != get(a, i <= len ? len - i : 5)) negative_index_wrong(name, -i);
    for (int i = 0; i < OUTSIDE; i++) if (get(a, outside[i]) != get(a, 5)) negative_index_wrong(name, outside[i]);
}

/* The two words before the items and the three after them must stay as well. */
#define FIRST (-2)
#define ALL 10
static void writes(const char *name, void (*set)(Array, i64, i64), Array a, volatile i64 *items)
{
    volatile i64 *words = items + FIRST;
    i64 before[ALL], after;
    for (int k = 0; k < ALL; k++) before[k] = words[k];
    for (int i = 1; i <= 5 + OUTSIDE; i++) {
        i64 index = i <= 5 ? -i : outside[i - 6];
        int place = i <= len ? len - i - FIRST : -1; /* the word that must change */
        if (place >= 0) { set(a, len - i, INT(9)); after = words[place]; words[place] = before[place]; }
        set(a, index, INT(9));
        for (int k = 0; k < ALL; k++) {
            if (words[k] != (k == place ? after : before[k]) || (k == place && after == before[k])) { negative_index_wrong(name, index); break; }
        }
        for (int k = 0; k < ALL; k++) words[k] = before[k];
    }
}

static int letter(i64 text)
{
    unsigned long at = (unsigned long)text;
    return (at & 7) == 1 ? ((const char *)(at & ~7ul))[TEXT_DATA] : 0;
}

static int table(Array a, volatile i64 *items, i64 text)
{
    int rows = 0;
#define READS(name, get) do { if (name) { rows++; reads(#name, get, a); } } while (0)
#define WRITES(name, set) do { if (name) { rows++; writes(#name, set, a, items); } } while (0)
#ifndef ONLY_SIMPLE_ARM32
    READS(rt_array_get, rt_array_get);
    READS(rt_array_get_text, rt_array_get_text);
    READS(rt_bytes_u8_at, rt_bytes_u8_at);
    READS(rt_index_get, get_index);
    READS(rt_typed_words_u32_at, rt_typed_words_u32_at);
    READS(rt_typed_f64_at, get_f64);
    WRITES(rt_array_set, rt_array_set);
    WRITES(rt_bytes_u8_set, rt_bytes_u8_set);
    WRITES(rt_index_set, set_index);
    WRITES(rt_typed_words_u32_set, rt_typed_words_u32_set);
    WRITES(rt_typed_f64_set, set_f64);
    if (rt_index_get && text) {
        rows++;
        for (int i = 0; i < 5; i++) if (letter(rt_index_get(text, INT(i))) != 'a' + i) negative_index_wrong("s[i]", i);
        for (int i = 1; i <= 5; i++) if (letter(rt_index_get(text, INT(-i))) != 'f' - i) negative_index_wrong("s[i]", -i);
        for (int i = 0; i < OUTSIDE; i++) if (letter(rt_index_get(text, tagged(outside[i])))) negative_index_wrong("s[i]", outside[i]);
    }
    /* Not an index of the language: these refuse a negative one, as in the C runtime of ormastes/simple. */
    if (rt_string_char_at && text) {
        rows++;
        if (letter(rt_string_char_at(text, 4)) != 'e' || letter(rt_string_char_at(text, -1))) negative_index_wrong("rt_string_char_at", -1);
    }
    if (rt_tuple_get && rt_tuple_set) {
        rows++;
        i64 last = items[4];
        rt_tuple_set(a, -1, INT(9));
        if (rt_tuple_get(a, -1) != rt_tuple_get(a, 5) || items[4] != last) negative_index_wrong("rt_tuple", -1);
        items[4] = last;
    }
#endif
    READS(rt_typed_words_u64_at, rt_typed_words_u64_at);
    WRITES(rt_array_set_text, rt_array_set_text);
    WRITES(rt_typed_words_u64_set, rt_typed_words_u64_set);
    return rows;
}

/* `text` is "abcde", or 0 for a runtime without s[i]. Answers the number of rows. */
int negative_index_table(Array a, volatile i64 *items, i64 text)
{
    volatile unsigned *length = (volatile unsigned *)(((unsigned long)a & ~7ul) + 8);
    if (*length != 5) negative_index_wrong("length word", 0);
    *length = len = 0;
    table(a, items, 0);
    *length = len = 5;
    return table(a, items, text);
}
