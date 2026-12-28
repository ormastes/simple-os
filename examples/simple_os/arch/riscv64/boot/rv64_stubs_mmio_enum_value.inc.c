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

/* Defined in rv64_dict.inc.h, included below. */
int8_t       simpleos_dict_store(RuntimeValue dict, RuntimeValue key, RuntimeValue item);
RuntimeValue simpleos_dict_lookup(RuntimeValue dict, RuntimeValue key);
uint64_t     simpleos_dict_count(RuntimeValue dict);

RuntimeValue rt_len(RuntimeValue value)
{
    if (!IS_HEAP(value)) return 0;
    HeapHeader *hdr = (HeapHeader *)DECODE_PTR(value);
    if (!hdr) return 0;
    if (hdr->type == HEAP_STRING) return (RuntimeValue)((RuntimeString *)hdr)->len;
    if (hdr->type == HEAP_ARRAY) return (RuntimeValue)((RuntimeArray *)hdr)->len;
    if (hdr->type == HEAP_DICT) return (RuntimeValue)simpleos_dict_count(value);
    return 0;
}

RuntimeValue rt_string_char_at(RuntimeValue str, RuntimeValue idx);

RuntimeValue rt_index_get(RuntimeValue value, RuntimeValue index)
{
    /* Receiver kind is decided BEFORE the key kind. The old opening line
     * `if (!IS_INT(index)) return NIL_VALUE;` made every dict read with a
     * non-int key (text, SymbolId) answer nil without ever looking at what it
     * was reading FROM. */
    if (!IS_HEAP(value)) return NIL_VALUE;
    HeapHeader *hdr0 = (HeapHeader *)DECODE_PTR(value);
    if (hdr0 && hdr0->type == HEAP_DICT) return simpleos_dict_lookup(value, index);
    if (!IS_INT(index)) return NIL_VALUE;
    HeapHeader *hdr = hdr0;
    if (!hdr) return NIL_VALUE;
    if (hdr->type == HEAP_ARRAY) return rt_array_get(value, (RuntimeValue)DECODE_INT(index));
    /* A TEXT subscript (`s[i]`) lowers to rt_index_get exactly like an array
     * subscript, but this recognised only HEAP_ARRAY and fell through to NIL
     * for every string -- so `s[i]` was nil for EVERY index and any text
     * scanner built on it silently produced an empty result. rt_string_char_at
     * already existed in this TU and was simply never reached from here; it
     * takes a RAW index, hence the DECODE_INT, matching rt_array_get above.
     * NOTE: this TU, not baremetal_runtime_core.inc.c, is the definition that
     * actually WINS the link -- verified by objdump on kernel.elf. Fixing only
     * the .inc.c copy changed nothing in-guest. */
    if (hdr->type == HEAP_STRING) {
        int64_t i = DECODE_INT(index);
        if (i < 0) i += (int64_t)((RuntimeString *)hdr)->len;
        return rt_string_char_at(value, (RuntimeValue)i);
    }
    return NIL_VALUE;
}

RuntimeValue rt_index_set(RuntimeValue value, RuntimeValue index, RuntimeValue item)
{
    /* THE riscv64 in-guest row-1 blocker (2026-09-01). `d[k] = v` lowers to
     * rt_index_set. This function opened with `if (!IS_INT(index)) return 0;`
     * and so DISCARDED, silently and without a trap, every write into a dict
     * with a non-int key -- which is every dict in the frontend:
     * `ParserModule.functions : Dict<text, ParserFunction>` and
     * `HirModule.functions : Dict<SymbolId, HirFunction>`.
     *
     * Measured in-guest under real OpenSBI fw_payload: the parser's
     * `function_order` ARRAY held 1 entry while its `functions` DICT held 0,
     * and `interpret_hir_module` then correctly reported "module has no main
     * function". simpleos_dict_store was entered ZERO times across the boot.
     *
     * The identical arm was added to baremetal_runtime_core.inc.c's copy of
     * this function first and moved nothing, because THIS TU is the definition
     * that wins the link -- the same trap the rt_index_get note above records.
     * Verified here with `nm kernel.elf`: rt_index_set resolves into this
     * file's address range, and rt_dict_set / simpleos_dict_store were absent
     * from the linked image entirely. */
    if (IS_HEAP(value)) {
        HeapHeader *hdr = (HeapHeader *)DECODE_PTR(value);
        if (hdr && hdr->type == HEAP_DICT)
            return (RuntimeValue)simpleos_dict_store(value, index, item);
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
#include "rv64_codegen_calls.inc.h"

void rt_enum_register_name(uint32_t enum_id, uint32_t discriminant, const uint8_t *name_ptr, int64_t name_len, int64_t arity)
{
    (void)enum_id;
    (void)discriminant;
    (void)name_ptr;
    (void)name_len;
    (void)arity;
}

void rt_enum_register_renderer(uint32_t enum_id, int64_t (*render)(int64_t))
{
    (void)enum_id;
    (void)render;
}

RuntimeValue rt_value_not_callable(RuntimeValue callee)
{
    (void)callee;
    uart_puts("[rv64-rt] error: non-callable callee\r\n");
    return NIL_VALUE;
}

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

/* The seed lowers `match`/`is_ok()` on Result/Option to this typed predicate
 * (hosted twin: src/runtime/runtime_native.c rt_enum_check_variant; arm64
 * twin: arch/arm64/boot/baremetal_stubs.c). Without it every riscv64 kernel
 * whose closure matches a Result fails to link. Enum id 0 is the untyped lane
 * (Result/Option), so it matches any id. */
int8_t rt_enum_check_variant(int64_t value, int64_t expected_enum_id, int64_t expected_discriminant)
{
    if (!IS_HEAP((RuntimeValue)value)) return 0;
    RuntimeEnum *e = (RuntimeEnum *)DECODE_PTR((RuntimeValue)value);
    if (!e || e->hdr.type != HEAP_ENUM) return 0;
    if ((int64_t)e->discriminant != expected_discriminant) return 0;
    return expected_enum_id == 0 || e->enum_id == 0 || (int64_t)e->enum_id == expected_enum_id;
}

/* Hosted-ABI ports needed by the stdlib NVFS/DBFS closure (riscv64 NVFS-root
 * lane, examples/09_embedded/simple_os/arch/riscv64/nvfs_root_entry.spl).
 * Twins: src/runtime/runtime_native.c and arch/arm64/boot/baremetal_stubs.c. */

/* `.?` presence: nil and a nil-payload enum (None) are absent (arm64 twin's
 * rt_is_none rule). */
int8_t rt_is_present(int64_t value)
{
    RuntimeValue v = (RuntimeValue)value;
    if (v == NIL_VALUE) return 0;
    if (IS_HEAP(v)) {
        RuntimeEnum *e = (RuntimeEnum *)DECODE_PTR(v);
        if (e && e->hdr.type == HEAP_ENUM && e->payload == NIL_VALUE) return 0;
    }
    return 1;
}

/* Erased `.to_i64()`: parse a string receiver, identity for anything else. */
RuntimeValue rt_string_to_int(RuntimeValue value);
int64_t rt_to_int_dynamic(int64_t value)
{
    RuntimeValue v = (RuntimeValue)value;
    if (IS_HEAP(v)) {
        HeapHeader *h = (HeapHeader *)DECODE_PTR(v);
        if (h && h->type == HEAP_STRING) return (int64_t)rt_string_to_int(v);
    }
    return value;
}

/* Full-width u64 boxing for erased slots. Values that fit the 61-bit tagged
 * int lane stay tagged; larger ones are boxed so no high bits are lost. */
#define HEAP_WIDE_UINT 21U
typedef struct { HeapHeader hdr; uint64_t value; } RuntimeWideUInt;

RuntimeValue rt_value_u64(RuntimeValue bits)
{
    uint64_t value = (uint64_t)bits;
    if (value <= (uint64_t)(INT64_MAX >> 3)) return ENCODE_INT((int64_t)value);
    RuntimeWideUInt *u = (RuntimeWideUInt *)rv_alloc(sizeof(RuntimeWideUInt));
    if (!u) return ENCODE_INT((int64_t)value);
    u->hdr.type = HEAP_WIDE_UINT;
    u->hdr.size = (uint32_t)sizeof(RuntimeWideUInt);
    u->value = value;
    return ENCODE_PTR(u);
}

RuntimeValue rt_value_as_u64(RuntimeValue value)
{
    if (IS_HEAP(value)) {
        HeapHeader *h = (HeapHeader *)DECODE_PTR(value);
        if (h && h->type == HEAP_WIDE_UINT) return (RuntimeValue)((RuntimeWideUInt *)h)->value;
    }
    if (IS_INT(value)) return (RuntimeValue)((uint64_t)value >> 3);
    return value;
}

RuntimeValue rt_array_remove(RuntimeValue arr, RuntimeValue idx)
{
    if (!IS_HEAP(arr)) return NIL_VALUE;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!a || a->hdr.type != HEAP_ARRAY) return NIL_VALUE;
    int64_t i = IS_INT(idx) ? DECODE_INT(idx) : (int64_t)idx;
    if (i < 0 || (uint64_t)i >= a->len) return NIL_VALUE;
    RuntimeValue removed = a->items[i];
    for (uint64_t j = (uint64_t)i; j + 1 < a->len; j++) a->items[j] = a->items[j + 1];
    a->len--;
    a->items[a->len] = NIL_VALUE;
    return removed;
}

