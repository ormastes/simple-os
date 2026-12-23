/* Literal text constructor shared by freestanding boot runtimes.
 *
 * Codegen calls rt_string_new_literal for every literal, on every evaluation.
 * These heaps never reclaim text, so each literal site keeps one object, as in
 * the hosted runtime. Include it once, after RuntimeString, the tag macros and
 * rt_string_new are declared. Define TEXT_LITERAL_CACHE_SIZE (a power of two)
 * first to change the slot count. */
#ifndef SIMPLEOS_BAREMETAL_TEXT_LITERAL_CACHE_H
#define SIMPLEOS_BAREMETAL_TEXT_LITERAL_CACHE_H

#include <stdint.h>

#ifndef TEXT_LITERAL_CACHE_SIZE
#define TEXT_LITERAL_CACHE_SIZE 4096u
#endif
#define TEXT_LITERAL_PROBES 8u
_Static_assert((TEXT_LITERAL_CACHE_SIZE & (TEXT_LITERAL_CACHE_SIZE - 1u)) == 0, "cache size must be a power of two");

enum { TEXT_LITERAL_EMPTY = 0, TEXT_LITERAL_CLAIMED = 1, TEXT_LITERAL_READY = 2 };
typedef struct {
    uint32_t     state;
    uint32_t     len;
    uintptr_t    data_ptr;
    RuntimeValue value;
} TextLiteralSlot;
static TextLiteralSlot g_text_literal_cache[TEXT_LITERAL_CACHE_SIZE];

/* Lockless: a slot is claimed once by CAS, published by a release store and
 * never changed again. A lost race, a full probe window or bytes that changed
 * behind the address fall back to a fresh object, which is always correct. */
/* `ptr` has the size of a pointer, as in the hosted runtime: on a 32-bit target
 * compiled code passes 4 bytes for it and 8 for the length. */
RuntimeValue rt_string_new_literal(uintptr_t ptr, RuntimeValue len_val)
{
    if (ptr == 0 || len_val <= 0 || len_val > 0x100000) return rt_string_new(ptr, len_val);
    uint32_t len = (uint32_t)len_val;
    uint32_t hash = (uint32_t)(ptr ^ (ptr >> 12)) ^ (len * 0x9e3779b1u);
    for (uint32_t probe = 0; probe < TEXT_LITERAL_PROBES; probe++) {
        TextLiteralSlot *slot = &g_text_literal_cache[(hash + probe) & (TEXT_LITERAL_CACHE_SIZE - 1u)];
        uint32_t state = __atomic_load_n(&slot->state, __ATOMIC_ACQUIRE);
        if (state == TEXT_LITERAL_READY) {
            if (slot->data_ptr != ptr || slot->len != len) continue;
            RuntimeString *cached = (RuntimeString *)DECODE_PTR(slot->value);
            if (__builtin_memcmp(cached->data, (const void *)ptr, len) == 0) return slot->value;
            break;
        }
        if (state == TEXT_LITERAL_CLAIMED) continue;
        RuntimeValue value = rt_string_new(ptr, len_val);
        uint32_t expected = TEXT_LITERAL_EMPTY;
        if (IS_HEAP(value) &&
            __atomic_compare_exchange_n(&slot->state, &expected, TEXT_LITERAL_CLAIMED, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            slot->data_ptr = ptr;
            slot->len = len;
            slot->value = value;
            __atomic_store_n(&slot->state, TEXT_LITERAL_READY, __ATOMIC_RELEASE);
        }
        return value;
    }
    return rt_string_new(ptr, len_val);
}

#endif
