/* Joining the texts of an array, shared by freestanding boot runtimes.
 *
 * The lengths are summed first and the result takes one block. Appending part
 * by part left every shorter result on a heap that nothing collects: 20 MB for
 * the style sheet of the desktop. Include this once, after RuntimeString,
 * RuntimeArray, the tag macros and rt_heap_exhausted are declared. Define
 * TEXT_JOIN_PART(array, i) first: part i, made a text if the runtime does that.
 * Define TEXT_JOIN_ALLOC if the runtime does not allocate with malloc. A runtime
 * whose type word also holds flags defines TEXT_JOIN_ARRAY and TEXT_JOIN_DECODE,
 * value to RuntimeArray * and RuntimeString *, or 0. */
#ifndef SIMPLEOS_BAREMETAL_TEXT_JOIN_H
#define SIMPLEOS_BAREMETAL_TEXT_JOIN_H

#include <stdint.h>
#include "../object_header.h"

#ifndef TEXT_JOIN_ALLOC
#define TEXT_JOIN_ALLOC(size) malloc(size)
#endif
#ifndef TEXT_JOIN_ARRAY
#define TEXT_JOIN_ARRAY(value) text_join_array(value)
static RuntimeArray *text_join_array(RuntimeValue value)
{
    RuntimeArray *array = HAS_HEADER(value) ? (RuntimeArray *)DECODE_PTR(value) : (RuntimeArray *)0;
    return array && array->hdr.type == HEAP_ARRAY ? array : (RuntimeArray *)0;
}
#endif
#ifndef TEXT_JOIN_DECODE
#define TEXT_JOIN_DECODE(value) text_join_text(value)
static RuntimeString *text_join_text(RuntimeValue value)
{
    RuntimeString *text = HAS_HEADER(value) ? (RuntimeString *)DECODE_PTR(value) : (RuntimeString *)0;
    return text && text->hdr.type == HEAP_STRING ? text : (RuntimeString *)0;
}
#endif

/* A part or separator that is no text adds nothing. A single text is returned
 * itself. A part that is made a text is made twice, for its length and for its
 * bytes; texts, the usual parts, cost nothing. */
static RuntimeValue text_join(RuntimeValue parts, RuntimeValue separator)
{
    RuntimeArray *array = TEXT_JOIN_ARRAY(parts);
    const RuntimeString *between = TEXT_JOIN_DECODE(separator);
    uint64_t count = array ? array->len : 0;
    if (count == 1) {
        RuntimeValue only = TEXT_JOIN_PART(array, 0);
        if (TEXT_JOIN_DECODE(only)) return only;
    }
    /* Every length and the count are below the size of a heap, so 64 bits hold
     * the sum; size_t may not. */
    uint64_t total = 0;
    for (uint64_t i = 0; i < count; i++) {
        const RuntimeString *part = TEXT_JOIN_DECODE(TEXT_JOIN_PART(array, i));
        if (part) total += part->len;
        if (between && i + 1 < count) total += between->len;
    }
    if (total > SIZE_MAX - sizeof(RuntimeString) - 1) rt_heap_exhausted(SIZE_MAX);
    size_t bytes = sizeof(RuntimeString) + (size_t)total + 1;
    RuntimeString *joined = (RuntimeString *)TEXT_JOIN_ALLOC(bytes);
    joined->hdr.type = HEAP_STRING;
    joined->hdr.size = (uint32_t)bytes;
    joined->len = total;
    char *out = joined->data;
    for (uint64_t i = 0; i < count; i++) {
        const RuntimeString *part = TEXT_JOIN_DECODE(TEXT_JOIN_PART(array, i));
        if (part) { __builtin_memcpy(out, part->data, part->len); out += part->len; }
        if (between && i + 1 < count) { __builtin_memcpy(out, between->data, between->len); out += between->len; }
    }
    *out = '\0';
    return ENCODE_PTR(joined);
}

#endif
