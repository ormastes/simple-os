/* Functions that compilers newer than 1.0.0-rc.87 call for ordinary lists, dictionaries and
 * texts. Include it once, after the text struct, the functions that box wide numbers and
 * __simple_intrinsic_bounds_check. */
#ifndef SIMPLEOS_BAREMETAL_VALUE_CALLS_H
#define SIMPLEOS_BAREMETAL_VALUE_CALLS_H

#ifndef VALUE_KIND
#define VALUE_KIND(place) (((const HeapHeader *)(place))->type)
#endif
#include "any_cast_int.h"

/* Compiled code asks this before it reads a text from a list. "UNT1" is the kind that
 * runtime_native.c of ormastes/simple writes. */
int8_t rt_value_is_unit(int64_t value)
{
    uintptr_t place = (uintptr_t)DECODE_PTR(value);
    return IS_HEAP(value) && place >= 0x10000U && ((const HeapHeader *)place)->type == 0x554E5431U;
}

/* The value in that box, nil for anything else. It follows the kind, a scope and the unit's id. */
int64_t rt_unit_inner(int64_t value)
{
    return rt_value_is_unit(value) ? *(const int64_t *)((uintptr_t)DECODE_PTR(value) + 16) : NIL_VALUE;
}

int8_t rt_value_is_nil(int64_t value) { return value == NIL_VALUE; }

/* text[index]: a word with tag 3 that holds 2^40 | code. A negative index counts from the end. */
int64_t rt_string_index_char(int64_t text, int64_t index)
{
    const RuntimeString *s = IS_HEAP(text) ? (const RuntimeString *)DECODE_PTR(text) : 0;
    if (s && s->hdr.type != HEAP_STRING) s = 0;
    int64_t code = s ? simpleos_text_code_at(s->data, s->len, index) : 0;
    if (code == 0) { /* outside, or the character 0 */
        int64_t count = 0;
        for (uint64_t i = 0; s && i < s->len; i++) count += (s->data[i] & 0xC0) != 0x80;
        if (index < 0) index += count;
        __simple_intrinsic_bounds_check(index, count);
        code = simpleos_text_code_at(s->data, s->len, index);
    }
    return (int64_t)((((1ULL << 40) | (uint64_t)code) << 3) | TAG_SPECIAL);
}

/* A u64 in a list or an `any`: in place below 2^60, else in a box. */
#if defined(__aarch64__)
RuntimeValue rt_value_u64_compact(RuntimeValue bits) { return rt_value_u64(bits); }
#elif UINTPTR_MAX <= 0xFFFFFFFFU
int64_t rt_value_u64_compact(int64_t bits)
{
    if (((uint64_t)bits >> 60) == 0) return (int64_t)ENCODE_INT(bits);
    RuntimeWideUInt *box = (RuntimeWideUInt *)VALUE_ALLOC(sizeof(RuntimeWideUInt)); /* stops when the heap is full */
    box->hdr.type = HEAP_WIDE_UINT;
    box->hdr.size = (uint32_t)sizeof(RuntimeWideUInt);
    box->value = (uint64_t)bits;
    return (int64_t)ENCODE_PTR(box);
}

/* A struct copy that its function ends with. rt_alloc of these kernels has a
 * bump heap, so the copy stays; only what malloc of riscv32 gave goes back. */
void rt_free(int64_t place) { VALUE_FREE((void *)(uintptr_t)place); }

/* 1 for an object that a compiled function may give back; there are no scopes here. */
int64_t rt_object_unscoped(int64_t value) { return IS_HEAP(value) ? 1 : 0; }
int64_t rt_object_release_ok(int64_t token) { return token == 1; }

#ifndef __arm__ /* kernel/arch/arm32/runtime_value_shims.spl has it */
int64_t rt_value_as_u64(int64_t value)
{
    return IS_HEAP(value) ? rt_value_as_int_wide(value) : (int64_t)((uint64_t)value >> 3);
}
#endif
#endif

#endif
