/*
 * SimpleOS Shared Baremetal Runtime — Header
 *
 * Architecture-independent type definitions, tagged-value macros,
 * and forward declarations for the shared baremetal runtime.
 *
 * USAGE:
 *   1. #include <stdint.h> and <stddef.h> in the arch-specific file
 *   2. Define the following arch-specific functions BEFORE including this header:
 *        static void serial_putchar(char c);
 *        static void serial_puts(const char *s);
 *        static void serial_put_hex(uint64_t v);
 *        static void serial_put_dec(int64_t v);
 *        static void arch_halt_forever(void);
 *        static void arch_pause(void);
 *   3. #include "baremetal_runtime.h"
 *   4. #include "baremetal_runtime.c"
 *
 * The arch-specific file provides _start(), serial I/O, port I/O,
 * MMIO, PCI, NVMe, framebuffer, syscall dispatch, and CPU control.
 */

#ifndef BAREMETAL_RUNTIME_H
#define BAREMETAL_RUNTIME_H

#include <stdint.h>
#include <stddef.h>

/* ===================================================================
 * RuntimeValue — tagged 64-bit value
 * =================================================================== */

typedef int64_t RuntimeValue;

/* ===================================================================
 * Tag encoding
 * =================================================================== */

#define TAG_MASK    0x7ULL
#define TAG_INT     0x0ULL
#define TAG_HEAP    0x1ULL
#define TAG_FLOAT   0x2ULL
#define TAG_SPECIAL 0x3ULL

#define ENCODE_INT(v)  ((RuntimeValue)(((uint64_t)(int64_t)(v) << 3) | TAG_INT))
#define DECODE_INT(v)  ((int64_t)(v) >> 3) /* arithmetic shift: keeps the sign */

#define ENCODE_PTR(p)  ((RuntimeValue)((uint64_t)(uintptr_t)(p) | TAG_HEAP))
#define DECODE_PTR(v)  ((void*)((uint64_t)(v) & ~TAG_MASK))

#define IS_INT(v)      (((uint64_t)(v) & TAG_MASK) == TAG_INT)
#define IS_HEAP(v)     (((uint64_t)(v) & TAG_MASK) == TAG_HEAP)
#define IS_FLOAT(v)    (((uint64_t)(v) & TAG_MASK) == TAG_FLOAT)
#define IS_SPECIAL(v)  (((uint64_t)(v) & TAG_MASK) == TAG_SPECIAL)
#define IS_NIL(v)      ((v) == (RuntimeValue)TAG_SPECIAL)

#define NIL_VALUE      ((RuntimeValue)TAG_SPECIAL)

#include "object_header.h"

/* The values CODEGEN actually produces and consumes for a Simple `bool`.
 *
 * Source of truth: src/compiler_rust/compiler/src/codegen/llvm/instructions.rs
 * (`tagged_bool_const`: true = 11, false = 19). Pinned by
 * scripts/check/check-baremetal-tagged-bool-decode.shs.
 *
 * Fix for
 * doc/08_tracking/bug/baremetal_bool_macros_disagree_with_codegen_tags_2026-09-01.md:
 * TRUE_VALUE/FALSE_VALUE used to be ENCODE_INT(1)/ENCODE_INT(0) (8/0), which no
 * tag-aware consumer recognises as a bool. They now alias the codegen tags.
 * Every arch TU that redefines this pair carries its own _Static_assert guard
 * so a future divergence fails the build instead of silently relinking the old
 * encoding. */
#define TAGGED_BOOL_TRUE   ((RuntimeValue)11)
#define TAGGED_BOOL_FALSE  ((RuntimeValue)19)
#define TRUE_VALUE     TAGGED_BOOL_TRUE
#define FALSE_VALUE    TAGGED_BOOL_FALSE
_Static_assert(TRUE_VALUE == 11, "TRUE_VALUE must match codegen tagged true (11)");
_Static_assert(FALSE_VALUE == 19, "FALSE_VALUE must match codegen tagged false (19)");

/* ===================================================================
 * Heap object types
 * =================================================================== */

#define HEAP_STRING 1
#define HEAP_ARRAY  2
#define HEAP_MAP    3
#define HEAP_OBJECT 4

typedef struct {
    uint8_t  type;
    uint8_t  gc_flags;
    uint16_t reserved;
    uint32_t size;
} HeapHeader;

/* Every constructor must clear compact metadata because the allocator may
 * return poisoned or previously byte-packed storage.  Size remains owned by
 * each concrete object constructor. */
static inline void runtime_heap_header_init(HeapHeader *header, uint8_t type) {
    header->type = type;
    header->gc_flags = 0;
    header->reserved = 0;
}

#define BAREMETAL_GC_BYTE_PACKED 0x08u
#define BAREMETAL_GC_WORDS_PACKED 0x10u /* [u64] of raw words, x86_64 only */

/* len MUST be uint64_t (data therefore at offset 16). Codegen inlines
 * `text.len()` as an i64 load at offset 8 and emits string objects with a
 * 64-bit length, so a uint32_t here makes every .len() read the low 4 bytes
 * of data as the high half of the length, and shifts every data access 4
 * bytes early. Fixed 2026-07-12 (x86_64), silently reverted by the tree wipe
 * 6f86ff32a7d, re-applied 2026-08-31 after the same defect stalled the
 * riscv64 in-guest components lane.
 * See doc/08_tracking/bug/x64_rt_extras_runtime_string_layout_mismatch.md */
typedef struct {
    HeapHeader hdr;
    uint64_t   len;
    char       data[];
} RuntimeString;
_Static_assert(offsetof(RuntimeString, len) == 8, "RuntimeString.len must sit at offset 8: codegen inlines .len() as an i64 load there");
_Static_assert(offsetof(RuntimeString, data) == 16, "RuntimeString.data must sit at offset 16 to match compiler-emitted string objects");

/* A test on another host asks for this layout by name. */
#if defined(__x86_64__) || defined(SIMPLEOS_TEST_X86_64_LAYOUT)
#include "x86_64_array_layout.h"
/* The layout x86_64 codegen and baremetal_stubs.c use: 64-bit len and cap and
 * an items POINTER. Reading such an array through the inline-items layout below
 * takes the capacity as element 0 and the pointer as element 1. */
typedef struct {
    HeapHeader    hdr;
    uint64_t      len;
    uint64_t      cap;
    RuntimeValue *items;
} RuntimeArray;
SIMPLEOS_CHECK_ARRAY_LAYOUT(RuntimeArray);
#else
typedef struct {
    HeapHeader   hdr;
    uint32_t     len;
    uint32_t     cap;
    RuntimeValue items[];
} RuntimeArray;
#endif

RuntimeValue rt_value_u64(RuntimeValue bits);

/* One element as a tagged value; a packed [u8] stores raw bytes. */
static inline RuntimeValue runtime_array_element(const RuntimeArray *array, uint64_t index) {
    if (array->hdr.gc_flags & BAREMETAL_GC_BYTE_PACKED)
        return ENCODE_INT(((const uint8_t *)array->items)[index]);
#if defined(__x86_64__) || defined(SIMPLEOS_TEST_X86_64_LAYOUT)
    if (array->hdr.gc_flags & BAREMETAL_GC_WORDS_PACKED) {
        uint64_t word = (uint64_t)array->items[index];
        return word >> 60 ? rt_value_u64((RuntimeValue)word) : ENCODE_INT(word);
    }
#endif
    return array->items[index];
}

typedef struct {
    HeapHeader    hdr;
    uint32_t      len;
    uint32_t      cap;
    RuntimeValue *keys;
    RuntimeValue *values;
} RuntimeMap;

/* ===================================================================
 * Forward declarations for functions used before definition
 * =================================================================== */

RuntimeValue rt_map_clone(RuntimeValue map);
RuntimeValue rt_map_new(void);
RuntimeValue rt_map_set(RuntimeValue map, RuntimeValue key, RuntimeValue value);
RuntimeValue rt_map_get(RuntimeValue map, RuntimeValue key);
RuntimeValue rt_array_new(RuntimeValue cap_val);
int8_t rt_array_push(RuntimeValue arr, RuntimeValue val);
RuntimeValue rt_string_concat(RuntimeValue a, RuntimeValue b);
RuntimeValue rt_string_from_cstr(const char *cstr);
RuntimeValue rt_string_new(RuntimeValue data, RuntimeValue len_val);
RuntimeValue rt_native_eq(RuntimeValue a, RuntimeValue b);
RuntimeValue rt_value_to_string(RuntimeValue val);
RuntimeValue rt_value_format_string(RuntimeValue val, RuntimeValue fmt_ptr, RuntimeValue fmt_len);
RuntimeValue rt_string_format(RuntimeValue fmt, RuntimeValue val);
void rt_print_value(RuntimeValue val);

/* ===================================================================
 * Arch-specific function contracts (must be defined before
 * #include "baremetal_runtime.c"):
 *
 *   static void serial_putchar(char c);
 *   static void serial_puts(const char *s);
 *   static void serial_put_hex(uint64_t v);
 *   static void serial_put_dec(int64_t v);
 *   static void arch_halt_forever(void);
 *   static void arch_pause(void);
 * =================================================================== */

#endif /* BAREMETAL_RUNTIME_H */
