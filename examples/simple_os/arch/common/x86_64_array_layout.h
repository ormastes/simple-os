/* The one description of an array in memory on x86_64: what the compiler emits
 * and reads inline. A C file that declares its own array struct must state
 * SIMPLEOS_CHECK_ARRAY_LAYOUT right after it, so that a second layout does not
 * compile. x86_64_image.shs refuses a boot source that forgets.
 *
 *   0 u8 object type (2)   1 u8 flags (0x08: elements are raw bytes)
 *   4 u32 size   8 u64 length   16 u64 capacity   24 pointer to the elements */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define SIMPLEOS_CHECK_ARRAY_LAYOUT(Array) \
    _Static_assert(offsetof(Array, hdr) == 0 && \
                   offsetof(Array, hdr.type) == 0 && \
                   offsetof(Array, hdr.gc_flags) == 1 && \
                   offsetof(Array, hdr.size) == 4 && \
                   offsetof(Array, len) == 8 && sizeof(((Array *)0)->len) == 8 && \
                   offsetof(Array, cap) == 16 && sizeof(((Array *)0)->cap) == 8 && \
                   offsetof(Array, items) == 24 && sizeof(((Array *)0)->items) == 8 && \
                   sizeof(Array) == 32, \
                   #Array " differs from the arrays that compiled code uses")
