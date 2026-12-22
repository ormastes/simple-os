/* Array storage primitives that compiled library code calls directly.
 *
 * An array holds either 8-byte tagged slots or, with GC_BYTE_PACKED set, one
 * raw byte per element. Offsets, counts and the fill value arrive as raw
 * integers. The contracts are those of src/runtime/runtime_native.c in
 * ormastes/simple. */
#include <stddef.h>
#include <stdint.h>

typedef int64_t RuntimeValue;

#define NIL_VALUE ((RuntimeValue)3)
#define TRUE_VALUE 11ULL
#define ENCODE_INT(v) ((RuntimeValue)((uint64_t)(int64_t)(v) << 3))
#define HEAP_STRING 1
#define HEAP_ARRAY 2
#define GC_BYTE_PACKED 0x08

typedef struct {
    uint8_t object_type;
    uint8_t gc_flags;
    uint16_t reserved;
    uint32_t size;
    uint64_t len;
    uint64_t cap;
    void *items;
} Array;

extern void *malloc(size_t size);
extern void *memcpy(void *dst, const void *src, size_t n);
extern RuntimeValue rt_bytes_alloc_packed(RuntimeValue len);
extern RuntimeValue rt_string_from_cstr(const char *text);
extern RuntimeValue rt_panic(RuntimeValue message);
extern RuntimeValue rt_string_to_int(RuntimeValue text);

static Array *array_of(RuntimeValue value)
{
    if (((uint64_t)value & 7) != 1) return NULL;
    Array *a = (Array *)((uint64_t)value & ~7ULL);
    return a && a->object_type == HEAP_ARRAY ? a : NULL;
}

static void *array_data(Array *a)
{
    return a->items ? a->items : (void *)(a + 1);
}

/* Overwrite dst[off .. off+count] and return the count. Every store is
 * volatile and a fence follows, so wiping a secret cannot be optimised away.
 * A bad handle or a range outside the array writes nothing and returns -1. */
int64_t rt_array_fill_span(RuntimeValue dst, int64_t off, int64_t count, int64_t value)
{
    if (count <= 0) return 0;
    Array *a = array_of(dst);
    if (!a || off < 0 || (uint64_t)count > a->len ||
        (uint64_t)off > a->len - (uint64_t)count) return -1;
    if (a->gc_flags & GC_BYTE_PACKED) {
        volatile uint8_t *bytes = (volatile uint8_t *)array_data(a) + off;
        for (int64_t i = 0; i < count; i++) bytes[i] = (uint8_t)value;
    } else {
        volatile RuntimeValue *slots = (volatile RuntimeValue *)array_data(a) + off;
        for (int64_t i = 0; i < count; i++) slots[i] = ENCODE_INT(value);
    }
    __sync_synchronize();
    return count;
}

/* Change the length within the allocated capacity; 1 when done, else 0. */
int8_t rt_array_set_len_known(RuntimeValue array, int64_t len)
{
    Array *a = array_of(array);
    if (!a || len < 0 || (uint64_t)len > a->cap) return 0;
    a->len = (uint64_t)len;
    return 1;
}

/* A zero-filled packed [u8] of `len` bytes. */
RuntimeValue rt_byte_array_new_len(uint64_t len)
{
    if (len > (uint64_t)INT64_MAX >> 3) return NIL_VALUE;
    return rt_bytes_alloc_packed(ENCODE_INT(len));
}

/* A copy with its own storage; a packed [u8] stays packed. */
RuntimeValue rt_array_copy(RuntimeValue array)
{
    Array *a = array_of(array);
    if (!a) return array;
    size_t width = a->gc_flags & GC_BYTE_PACKED ? 1 : sizeof(RuntimeValue);
    size_t bytes = (size_t)a->len * width;
    size_t reserve = bytes ? bytes : sizeof(RuntimeValue);
    Array *copy = (Array *)malloc(sizeof(Array) + reserve);
    if (!copy) return NIL_VALUE;
    *copy = *a;
    copy->size = (uint32_t)(sizeof(Array) + reserve);
    copy->cap = reserve / width;
    copy->items = copy + 1;
    memcpy(copy->items, array_data(a), bytes);
    return (RuntimeValue)((uint64_t)(uintptr_t)copy | 1);
}

/* `value as i64` where the compiler does not know the type of `value`. */
int64_t rt_any_cast_int(RuntimeValue value)
{
    uint64_t bits = (uint64_t)value;
    switch (bits & 7) {
    case 0: return value >> 3;
    case 1: {
        const Array *object = (const Array *)(bits & ~7ULL);
        return object && object->object_type == HEAP_STRING ? rt_string_to_int(value) : value;
    }
    case 2: {
        union { uint64_t bits; double number; } f = { .bits = bits & ~7ULL };
        return (int64_t)f.number;
    }
    default: return bits == TRUE_VALUE;
    }
}

/* This runtime has no packed [f64], so compiled code reaches this only after
 * reading a wrong storage flag. */
void rt_typed_f64_store_type_trap(void)
{
    rt_panic(rt_string_from_cstr("f64 array store: the value is not a float"));
}
