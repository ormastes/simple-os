/* text.replace shared by freestanding boot runtimes.
 *
 * Codegen lowers text.replace to rt_string_replace, and it replaces every
 * occurrence, as src/runtime/simple_core/core_string.spl does. Include this
 * once, after RuntimeString and the tag macros are declared. Define
 * TEXT_REPLACE_ALLOC first if the runtime does not allocate with malloc, and
 * TEXT_REPLACE_MAX to change the longest result. A runtime whose type word
 * also holds flags defines TEXT_REPLACE_DECODE, value to RuntimeString * or 0. */
#ifndef SIMPLEOS_BAREMETAL_TEXT_REPLACE_H
#define SIMPLEOS_BAREMETAL_TEXT_REPLACE_H

#include <stdint.h>

#ifndef TEXT_REPLACE_ALLOC
#define TEXT_REPLACE_ALLOC(size) malloc(size)
#endif
#ifndef TEXT_REPLACE_MAX
#define TEXT_REPLACE_MAX 0x0FFFFFFFu
#endif

#include "../object_header.h"
#ifndef TEXT_REPLACE_DECODE
#define TEXT_REPLACE_DECODE(value) text_replace_decode(value)
static RuntimeString *text_replace_decode(RuntimeValue value)
{
    if (!HAS_HEADER(value)) return (RuntimeString *)0;
    RuntimeString *text = (RuntimeString *)DECODE_PTR(value);
    return text && text->hdr.type == HEAP_STRING ? text : (RuntimeString *)0;
}
#endif

static int text_replace_match(const RuntimeString *text, uint64_t at, const RuntimeString *old)
{
    return old->len <= text->len - at && __builtin_memcmp(text->data + at, old->data, old->len) == 0;
}

/* A replacement that is not a text counts as empty. The input is returned
 * unchanged when nothing matches, or when the result would be too long. Compiled
 * code passes each text as a pointer: 4 bytes on a 32-bit target. */
RuntimeValue rt_string_replace(uintptr_t str, uintptr_t old_val, uintptr_t new_val)
{
    const RuntimeString *text = TEXT_REPLACE_DECODE(str);
    const RuntimeString *old = TEXT_REPLACE_DECODE(old_val);
    const RuntimeString *with = TEXT_REPLACE_DECODE(new_val);
    if (!text || !old || old->len == 0) return str;
    uint64_t with_len = with ? with->len : 0;

    uint64_t count = 0;
    for (uint64_t i = 0; i < text->len; ) {
        if (text_replace_match(text, i, old)) { count++; i += old->len; }
        else i++;
    }
    if (count == 0) return str;

    uint64_t kept = text->len - count * old->len;
    /* With both factors in range the product fits in 64 bits, so no division
     * is needed. A 64-bit one would call __udivdi3 or __aeabi_uldivmod, which
     * the 32-bit kernels do not link. */
    if (kept > TEXT_REPLACE_MAX || count > TEXT_REPLACE_MAX || with_len > TEXT_REPLACE_MAX) return str;
    if (count * with_len > TEXT_REPLACE_MAX - kept) return str;
    uint64_t result_len = kept + count * with_len;
    RuntimeString *result = (RuntimeString *)TEXT_REPLACE_ALLOC(sizeof(RuntimeString) + (size_t)result_len + 1);
    if (!result) return str;
    result->hdr.type = HEAP_STRING;
    result->hdr.size = (uint32_t)(sizeof(RuntimeString) + result_len + 1);
    result->len = result_len;

    uint64_t out = 0;
    for (uint64_t i = 0; i < text->len; ) {
        if (text_replace_match(text, i, old)) {
            if (with_len) __builtin_memcpy(result->data + out, with->data, with_len);
            out += with_len;
            i += old->len;
        } else {
            result->data[out++] = text->data[i++];
        }
    }
    result->data[result_len] = '\0';
    return ENCODE_PTR(result);
}

RuntimeValue rt_string_replace_all(uintptr_t str, uintptr_t old_val, uintptr_t new_val)
{
    return rt_string_replace(str, old_val, new_val);
}

#endif
