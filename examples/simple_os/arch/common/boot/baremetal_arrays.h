/* Arrays shared by the 32-bit boot runtimes (arm32, x86_32, riscv32).
 *
 * The header never moves: a program holds its address in every variable that names the
 * array, and self-hosted compilers ignore what rt_array_push returns. Growth replaces
 * the block of items. These offsets are also in the Simple core runtimes of the three
 * architectures (kernel/arch/<arch>).
 *
 * Include this once, after HeapHeader, the tag macros and rt_heap_exhausted are declared.
 * Define ARRAY_ALLOC first if the runtime does not allocate with malloc, ARRAY_CAPACITY
 * if rt_array_new gets a tagged capacity, and ARRAY_EQUAL if the runtime can compare
 * two values. An allocation that does not fit ends in rt_heap_exhausted. */
#ifndef SIMPLEOS_BAREMETAL_ARRAYS_H
#define SIMPLEOS_BAREMETAL_ARRAYS_H

#include <stddef.h>
#include <stdint.h>

#ifndef ARRAY_ALLOC
#define ARRAY_ALLOC(size) malloc(size)
#endif
#ifndef ARRAY_CAPACITY
#define ARRAY_CAPACITY(value) (value)
#endif
#ifndef ARRAY_FREE
#define ARRAY_FREE(ptr) ((void)(ptr))
#endif
#ifndef ARRAY_MIN_CAP
#define ARRAY_MIN_CAP 8U
#endif

typedef struct {
    HeapHeader    hdr;
    uint32_t      len;
    uint32_t      cap;
    RuntimeValue *items;
} __attribute__((aligned(8))) RuntimeArray;
_Static_assert(offsetof(RuntimeArray, items) == 16, "the Simple core runtimes read the items pointer at 16");
_Static_assert(sizeof(void *) == 4, "this layout belongs to the 32-bit runtimes");

/* For arm32 and x86_32 the Rust seed emits accesses to items that follow the header. The
 * linker scripts of these two refuse a kernel that has this symbol and not
 * simpleos_compiler_is_self_hosted, which only a build script for self-hosted compilers
 * defines. See arch/README.md. The symbol is absolute: --gc-sections keeps it. */
__asm__(".globl simpleos_array_items_by_pointer\n.set simpleos_array_items_by_pointer, 1\n");

static RuntimeArray *array_ptr(uintptr_t value)
{
    RuntimeArray *a = IS_HEAP(value) ? (RuntimeArray *)DECODE_PTR(value) : (RuntimeArray *)0;
    return a && a->hdr.type == HEAP_ARRAY ? a : (RuntimeArray *)0;
}

/* The word before the items holds the address of the header, for code that has only the
 * address of the items. */
static RuntimeValue *array_items_new(RuntimeArray *owner, uint32_t cap)
{
    if (cap > 0x0FFFFFFFu) rt_heap_exhausted((size_t)-1);
    RuntimeValue *items = (RuntimeValue *)ARRAY_ALLOC(((size_t)cap + 1) * sizeof(RuntimeValue)) + 1;
    items[-1] = (RuntimeValue)(uintptr_t)owner;
    for (uint32_t i = 0; i < cap; i++) items[i] = NIL_VALUE;
    return items;
}

/* Every element is an 8 byte slot, also of a [u8]: the span functions rely on it. */
static RuntimeArray *array_new(uint32_t cap)
{
    RuntimeArray *a = (RuntimeArray *)ARRAY_ALLOC(sizeof(RuntimeArray));
    a->hdr.type = HEAP_ARRAY;
    a->hdr.size = (uint32_t)sizeof(RuntimeArray);
    a->len = 0;
    a->cap = cap;
    a->items = array_items_new(a, cap);
    return a;
}

static void array_append(RuntimeArray *a, RuntimeValue value)
{
    if (a->len >= a->cap) {
        if (a->cap > 0x07FFFFFFu) rt_heap_exhausted((size_t)-1);
        uint32_t cap = a->cap ? a->cap * 2 : ARRAY_MIN_CAP;
        RuntimeValue *old_items = a->items;
        RuntimeValue *items = array_items_new(a, cap);
        for (uint32_t i = 0; i < a->len; i++) items[i] = old_items[i];
        a->items = items;
        a->cap = cap;
        if (old_items) ARRAY_FREE(old_items - 1);
    }
    a->items[a->len++] = value;
}

/* Compiled code passes an array as a pointer: 4 bytes. */
RuntimeValue rt_array_new(RuntimeValue cap_val)
{
    int64_t cap = (int64_t)ARRAY_CAPACITY(cap_val);
    if (cap < 0 || cap > 0x0FFFFFFF) rt_heap_exhausted((size_t)-1);
    return ENCODE_PTR(array_new(cap < (int64_t)ARRAY_MIN_CAP ? (uint32_t)ARRAY_MIN_CAP : (uint32_t)cap));
}

#ifndef __arm__ /* arm32 has it in kernel/arch/arm32/runtime_array_shims.spl */
/* A [u8] of `len` zeros; the length is plain. A copy of an empty [u8] is made with it. */
RuntimeValue rt_byte_array_new_len(int64_t len)
{
    if (len < 0 || len > 0x0FFFFFFF) rt_heap_exhausted((size_t)-1);
    RuntimeArray *a = array_new(len < (int64_t)ARRAY_MIN_CAP ? (uint32_t)ARRAY_MIN_CAP : (uint32_t)len);
    a->len = (uint32_t)len;
    for (uint32_t i = 0; i < a->len; i++) a->items[i] = 0; /* the integer 0 is all zero bits */
    return ENCODE_PTR(a);
}
#endif

/* The array itself, which the caller can keep or ignore. */
RuntimeValue rt_array_push(uintptr_t arr, RuntimeValue val)
{
    RuntimeArray *a = array_ptr(arr);
    if (!a) return NIL_VALUE;
    array_append(a, val);
    return ENCODE_PTR(a);
}

RuntimeValue rt_array_len(uintptr_t arr)
{
    RuntimeArray *a = array_ptr(arr);
    return a ? (RuntimeValue)a->len : 0;
}

/* The next three follow the hosted runtime (src/runtime/runtime_native.c of the simple
 * repository). The index is plain and the value is tagged. For these the compiler passes
 * the array as 8 bytes; the upper half has no meaning. */
RuntimeValue rt_array_remove(RuntimeValue arr, RuntimeValue index)
{
    RuntimeArray *a = array_ptr((uintptr_t)arr);
    if (!a || (int64_t)index < 0 || (int64_t)index >= a->len) return NIL_VALUE;
    RuntimeValue removed = a->items[(uint32_t)index];
    a->len--;
    for (uint32_t i = (uint32_t)index; i < a->len; i++) a->items[i] = a->items[i + 1];
    a->items[a->len] = NIL_VALUE;
    return removed;
}

int8_t rt_array_insert(RuntimeValue arr, RuntimeValue index, RuntimeValue value)
{
    RuntimeArray *a = array_ptr((uintptr_t)arr);
    if (!a || (int64_t)index < 0 || (int64_t)index > a->len) return 0;
    array_append(a, value);
    for (uint32_t i = a->len - 1; i > (uint32_t)index; i--) a->items[i] = a->items[i - 1];
    a->items[(uint32_t)index] = value;
    return 1;
}

/* `.slice` on a list: a new array. Self-hosted compilers call rt_slice for it, the Rust
 * seed rt_slice_text_bytes; the runtimes hand a list from both names to this function.
 * A negative index counts from the end, and nil is the answer for anything but an array. */
RuntimeValue simpleos_array_slice(RuntimeValue arr, RuntimeValue start, RuntimeValue end, RuntimeValue step)
{
    RuntimeArray *a = array_ptr((uintptr_t)arr);
    int64_t from = (int64_t)start, to = (int64_t)end, by = (int64_t)step;
    if (!a || by < 1) return NIL_VALUE;
    if (from < 0) from += a->len;
    if (to < 0) to += a->len;
    if (from < 0) from = 0;
    if (to > a->len) to = a->len;
    uint32_t count = 0;
    if (from < to) {
        if (by == 1) {
            count = (uint32_t)(to - from);
        } else {
            int64_t pos = from;
            while (pos < to) {
                count++;
                if (by >= to - pos) break;
                pos += by;
            }
        }
    }
    RuntimeArray *out = array_new(count);
    while (from < to) {
        array_append(out, a->items[(uint32_t)from]);
        if (by >= to - from) break;
        from += by;
    }
    return ENCODE_PTR(out);
}

/* A new array of the used elements, nil for anything but an array. Self-hosted compilers
 * from 2026-12-27 on copy a [u8] with this. */
RuntimeValue rt_array_clone(uintptr_t arr)
{
    return simpleos_array_slice((RuntimeValue)arr, 0, INT64_MAX, 1);
}

#ifdef ARRAY_EQUAL
RuntimeValue rt_array_last_index_of(RuntimeValue arr, RuntimeValue value)
{
    RuntimeArray *a = array_ptr((uintptr_t)arr);
    for (uint32_t i = a ? a->len : 0; i > 0; i--)
        if (ARRAY_EQUAL(a->items[i - 1], value)) return (RuntimeValue)(i - 1);
    return (RuntimeValue)-1;
}
#endif

#endif
