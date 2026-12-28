RuntimeValue rt_array_len(RuntimeValue arr)
{
    if (!IS_HEAP(arr)) return 0;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    return (!a || a->hdr.type != HEAP_ARRAY) ? 0 : (RuntimeValue)a->len;
}

RuntimeValue rt_arm_array_len_u32(RuntimeValue arr)
{
    RuntimeArray *tagged = IS_HEAP(arr) ? (RuntimeArray *)DECODE_PTR(arr) : (RuntimeArray *)0;
    if (tagged && tagged->hdr.type == HEAP_ARRAY && tagged->len <= tagged->cap)
        return (RuntimeValue)tagged->len;
    RuntimeArray *raw = (RuntimeArray *)(uintptr_t)(uint64_t)arr;
    if (raw && raw->hdr.type == HEAP_ARRAY && raw->len <= raw->cap)
        return (RuntimeValue)raw->len;
    return 0;
}

RuntimeValue rt_tuple_new(RuntimeValue len_rv)
{
    uint64_t len = simpleos_raw_or_encoded_int(len_rv);
    if (len > RV_HEAP_SIZE / sizeof(RuntimeValue)) rt_heap_exhausted((size_t)-1);
    RuntimeArray *a = (RuntimeArray *)rv_alloc(sizeof(RuntimeArray) + len * sizeof(RuntimeValue));
    if (!a) return NIL_VALUE;
    a->hdr.type = HEAP_ARRAY;
    a->hdr.size = (uint32_t)(sizeof(RuntimeArray) + len * sizeof(RuntimeValue));
    a->len = len;
    a->cap = len;
    a->items = runtime_array_inline_items(a);
    for (uint64_t i = 0; i < len; i++) a->items[i] = NIL_VALUE;
    return ENCODE_PTR(a);
}

RuntimeValue rt_tuple_get(RuntimeValue tuple, RuntimeValue index)
{
    return (int64_t)index < 0 ? NIL_VALUE : rt_array_get(tuple, index);
}

RuntimeValue rt_tuple_set(RuntimeValue tuple, RuntimeValue index, RuntimeValue value)
{
    return (int64_t)index < 0 ? 0 : rt_array_set(tuple, index, value);
}

uint8_t rt_mmio_read_u8(uint64_t addr)
{
    return *(volatile uint8_t *)(uintptr_t)addr;
}

RuntimeValue rt_volatile_read_u8(RuntimeValue addr)
{
    return (RuntimeValue)(uint64_t)*(volatile uint8_t *)(uintptr_t)(uint64_t)addr;
}

uint16_t rt_mmio_read_u16(uint64_t addr)
{
    return *(volatile uint16_t *)(uintptr_t)addr;
}

uint64_t rt_mmio_read_u32(uint64_t addr)
{
    return (uint64_t)*(volatile uint32_t *)(uintptr_t)addr;
}

uint64_t rt_mmio_read_u64(uint64_t addr)
{
    return *(volatile uint64_t *)(uintptr_t)addr;
}

void rt_mmio_write_u8(uint64_t addr, uint8_t value)
{
    *(volatile uint8_t *)(uintptr_t)addr = value;
}

void rt_mmio_write_u16(uint64_t addr, uint16_t value)
{
    *(volatile uint16_t *)(uintptr_t)addr = value;
}

void rt_mmio_write_u32(uint64_t addr, uint32_t value)
{
    *(volatile uint32_t *)(uintptr_t)addr = value;
}

void rt_mmio_write_u64(uint64_t addr, uint64_t value)
{
    *(volatile uint64_t *)(uintptr_t)addr = value;
}

RuntimeValue rt_len(RuntimeValue value)
{
    if (!IS_HEAP(value)) return 0;
    HeapHeader *hdr = (HeapHeader *)DECODE_PTR(value);
    if (!hdr) return 0;
    if (hdr->type == HEAP_STRING) return (RuntimeValue)((RuntimeString *)hdr)->len;
    if (hdr->type == HEAP_ARRAY) return (RuntimeValue)((RuntimeArray *)hdr)->len;
    /* Dicts answer their pair count rather than a flat 0. Same defect family as
     * the rt_index_get/rt_index_set dict gaps below: a kind this function does
     * not recognise gets a plausible-looking answer instead of an honest one,
     * and `d.len() == 0` on a populated dict reads as "empty" everywhere. */
    if (hdr->type == HEAP_DICT) return (RuntimeValue)simpleos_dict_count(value);
    return 0;
}

/* Forward declaration: rt_string_char_at is defined further down this TU, but
 * rt_index_get below must route text subscripts to it. */
RuntimeValue rt_string_char_at(RuntimeValue str, RuntimeValue idx);

RuntimeValue rt_index_get(RuntimeValue value, RuntimeValue index)
{
    if (!IS_HEAP(value)) return NIL_VALUE;
    HeapHeader *hdr = (HeapHeader *)DECODE_PTR(value);
    if (!hdr) return NIL_VALUE;
    /* DICT FIRST, and deliberately BEFORE the IS_INT(index) guard: a dict key
     * is an arbitrary RuntimeValue (this lane's real case is
     * `Dict<SymbolId, HirFunction>`, whose key is a heap struct handle, not an
     * int). The old `if (!IS_INT(index)) return NIL_VALUE;` opening line
     * rejected every such key before the receiver was even examined. */
    if (hdr->type == HEAP_DICT) return simpleos_dict_lookup(value, index);
    if (!IS_INT(index)) return NIL_VALUE;
    if (hdr->type == HEAP_ARRAY) return rt_array_get(value, (RuntimeValue)DECODE_INT(index));
    /* A TEXT subscript (`s[i]`) lowers to rt_index_get exactly like an array
     * subscript does, but this function used to recognise only HEAP_ARRAY and
     * fall through to NIL for every string — so `s[i]` was nil for EVERY index,
     * and any scanner built on it (redact's _is_key_char/_run_* loops, the
     * caret component row) silently produced an empty result rather than
     * failing. rt_string_char_at already existed and was simply never reached
     * from here. It takes a RAW index (`int64_t i = (int64_t)idx`), hence the
     * DECODE_INT, matching the rt_array_get call above. Byte-indexed, which is
     * the same basis as this runtime's rt_len for strings.
     * Measured 2026-08-31: in-guest probe `acc = acc + s[i]` over 5 chars
     * returned "" before this change and the source text after it. */
    if (hdr->type == HEAP_STRING) {
        int64_t i = DECODE_INT(index);
        if (i < 0) i += (int64_t)((RuntimeString *)hdr)->len;
        return rt_string_char_at(value, (RuntimeValue)i);
    }
    return NIL_VALUE;
}

RuntimeValue rt_index_set(RuntimeValue value, RuntimeValue index, RuntimeValue item)
{
    /* Receiver kind is decided FIRST. This function used to open with
     * `if (!IS_INT(index)) return 0;` and then unconditionally call
     * rt_array_set — it never looked at what it was writing INTO. For a DICT
     * receiver with a non-int key that opening line returned 0 immediately and
     * THE WRITE WAS SILENTLY DROPPED; for an int key it would have scribbled
     * through the array path into a dict's memory.
     *
     * This is the exact mirror of the rt_index_get HEAP_ARRAY-only defect fixed
     * directly above, one notch further along, and it is what stalled the
     * riscv64 in-guest interpreter row: HIR lowering populates
     * `HirModule.functions : Dict<SymbolId, HirFunction>` with `d[sym] = fn`,
     * which lowers to rt_index_set with a heap-struct key. Every one of those
     * writes was discarded, so the dict stayed EMPTY, `.values()` yielded
     * nothing, the `f.name == "main"` loop body never executed once, and
     * InterpreterBackendImpl.interpret_hir_module reported
     * "module has no main function" — with no trap and no error, because
     * dropping a write is silent by construction.
     *
     * (The `hir.functions.len() > 0` guard upstream still passed, which is why
     * this looked like an iteration/compare defect rather than an empty dict:
     * `.len()` did not route here at all.) */
    if (IS_HEAP(value)) {
        HeapHeader *hdr = (HeapHeader *)DECODE_PTR(value);
        if (hdr && hdr->type == HEAP_DICT) {
            return (RuntimeValue)simpleos_dict_store(value, index, item);
        }
    }
    if (!IS_INT(index)) return 0;
    return rt_array_set(value, (RuntimeValue)DECODE_INT(index), item);
}

RuntimeValue rt_enum_new(RuntimeValue enum_id_rv, RuntimeValue disc_rv, RuntimeValue payload)
{
    RuntimeEnum *e = (RuntimeEnum *)rv_alloc(sizeof(RuntimeEnum));
    if (!e) return NIL_VALUE;
    e->hdr.type = HEAP_ENUM;
    e->hdr.size = (uint32_t)sizeof(RuntimeEnum);
    e->enum_id = (uint32_t)(int32_t)enum_id_rv;
    e->discriminant = (uint32_t)(int32_t)disc_rv;
    e->payload = payload;
    return ENCODE_PTR(e);
}

#include "rv64_value_abi.inc.h"

RuntimeValue rt_enum_payload(RuntimeValue value)
{
    if (!IS_HEAP(value)) return value;
    RuntimeEnum *e = (RuntimeEnum *)DECODE_PTR(value);
    return (!e || e->hdr.type != HEAP_ENUM) ? value : e->payload;
}

RuntimeValue rt_enum_check_discriminant(RuntimeValue value, RuntimeValue expected)
{
    if (!IS_HEAP(value)) return 0;
    RuntimeEnum *e = (RuntimeEnum *)DECODE_PTR(value);
    if (!e || e->hdr.type != HEAP_ENUM) return 0;
    return e->discriminant == (uint32_t)(int32_t)expected ? 1 : 0;
}

RuntimeValue rt_string_char_at(RuntimeValue str, RuntimeValue idx)
{
    if (!IS_HEAP(str)) return NIL_VALUE;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
    int64_t i = (int64_t)idx;
    if (!s || s->hdr.type != HEAP_STRING || i < 0 || (uint32_t)i >= s->len) return NIL_VALUE;
    return rt_string_new((RuntimeValue)(uintptr_t)(s->data + i), 1);
}

RuntimeValue rt_string_chars(RuntimeValue str)
{
    RuntimeString *s = IS_HEAP(str) ? (RuntimeString *)DECODE_PTR(str) : (RuntimeString *)0;
    RuntimeValue arr = rt_array_new(ENCODE_INT(s && s->hdr.type == HEAP_STRING ? s->len : 0));
    if (!s || s->hdr.type != HEAP_STRING) return arr;
    for (uint32_t i = 0; i < s->len;) {
        uint8_t lead = (uint8_t)s->data[i];
        uint32_t width = 1;
        if (lead >= 0xC2 && lead <= 0xDF && i + 2 <= s->len) width = 2;
        else if (lead >= 0xE0 && lead <= 0xEF && i + 3 <= s->len) width = 3;
        else if (lead >= 0xF0 && lead <= 0xF4 && i + 4 <= s->len) width = 4;
        arr = rt_array_push_handle(arr, rt_string_new((RuntimeValue)(uintptr_t)&s->data[i], (RuntimeValue)width));
        i += width;
    }
    return arr;
}

RuntimeValue rt_string_eq(RuntimeValue a, RuntimeValue b)
{
    if (!IS_HEAP(a) || !IS_HEAP(b)) return 0;
    RuntimeString *sa = (RuntimeString *)DECODE_PTR(a);
    RuntimeString *sb = (RuntimeString *)DECODE_PTR(b);
    if (!sa || !sb || sa->hdr.type != HEAP_STRING || sb->hdr.type != HEAP_STRING) return 0;
    if (sa->len != sb->len) return 0;
    for (uint32_t i = 0; i < sa->len; i++) {
        if (sa->data[i] != sb->data[i]) return 0;
    }
    return 1;
}

RuntimeValue rt_string_starts_with(RuntimeValue str, RuntimeValue prefix)
{
    if (!IS_HEAP(str) || !IS_HEAP(prefix)) return 0;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
    RuntimeString *p = (RuntimeString *)DECODE_PTR(prefix);
    if (!s || !p || s->hdr.type != HEAP_STRING || p->hdr.type != HEAP_STRING) return 0;
    if (p->len > s->len) return 0;
    for (uint32_t i = 0; i < p->len; i++) {
        if (s->data[i] != p->data[i]) return 0;
    }
    return 1;
}

