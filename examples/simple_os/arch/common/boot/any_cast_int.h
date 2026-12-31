/* `value as i64` and the like, where value is `any`: the rule of rt_any_cast_int_checked in
 * runtime_native.c of ormastes/simple. nil, an optional and a text that is not one character
 * have no number and stop the kernel. Include it once, after rt_panic and rt_value_as_int_wide.
 * VALUE_KIND(place) reads the kind of a heap object. */
#ifndef SIMPLEOS_ANY_CAST_INT_H
#define SIMPLEOS_ANY_CAST_INT_H

#include "text_code_at.h"

static __attribute__((noreturn)) void simpleos_no_number(const char *why, int64_t len)
{
#if defined(__riscv) && __riscv_xlen == 64
    rt_panic((RuntimeValue)(uintptr_t)why, (uint64_t)len);
#else
    rt_panic(why, len);
#endif
    for (;;) { }
}

/* Done with whole numbers: the 32-bit kernels have no float helpers. */
static int64_t simpleos_float_word_to_int(uint64_t bits, int is_unsigned)
{
    int shift = (int)((bits >> 52) & 0x7FF) - 1075, negative = (int)(bits >> 63);
    uint64_t number = (bits & 0xFFFFFFFFFFFFFULL) | 0x10000000000000ULL;
    if (shift <= -53) return 0;
    if (shift == 0x7FF - 1075 && (bits & 0xFFFFFFFFFFFFFULL)) return 0; /* not a number */
    if (shift > 10) {
        if (shift == 11 && is_unsigned && !negative) return (int64_t)(number << 11);
        return negative ? (int64_t)0x8000000000000000ULL : is_unsigned ? -1 : 0x7FFFFFFFFFFFFFFFLL;
    }
    number = shift < 0 ? number >> -shift : number << shift;
    return (int64_t)(negative ? 0 - number : number);
}

int64_t rt_any_cast_int_checked(int64_t value, int64_t target)
{
    uint64_t word = (uint64_t)value, tag = word & 7;
    if (tag == 2) return simpleos_float_word_to_int(word & ~7ULL, target == -64);
    if (tag == 3) {
        if (word >> 43 == 1) return (int64_t)((word >> 3) & 0x1FFFFF); /* a character */
        if (word == 3) simpleos_no_number("cannot cast nil to an integer", 29);
        return word == 11; /* true, false */
    }
    if (tag == 1) {
        const void *place = DECODE_PTR(value);
        if (VALUE_KIND(place) == HEAP_ENUM) {
            const RuntimeEnum *e = (const RuntimeEnum *)place;
            if (e->enum_id == 1) simpleos_no_number("cannot cast an optional to an integer", 37);
            return (int64_t)e->discriminant;
        }
        if (VALUE_KIND(place) == HEAP_STRING) {
            const RuntimeString *s = (const RuntimeString *)place;
            uint64_t count = 0;
            for (uint64_t i = 0; i < s->len; i++) count += (s->data[i] & 0xC0) != 0x80;
            if (count == 1) return simpleos_text_code_at(s->data, s->len, 0);
            simpleos_no_number("cannot cast text to an integer", 30);
        }
    }
    return rt_value_as_int_wide(value);
}

#endif
