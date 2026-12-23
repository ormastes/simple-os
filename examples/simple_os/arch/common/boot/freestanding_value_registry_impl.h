#ifndef SIMPLEOS_FV_ALLOC
#error "SIMPLEOS_FV_ALLOC must name the target allocator"
#endif
#ifndef SIMPLEOS_FV_PANIC
#error "SIMPLEOS_FV_PANIC must name the non-returning target panic hook"
#endif

#include "freestanding_value_registry.h"

#include "../object_header.h"

typedef struct { uintptr_t ptr; size_t bytes; } SimpleOsFvAllocation;
/* A registry is a chain of SIMPLEOS_FV_REGISTRY_CAP-entry chunks: the first is
 * static, later ones come from SIMPLEOS_FV_ALLOC. It used to be ONE fixed
 * 4096-entry array, so every struct allocated after it filled was handed out
 * unregistered and rt_struct_receiver_valid reported that live struct INVALID.
 * Chunks are never freed (neither are the structs they describe), so growth
 * needs no free hook and never moves an entry. */
typedef struct SimpleOsFvChunk {
    struct SimpleOsFvChunk *next;
    size_t count;
    SimpleOsFvAllocation entries[SIMPLEOS_FV_REGISTRY_CAP];
} SimpleOsFvChunk;
typedef struct { SimpleOsFvChunk first; SimpleOsFvChunk *tail; } SimpleOsFvTable;
static SimpleOsFvTable simpleos_fv_structs;
static SimpleOsFvTable simpleos_fv_enums;
static uint8_t simpleos_fv_registry_lock;

static void simpleos_fv_lock(void)
{
    while (__atomic_test_and_set(&simpleos_fv_registry_lock, __ATOMIC_ACQUIRE)) {
        __asm__ volatile("" ::: "memory");
    }
}

static void simpleos_fv_unlock(void)
{
    __atomic_clear(&simpleos_fv_registry_lock, __ATOMIC_RELEASE);
}

/* Caller holds the lock. Returns a chunk with a free slot, growing the chain
 * when the tail is full; NULL only when the target allocator is exhausted. */
static SimpleOsFvChunk *simpleos_fv_slot_locked(SimpleOsFvTable *table)
{
    SimpleOsFvChunk *tail = table->tail ? table->tail : &table->first;
    if (tail->count < SIMPLEOS_FV_REGISTRY_CAP) return tail;
    SimpleOsFvChunk *next = (SimpleOsFvChunk *)SIMPLEOS_FV_ALLOC(sizeof(*next));
    if (!next) return (SimpleOsFvChunk *)0;
    next->next = (SimpleOsFvChunk *)0;
    next->count = 0;
    tail->next = next;
    table->tail = next;
    return next;
}

static void simpleos_fv_append_locked(SimpleOsFvChunk *chunk, uintptr_t raw,
                                      size_t bytes)
{
    chunk->entries[chunk->count].ptr = raw;
    chunk->entries[chunk->count].bytes = bytes;
    chunk->count += 1;
}

static int simpleos_fv_register(SimpleOsFvTable *table, void *ptr, size_t bytes)
{
    if (!ptr || bytes == 0) return 0;
    uintptr_t raw = (uintptr_t)ptr;
    if (raw + bytes < raw) return 0;
    simpleos_fv_lock();
    SimpleOsFvChunk *chunk = simpleos_fv_slot_locked(table);
    if (chunk) simpleos_fv_append_locked(chunk, raw, bytes);
    simpleos_fv_unlock();
    return chunk ? 1 : 0;
}

static int simpleos_fv_contains(const SimpleOsFvTable *table, uintptr_t ptr,
                                size_t bytes)
{
    if (!ptr || !bytes || ptr + bytes < ptr) return 0;
    simpleos_fv_lock();
    for (const SimpleOsFvChunk *chunk = &table->first; chunk; chunk = chunk->next) {
        for (size_t i = 0; i < chunk->count; ++i) {
            uintptr_t base = chunk->entries[i].ptr;
            size_t extent = chunk->entries[i].bytes;
            if (ptr >= base && ptr - base <= extent &&
                bytes <= extent - (ptr - base)) {
                simpleos_fv_unlock();
                return 1;
            }
        }
    }
    simpleos_fv_unlock();
    return 0;
}

int simpleos_fv_register_enum(void *ptr, size_t bytes)
{
    return simpleos_fv_register(&simpleos_fv_enums, ptr, bytes);
}

extern RuntimeValue rt_value_int(RuntimeValue value);
extern RuntimeValue rt_value_as_int(RuntimeValue value);

static SimpleOsFreestandingWideValueV1 *simpleos_fv_as_uint(RuntimeValue value)
{
    if (!HAS_HEADER(value)) return (SimpleOsFreestandingWideValueV1 *)0;
    uintptr_t raw = (uintptr_t)DECODE_PTR(value);
    if (!raw) return 0;
    /* Identified by the box's own magic/abi/kind header, NOT by membership in
     * simpleos_fv_wide -- see the note on rt_value_u64 below. */
    SimpleOsFreestandingWideValueV1 *box = (SimpleOsFreestandingWideValueV1 *)raw;
    if (box->magic != SIMPLEOS_FV_UINT_MAGIC ||
        box->abi_version != SIMPLEOS_FV_ABI_VERSION ||
        (box->kind != SIMPLEOS_FV_KIND_UINT && box->kind != SIMPLEOS_FV_KIND_INT)) return 0;
    return box;
}

RuntimeValue rt_value_u64(RuntimeValue bits)
{
    SimpleOsFreestandingWideValueV1 *box =
        (SimpleOsFreestandingWideValueV1 *)rt_object_alloc(sizeof(*box));
    /* Do NOT register into simpleos_fv_wide. That table is a fixed 4096-entry,
     * never-freed array, and rt_value_u64 boxes EVERY u64 the kernel creates --
     * LBAs, byte counts, file handles -- so any real workload exhausts it. The
     * VFS write path did exactly that and died on
     * "[PANIC] freestanding value registry: wide-value registry exhausted".
     * A monotonic fixed table cannot serve as an identity oracle for an
     * unbounded value population; the box's magic + abi_version + kind header
     * is the identity, and simpleos_fv_as_uint checks all three. This also
     * drops an O(n) spinlocked linear scan from every u64 unbox. */
    if (!box) SIMPLEOS_FV_PANIC("wide-value allocation failed");
    box->magic = SIMPLEOS_FV_UINT_MAGIC;
    box->abi_version = SIMPLEOS_FV_ABI_VERSION;
    box->kind = SIMPLEOS_FV_KIND_UINT;
    box->payload = (uint64_t)bits;
    return ENCODE_PTR(box);
}

/* An i64 that a tagged integer cannot hold (rt_value_int). */
RuntimeValue simpleos_wide_int(int64_t value)
{
    RuntimeValue boxed = rt_value_u64((RuntimeValue)value);
    simpleos_fv_as_uint(boxed)->kind = SIMPLEOS_FV_KIND_INT;
    return boxed;
}

int simpleos_is_wide_int(RuntimeValue value) { return simpleos_fv_as_uint(value) != 0; }

int simpleos_is_wide_unsigned(RuntimeValue value)
{
    SimpleOsFreestandingWideValueV1 *box = simpleos_fv_as_uint(value);
    return box && box->kind == SIMPLEOS_FV_KIND_UINT;
}

/* An unsigned word as a value: small when a tagged integer can hold it. The
 * signed twin is rt_value_int; rt_value_as_int reads both. */
RuntimeValue simpleos_word_value(uint64_t word)
{
    return word >> 60 ? rt_value_u64((RuntimeValue)word) : ENCODE_INT(word);
}

/* -1, 0, 1 by the numbers two integer values stand for, as the hosted runtime
 * orders them: an unsigned box from 2^63 on is above every signed integer, so
 * i64 -1 is NOT equal to u64 2^64-1 although the 64 bits are the same. */
int simpleos_int_compare(RuntimeValue a, RuntimeValue b)
{
    int64_t x = rt_value_as_int(a), y = rt_value_as_int(b);
    int above = (x < 0 && simpleos_is_wide_unsigned(a)) - (y < 0 && simpleos_is_wide_unsigned(b));
    if (above) return above;
    return x < y ? -1 : x > y;
}

/* The result of an operation on a and b: unsigned when one of them is. */
RuntimeValue simpleos_int_result(RuntimeValue a, RuntimeValue b, uint64_t bits)
{
    if (simpleos_is_wide_unsigned(a) || simpleos_is_wide_unsigned(b)) return simpleos_word_value(bits);
    return rt_value_int((RuntimeValue)bits);
}

RuntimeValue rt_value_as_u64(RuntimeValue value)
{
    SimpleOsFreestandingWideValueV1 *box = simpleos_fv_as_uint(value);
    if (box) return (RuntimeValue)box->payload;
    return value >> 3;
}

RuntimeValue rt_value_unbox_int(RuntimeValue value)
{
    SimpleOsFreestandingWideValueV1 *box = simpleos_fv_as_uint(value);
    if (box) return (RuntimeValue)box->payload;
    if (IS_INT(value)) return DECODE_INT(value);
    if (value == 11) return 1;
    if (value == 19) return 0;
    return value;
}

/* The name compiled code calls for the same read. */
RuntimeValue rt_value_as_int_wide(RuntimeValue value)
{
    return IS_NIL(value) ? 0 : rt_value_unbox_int(value); /* nil reads as 0, as on the host */
}

void *rt_struct_alloc(int64_t size)
{
    if (size <= 0) return 0;
    /* Every struct handed out is registered, so rt_struct_receiver_valid never
     * reports a live struct invalid. The slot is reserved BEFORE the struct is
     * allocated (there is no free hook to undo the allocation), all under the
     * registry lock: if the registry cannot grow, the heap is exhausted and the
     * allocation fails visibly (NULL) instead of returning an unregistered
     * struct. History: a full fixed 4096-entry table first made this return
     * NULL with a healthy heap, then (after that was "fixed" by ignoring the
     * registration result) silently returned unregistered structs. */
    simpleos_fv_lock();
    SimpleOsFvChunk *chunk = simpleos_fv_slot_locked(&simpleos_fv_structs);
    void *ptr = chunk ? SIMPLEOS_FV_ALLOC((size_t)size) : (void *)0;
    uintptr_t raw = (uintptr_t)ptr;
    if (!ptr || raw + (size_t)size < raw) {
        simpleos_fv_unlock();
        return 0;
    }
    simpleos_fv_append_locked(chunk, raw, (size_t)size);
    simpleos_fv_unlock();
    return ptr;
}

int8_t rt_struct_receiver_valid(RuntimeValue receiver,
                                RuntimeValue byte_offset,
                                RuntimeValue access_width)
{
    if (!receiver || byte_offset < 0 || access_width <= 0) return 0;
    uintptr_t base = ((uintptr_t)receiver) & ~(uintptr_t)TAG_MASK;
    uintptr_t offset = (uintptr_t)byte_offset;
    if (base + offset < base) return 0;
    return simpleos_fv_contains(&simpleos_fv_structs, base + offset,
                                (size_t)access_width) ? 1 : 0;
}

RuntimeValue rt_unwrap_or_trap(RuntimeValue value)
{
    if (!HAS_HEADER(value)) return value;
    uintptr_t raw = (uintptr_t)DECODE_PTR(value);
    if (!raw) return value;
    /* Identify the enum by its heap header, NOT by membership in
     * simpleos_fv_enums. Gating on the registry made `.unwrap()` a silent
     * NO-OP for the entire x86_64 freestanding kernel: nothing ever calls
     * simpleos_fv_register_enum (rt_enum_new in arch/x86_64/boot/
     * baremetal_stubs.c mallocs a RuntimeEnum and never registers it), so
     * simpleos_fv_enums stays permanently empty, simpleos_fv_contains always
     * returned 0, and every `.unwrap()` fell through returning the WRAPPER
     * instead of the payload. Downstream that hands a Some-box where a class
     * receiver is expected, and the first field load off it faults -- which is
     * exactly the L5 VFS blocker (g_root_fat32.unwrap() -> Fat32Core.open+0x20,
     * `movzbq 0x48(%rax)`). See doc/08_tracking/bug/
     * vfs_l5_fat32core_open_faults_on_new_file_write_2026-08-31.md.
     *
     * The header check is the same identification the sibling accessors
     * rt_enum_id / rt_enum_discriminant / rt_enum_payload already use on this
     * exact class of value, so this makes `.unwrap()` consistent with them
     * rather than uniquely broken. It is safe: `value` is heap-tagged, so raw
     * is a real allocation, and only hdr.type (offset 0) is read before the
     * HEAP_ENUM tag proves the object really is a 24-byte RuntimeEnum. */
    SimpleOsFreestandingEnumV1 *e = (SimpleOsFreestandingEnumV1 *)raw;
    if (e->hdr.type != HEAP_ENUM) return value;
    const uint32_t ok = 2405352012u, err = 4200179024u;
    const uint32_t some = 4053299545u, none = 2371748697u;
    /* Positional discriminants (Some/Ok=0, None/Err=1) are what the seed
     * emits: `Ok(x)` lowers to rt_enum_new(0, 0, x). Matching only the hashed
     * tags returned the enum WRAPPER for every positional Ok, so callers read
     * struct fields off the box (DmaAddrs.phys / DeviceGrant.bar0_phys = 0;
     * bug simpleos_x86_64_desktop_degraded_no_disk_2026-12-21). Mirrors
     * runtime_native.c rt_unwrap_or_trap. */
    if (e->enum_id == 1u) {
        if (e->discriminant == 0u || e->discriminant == some) return e->payload;
        if (e->discriminant == 1u || e->discriminant == none) SIMPLEOS_FV_PANIC("called unwrap on None");
        return value;
    }
    if (e->enum_id == 0u || e->enum_id == 2u) {
        if (e->discriminant == 0u) return e->payload;
        if (e->discriminant == 1u) SIMPLEOS_FV_PANIC("called unwrap on Err");
    }
    if (e->discriminant == ok) return e->payload;
    if (e->discriminant == err) SIMPLEOS_FV_PANIC("called unwrap on Err");
    return value;
}

RuntimeValue rt_enum_check_variant(RuntimeValue value,
                                   RuntimeValue expected_enum_id,
                                   RuntimeValue expected_discriminant)
{
    if (!HAS_HEADER(value)) return 0;
    uintptr_t raw = (uintptr_t)DECODE_PTR(value);
    if (!raw) return 0;
    SimpleOsFreestandingEnumV1 *e = (SimpleOsFreestandingEnumV1 *)raw;
    if (e->hdr.type != HEAP_ENUM) return 0;
    if (e->discriminant != (uint32_t)(int32_t)expected_discriminant) return 0;
    /* ID zero is the legacy untyped enum lane, including Result. The real
     * predicate is required by .is_ok()/.is_err(): the fabricated weak body
     * returned zero for Err, so callers skipped their error branch and
     * rt_unwrap_or_trap panicked on the same value. */
    if (expected_enum_id == 0 || e->enum_id == 0) return 1;
    return e->enum_id == (uint32_t)(int32_t)expected_enum_id ? 1 : 0;
}

RuntimeValue rt_is_present(RuntimeValue value)
{
    /* Twin of rt_is_none in baremetal_stubs.c and of the other freestanding
     * providers: nil, a nil-payload enum (Option.None) and a Result holding an
     * Err are absent, scalar values are present. The weak zero body made every `to_i64() ?? -1` in
     * DBFS checkpoint decoding choose -1 even for a valid Some. */
    if (IS_NIL(value)) return 0;
    if (!HAS_HEADER(value)) return 1;
    uintptr_t raw = (uintptr_t)DECODE_PTR(value);
    if (!raw) return 1;
    SimpleOsFreestandingEnumV1 *e = (SimpleOsFreestandingEnumV1 *)raw;
    if (e->hdr.type != HEAP_ENUM) return 1;
    if (IS_NIL(e->payload)) return 0;
    /* Result owns ids 0 and 2; 1 is the seed's Err, the other its hashed tag. */
    if ((e->enum_id == 0u || e->enum_id == 2u) &&
        (e->discriminant == 1u || e->discriminant == 4200179024u)) return 0;
    return 1;
}
