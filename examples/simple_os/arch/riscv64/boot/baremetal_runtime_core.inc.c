#include "rv64_core_prelude.inc.c"
static RuntimeValue rt_array_push_handle(RuntimeValue arr, RuntimeValue value)
{
    if (!IS_HEAP(arr)) return NIL_VALUE;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!a || a->hdr.type != HEAP_ARRAY) return NIL_VALUE;
    if (a->len >= a->cap) {
        uint64_t new_cap = a->cap ? a->cap * 2U : 16U;
        /* The array header remains stable while its item storage moves. */
        RuntimeValue *grown = (RuntimeValue *)rv_alloc((size_t)new_cap * sizeof(RuntimeValue));
        if (!grown) return NIL_VALUE;
        RuntimeValue *old_items = runtime_array_items(a);
        for (uint64_t i = 0; i < a->len; i++) grown[i] = old_items[i];
        for (uint64_t i = a->len; i < new_cap; i++) grown[i] = NIL_VALUE;
        a->items = grown;
        a->cap = new_cap;
    }
    runtime_array_items(a)[a->len++] = value;
    return arr;
}

RuntimeValue rt_array_new(RuntimeValue cap_val)
{
    uint64_t cap = simpleos_raw_or_encoded_int(cap_val);
    if (cap == 0) cap = 16;
    if (cap < 16) cap = 16;
    if (cap > RV_HEAP_SIZE / sizeof(RuntimeValue)) rt_heap_exhausted((size_t)-1);
    RuntimeArray *a = (RuntimeArray *)rv_alloc(sizeof(RuntimeArray) + cap * sizeof(RuntimeValue));
    if (!a) return NIL_VALUE;
    a->hdr.type = HEAP_ARRAY;
    a->hdr.size = (uint32_t)(sizeof(RuntimeArray) + cap * sizeof(RuntimeValue));
    a->len = 0;
    a->cap = cap;
    a->items = runtime_array_inline_items(a);
    for (uint64_t i = 0; i < cap; i++) a->items[i] = NIL_VALUE;
    return ENCODE_PTR(a);
}

RuntimeValue rt_array_new_with_cap(int64_t cap)
{
    return rt_array_new((RuntimeValue)cap);
}

int8_t rt_array_push(RuntimeValue arr, RuntimeValue value)
{
    return rt_array_push_handle(arr, value) != NIL_VALUE;
}

RuntimeValue rt_array_pop(RuntimeValue arr)
{
    if (!IS_HEAP(arr)) return NIL_VALUE;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!a || a->hdr.type != HEAP_ARRAY || a->len == 0) return NIL_VALUE;
    RuntimeValue *items = runtime_array_items(a);
    a->len--;
    RuntimeValue value = items[a->len];
    items[a->len] = NIL_VALUE;
    return value;
}

RuntimeValue rt_array_get(RuntimeValue arr, RuntimeValue idx)
{
    if (!IS_HEAP(arr)) return NIL_VALUE;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    int64_t i = (int64_t)idx;
    if (a && i < 0) i += (int64_t)a->len;
    if (!a || a->hdr.type != HEAP_ARRAY || i < 0 || (uint64_t)i >= a->len) return NIL_VALUE;
    return runtime_array_items(a)[i];
}

int8_t rt_array_set(RuntimeValue arr, RuntimeValue idx, RuntimeValue value)
{
    if (!IS_HEAP(arr)) return 0;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    int64_t i = (int64_t)idx;
    if (a && i < 0) i += (int64_t)a->len;
    if (!a || a->hdr.type != HEAP_ARRAY || i < 0 || (uint64_t)i >= a->len) return 0;
    runtime_array_items(a)[i] = value;
    return 1;
}

#include "rv64_core_mmio_enum_str.inc.c"
RuntimeValue rt_string_replace_all(RuntimeValue str, RuntimeValue old_val, RuntimeValue new_val)
{
    if (!IS_HEAP(str) || !IS_HEAP(old_val) || !IS_HEAP(new_val)) return NIL_VALUE;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
    RuntimeString *o = (RuntimeString *)DECODE_PTR(old_val);
    RuntimeString *n = (RuntimeString *)DECODE_PTR(new_val);
    if (!s || !o || !n || s->hdr.type != HEAP_STRING || o->hdr.type != HEAP_STRING || n->hdr.type != HEAP_STRING) {
        return NIL_VALUE;
    }
    if (o->len == 0 || o->len > s->len) return str;

    uint32_t count = 0;
    for (uint32_t i = 0; o->len <= s->len - i;) {
        uint32_t j = 0;
        while (j < o->len && s->data[i + j] == o->data[j]) j++;
        if (j == o->len) {
            count++;
            i += o->len;
        } else {
            i++;
        }
    }
    if (count == 0) return str;

    uint64_t out_len_wide =
        (uint64_t)s->len - (uint64_t)count * o->len + (uint64_t)count * n->len;
    if (out_len_wide > (uint64_t)UINT32_MAX - sizeof(RuntimeString) - 1U) return str;
    uint32_t out_len = (uint32_t)out_len_wide;
    RuntimeString *out = (RuntimeString *)rv_alloc(sizeof(RuntimeString) + out_len + 1U);
    if (!out) return str;
    out->hdr.type = HEAP_STRING;
    out->hdr.size = (uint32_t)(sizeof(RuntimeString) + out_len + 1U);
    out->len = out_len;

    uint32_t in = 0;
    uint32_t out_i = 0;
    while (in < s->len) {
        uint32_t j = 0;
        while (j < o->len && j < s->len - in && s->data[in + j] == o->data[j]) j++;
        if (j == o->len) {
            for (uint32_t k = 0; k < n->len; k++) out->data[out_i++] = n->data[k];
            in += o->len;
        } else {
            out->data[out_i++] = s->data[in++];
        }
    }
    out->data[out_len] = 0;
    return ENCODE_PTR(out);
}

RuntimeValue rt_string_replace(RuntimeValue str, RuntimeValue old_val, RuntimeValue new_val)
{
    return rt_string_replace_all(str, old_val, new_val);
}

#include "rv64_core_text_ops.inc.c"
/* Slice over a string (byte range) or an array (element range), honouring a
 * step, with Python-style negative-index normalisation — same contract as the
 * hosted rt_slice(value, start, end, step). */
RuntimeValue rt_slice(RuntimeValue value, RuntimeValue start_v, RuntimeValue end_v, RuntimeValue step_v)
{
    int64_t step = (int64_t)step_v;
    if (step == 0) step = 1;
    if (!IS_HEAP(value)) return value;

    HeapHeader *h = (HeapHeader *)DECODE_PTR(value);
    if (!h) return value;

    int64_t n;
    if (h->type == HEAP_STRING) {
        n = (int64_t)((RuntimeString *)h)->len;
    } else if (h->type == HEAP_ARRAY) {
        n = (int64_t)((RuntimeArray *)h)->len;
    } else {
        return value;
    }

    int64_t start = (int64_t)start_v;
    int64_t end = (int64_t)end_v;
    if (start < 0) start += n;
    if (end < 0) end += n;
    if (start < 0) start = 0;
    if (end > n) end = n;

    if (h->type == HEAP_STRING) {
        RuntimeString *s = (RuntimeString *)h;

        /* The contiguous forward slice — which is what `.substring(a, b)`
         * lowers to and is overwhelmingly the common case — is served by ONE
         * allocation. The obvious char-by-char concat loop is not merely slow
         * here: rv_alloc draws on a 64 KiB bump heap that never frees, so two
         * allocations per character exhausted it inside a single
         * json_find scan over a 47-byte string and the guest hung with no trap
         * message (measured 2026-08-31, the caret row stalled right after
         * printing its built message). Bulk-copying is the fix, not a
         * micro-optimisation. */
        if (step == 1) {
            int64_t take = end - start;
            if (take <= 0) return rt_string_new((RuntimeValue)(uintptr_t)"", 0);
            return rt_string_new((RuntimeValue)(uintptr_t)(s->data + start), (RuntimeValue)take);
        }

        /* Strided/reverse slices are rare; build the bytes into one buffer
         * first so this path still costs a single allocation. */
        int64_t count = 0;
        if (step > 0) { for (int64_t i = start; i < end; i += step) count++; }
        else { for (int64_t i = start; i > end; i += step) { if (i >= 0 && i < n) count++; } }
        if (count <= 0) return rt_string_new((RuntimeValue)(uintptr_t)"", 0);
        char *buf = (char *)rv_alloc((size_t)count + 1U);
        if (!buf) return NIL_VALUE;
        int64_t w = 0;
        if (step > 0) { for (int64_t i = start; i < end; i += step) buf[w++] = s->data[i]; }
        else { for (int64_t i = start; i > end; i += step) { if (i >= 0 && i < n) buf[w++] = s->data[i]; } }
        buf[w] = 0;
        return rt_string_new((RuntimeValue)(uintptr_t)buf, (RuntimeValue)w);
    }

    RuntimeArray *a = (RuntimeArray *)h;
    RuntimeValue *items = runtime_array_items(a);
    if (step == 1) {
        int64_t count = end > start ? end - start : 0;
        RuntimeValue out = rt_array_new(ENCODE_INT(count > 0 ? count : 1));
        if (out == NIL_VALUE) return NIL_VALUE;
        if (count > 0) {
            RuntimeArray *dst = (RuntimeArray *)DECODE_PTR(out);
            memcpy(runtime_array_items(dst), items + start, (size_t)count * sizeof(RuntimeValue));
            dst->len = (uint64_t)count;
        }
        return out;
    }
    int64_t count = 0;
    if (step > 0) {
        for (int64_t i = start; i < end; i += step) count++;
    } else {
        for (int64_t i = start; i > end; i += step) {
            if (i >= 0 && i < n) count++;
        }
    }
    RuntimeValue out = rt_array_new(ENCODE_INT(count > 0 ? count : 1));
    if (out == NIL_VALUE) return NIL_VALUE;
    if (count > 0) {
        RuntimeArray *dst = (RuntimeArray *)DECODE_PTR(out);
        RuntimeValue *dst_items = runtime_array_items(dst);
        int64_t w = 0;
        if (step > 0) {
            for (int64_t i = start; i < end; i += step) dst_items[w++] = items[i];
        } else {
            for (int64_t i = start; i > end; i += step) {
                if (i < 0 || i >= n) continue;
                dst_items[w++] = items[i];
            }
        }
        dst->len = (uint64_t)w;
    }
    return out;
}

#include "rv64_core_collections_closures.inc.c"
RuntimeValue rt_array_concat(RuntimeValue left, RuntimeValue right)
{
    RuntimeArray *a = IS_HEAP(left) ? (RuntimeArray *)DECODE_PTR(left) : (RuntimeArray *)0;
    RuntimeArray *b = IS_HEAP(right) ? (RuntimeArray *)DECODE_PTR(right) : (RuntimeArray *)0;
    if (a && a->hdr.type != HEAP_ARRAY) a = 0;
    if (b && b->hdr.type != HEAP_ARRAY) b = 0;
    uint64_t la = a ? a->len : 0;
    uint64_t lb = b ? b->len : 0;
    size_t max_elems = RV_HEAP_SIZE / sizeof(RuntimeValue);
    if (la > (uint64_t)max_elems || lb > (uint64_t)max_elems - la) {
        rt_heap_exhausted((size_t)-1);
    }
    uint64_t total = la + lb;
    RuntimeValue out = rt_array_new(ENCODE_INT((int64_t)(total > 0 ? total : 1)));
    if (out == NIL_VALUE) return NIL_VALUE;
    RuntimeArray *dst = (RuntimeArray *)DECODE_PTR(out);
    RuntimeValue *dst_items = runtime_array_items(dst);
    if (la > 0) memcpy(dst_items, runtime_array_items(a), (size_t)la * sizeof(RuntimeValue));
    if (lb > 0) memcpy(dst_items + la, runtime_array_items(b), (size_t)lb * sizeof(RuntimeValue));
    dst->len = total;
    return out;
}

#include "rv64_core_float_diag.inc.c"
RuntimeValue rt_unwrap_or_trap(RuntimeValue value)
{
    if (value == NIL_VALUE) {
        serial_puts("\r\n[TRAP] rt_unwrap_or_trap: unwrapped a nil optional\r\n");
        rt_qemu_exit_failure();
        for (;;) { __asm__ volatile("wfi"); }
    }
    /* AND IT MUST ALSO ACTUALLY UNWRAP. Until 2026-09-01 this function's ONLY
     * check was the `== NIL_VALUE` one above, so a boxed `Some(x)` was returned
     * VERBATIM -- the caller got the 24-byte RuntimeEnum WRAPPER where the
     * payload belonged. That is not a cosmetic divergence: the wrapper is
     * handed on as a struct/class receiver, and the first field load past its
     * 32-byte allocation slot reads the NEXT bump allocation's HeapHeader.
     *
     * That is exactly the riscv64 in-guest build-and-run row's blocker
     * (doc/08_tracking/bug/riscv64_in_guest_interp_resets_on_cross_function_call_2026-09-01.md).
     * The interpreter resolves a CALLEE through
     * `resolve_function_by_name(...) -> HirFunction?` and then
     * `cf_target_hit.unwrap()` (70.backend/backend/interpreter_calls.spl:138,181),
     * so `call_hir_function` received a Some-box instead of the HirFunction.
     * Its by-value COW copy of the 248-byte `fn_` parameter then read offset 32
     * of a 32-byte object and found `0x0000003200000001` -- which, read through
     * this TU's own `HeapHeader {uint32_t type; uint32_t size;}`, is
     * type=1 (HEAP_STRING) size=50: a neighbouring RuntimeString's header. It
     * carries TAG_HEAP in its low bits, so the clone's tag test accepted it and
     * dereferenced `size << 32` as an address -> scause=5 load access fault at
     * stval=0x3200000000. The interpreter row stayed GREEN throughout because
     * it reaches call_hir_function only via the `.values()` + typed-local path
     * (interpreter.spl:190-196), which never wraps an optional.
     *
     * This is NOT a new behaviour invented here. It is a PORT of semantics that
     * already exist twice in this tree, and the same defect was already
     * diagnosed and fixed on the x86_64 freestanding sibling:
     *   - src/runtime/runtime_native.c:12972 (the hosted C definition)
     *   - src/runtime/simple_core/core_values.spl:142 (the canonical pure-Simple one)
     *   - examples/09_embedded/simple_os/arch/common/boot/freestanding_value_registry_impl.h:149,
     *     whose comment describes this identical failure -- "every `.unwrap()`
     *     fell through returning the WRAPPER instead of the payload ... the
     *     first field load off it faults" -- for the L5 VFS blocker
     *     (vfs_l5_fat32core_open_faults_on_new_file_write_2026-08-31.md).
     * That fix landed in the COMMON header and in the x86_64 lane; riscv64
     * carries its own duplicate definition in THIS file, which shadows the
     * sibling for this lane and was never brought along. A tree-wide grep for
     * rt_unwrap_or_trap finds the GOOD sibling and looks green -- the exact
     * duplicate-definition trap this boot directory has been bitten by before.
     *
     * DISCRIMINANT FORMS: both are accepted, deliberately. The hosted C
     * definition accepts `discriminant == 0 || == SPL_HASH_SOME` for Some and
     * `1 || SPL_HASH_NONE` for None, because simple-core constructs canonical
     * Options with ORDINAL discriminants (Some=0, None=1) while native lowering
     * identifies Ok/Err by the stable 32-bit variant-name hashes. Accepting
     * only the hashes would leave this function still returning the wrapper for
     * an ordinal-built Option. Mirrored here rather than narrowed.
     *
     * Identification is by heap header, the same basis rt_enum_id /
     * rt_enum_discriminant / rt_enum_payload in this TU already use, so a
     * non-enum value still returns verbatim exactly as before. */
    if (!IS_HEAP(value)) return value;
    RuntimeEnum *e = (RuntimeEnum *)DECODE_PTR(value);
    if (!e || e->hdr.type != HEAP_ENUM) return value;
    {
        const uint32_t some_hash = 4053299545u, none_hash = 2371748697u;
        const uint32_t ok_hash   = 2405352012u, err_hash  = 4200179024u;
        if (e->enum_id == 1u) {
            if (e->discriminant == 0u || e->discriminant == some_hash) return e->payload;
            if (e->discriminant == 1u || e->discriminant == none_hash) {
                serial_puts("\r\n[TRAP] rt_unwrap_or_trap: .unwrap() called on None\r\n");
                rt_qemu_exit_failure();
                for (;;) { __asm__ volatile("wfi"); }
            }
            return value;
        }
        if ((e->enum_id == 0u || e->enum_id == 2u) && e->discriminant == 0u) return e->payload;
        if ((e->enum_id == 0u || e->enum_id == 2u) && e->discriminant == 1u) {
            serial_puts("\r\n[TRAP] rt_unwrap_or_trap: .unwrap() called on Err\r\n");
            rt_qemu_exit_failure();
            for (;;) { __asm__ volatile("wfi"); }
        }
        if (e->discriminant == ok_hash) return e->payload;
        if (e->discriminant == err_hash) {
            serial_puts("\r\n[TRAP] rt_unwrap_or_trap: .unwrap() called on Err\r\n");
            rt_qemu_exit_failure();
            for (;;) { __asm__ volatile("wfi"); }
        }
    }
    return value;
}

#include "rv64_core_generic_collections.inc.c"
RuntimeValue rt_array_copy(RuntimeValue arr)
{
    RuntimeArray *a = simpleos_array_from_handle(arr);
    if (!a) return NIL_VALUE;
    RuntimeValue out = rt_array_new(ENCODE_INT((int64_t)(a->len ? a->len : 16U)));
    if (out == NIL_VALUE) return NIL_VALUE;
    RuntimeValue *src = runtime_array_items(a);
    for (uint64_t i = 0; i < a->len; i++) out = rt_array_push_handle(out, src[i]);
    return out;
}

#include "rv64_core_dict_env_fs.inc.c"
/* --- time -----------------------------------------------------------------
 * The `time` CSR counts at a rate that only the board knows: 10 MHz on QEMU virt,
 * 4 MHz on a JH7110. It is read once from /cpus timebase-frequency of the device
 * tree. Without it there is no clock, and every time below is 0. */
#include "rv64_timebase.inc.h"

static uint64_t g_rv64_timebase_hz;

/* Called by boot_entry before anything can overwrite the device tree. */
void rv64_clock_start(unsigned long dtb)
{
    g_rv64_timebase_hz = rv64_fdt_timebase_hz((const uint8_t *)dtb);
}

/* Microseconds since the counter started. No RTC and no NTP in this guest, so
 * this is no calendar time; the other boot runtimes answer the same. */
int64_t rt_time_now_unix_micros(void)
{
    uint64_t t;
    __asm__ volatile("rdtime %0" : "=r"(t));
    return (int64_t)rv64_ticks_to_us(t, g_rv64_timebase_hz);
}

int64_t rt_time_now_monotonic_ms(void)
{
    return rt_time_now_unix_micros() / 1000;
}

/* --- string -> float ------------------------------------------------------ */
#include "rv64_core_parse_sync_utf8.inc.c"
int8_t rt_value_as_bool(int64_t value)
{
    return value == (int64_t)TRUE_VALUE ? 1 : 0;
}

#include "rv64_core_traps_session_sort.inc.c"
/* Link contract (riscv64 fs-exec kernel): clang lowers struct zeroing to
 * memset, and the boot C flags carry no -fno-builtin, so the store goes
 * through a volatile pointer to keep this loop from becoming memset(). */
void *memset(void *destination, int value, size_t count)
{
    unsigned char b = (unsigned char)value;
    volatile unsigned char *out = (volatile unsigned char *)destination;
    if (count >= 8U) {
        while (((uintptr_t)out & 7U) != 0U) {
            *out++ = b;
            count--;
        }
        uint64_t pat = (uint64_t)b * 0x0101010101010101ULL;
        while (count >= 32U) {
            volatile uint64_t *wd = (volatile uint64_t *)out;
            wd[0] = pat;
            wd[1] = pat;
            wd[2] = pat;
            wd[3] = pat;
            out += 32;
            count -= 32U;
        }
        while (count >= 8U) {
            *(volatile uint64_t *)out = pat;
            out += 8;
            count -= 8U;
        }
    }
    while (count > 0U) {
        *out++ = b;
        count--;
    }
    return destination;
}

RuntimeValue rt_stdout_write(RuntimeValue data)
{
    simpleos_serial_put_string_value(data);
    return (IS_HEAP(data) && DECODE_PTR(data) && ((HeapHeader *)DECODE_PTR(data))->type == HEAP_STRING) ? ENCODE_INT((int64_t)((RuntimeString *)DECODE_PTR(data))->len) : ENCODE_INT(0);
}

/* Codegen-emitted helpers on ANY receivers (codegen/runtime_sffi.rs): handles
 * are tagged RuntimeValues, indices/counts/payloads raw int64, int8 returns
 * raw 0/1. Array elements stay tagged slots (no byte-packed arrays here). */
#include "rv64_codegen_calls.inc.h"

static RuntimeString *simpleos_as_string(RuntimeValue v)
{
    if (!IS_HEAP(v)) return 0;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(v);
    return (s && s->hdr.type == HEAP_STRING) ? s : 0;
}

int64_t rt_any_to_int(int64_t value)
{
    if (simpleos_as_string(value)) return (int64_t)rt_string_to_int(value);
    if (((uintptr_t)value & TAG_MASK) == TAG_FLOAT) return (int64_t)rt_value_as_float(value);
    if (IS_HEAP(value) && DECODE_PTR(value) && ((HeapHeader *)DECODE_PTR(value))->type == HEAP_FLOAT) return (int64_t)rt_value_as_float(value);
    return (int64_t)rt_value_unbox_int(value);
}

int64_t rt_array_get_text(int64_t a, int64_t idx) { return (int64_t)rt_array_get(a, idx); }

int8_t rt_array_set_text(int64_t a, int64_t idx, int64_t val) { return rt_array_set(a, idx, val) ? 1 : 0; }

int64_t rt_array_new_with_cap_u64(int64_t cap) { return (int64_t)rt_array_new_with_cap(cap); }

int64_t rt_array_is_byte_packed(int64_t a) { (void)a; return 0; }

int8_t rt_array_set_len_known(int64_t array, int64_t len)
{
    RuntimeArray *a = simpleos_as_array(array);
    if (!a || len < 0 || (uint64_t)len > a->cap) return 0;
    a->len = len;
    return 1;
}

int8_t rt_typed_words_u32_set(int64_t a, int64_t idx, int64_t value)
{
    return rt_array_set(a, idx, ENCODE_INT((int64_t)((uint64_t)value & 0xffffffffULL))) ? 1 : 0;
}

int64_t rt_typed_bytes_u8_data_at(int64_t data_ptr, int64_t index)
{
    /* Bit 0 is the MIR preheader layout tag (hosted runtime_native.c):
     * set = 8-byte tagged slots, clear = byte-packed. */
    uintptr_t base = (uintptr_t)data_ptr & ~(uintptr_t)1;
    if (!base || index < 0) return 0;
    if (data_ptr & 1) return (int64_t)(simpleos_raw_or_encoded_int(((RuntimeValue *)base)[index]) & 0xffu);
    return (int64_t)((const uint8_t *)base)[index];
}

int64_t rt_string_from_byte_array(int64_t array_value) { return (int64_t)rt_bytes_to_text(array_value); }

int64_t rt_slice_text_bytes(int64_t value, int64_t start, int64_t end, int64_t step)
{
    return (int64_t)rt_slice(value, start, end, step);
}

int64_t rt_text_find(int64_t value, int64_t needle, int64_t start)
{
    RuntimeString *h = simpleos_as_string(value), *n = simpleos_as_string(needle);
    if (!h || !n) return -1;
    if (start < 0) start = 0;
    if (n->len == 0) return (uint64_t)start <= h->len ? start : (int64_t)h->len;
    if ((uint64_t)start >= h->len || n->len > h->len) return -1;
    for (uint64_t i = (uint64_t)start; i + n->len <= h->len; i++) {
        uint64_t j = 0;
        while (j < n->len && h->data[i + j] == n->data[j]) j++;
        if (j == n->len) return (int64_t)i;
    }
    return -1;
}

int64_t rt_text_is_ascii(int64_t value)
{
    RuntimeString *s = simpleos_as_string(value);
    if (!s) return 0;
    for (uint64_t i = 0; i < s->len; i++) if ((unsigned char)s->data[i] >= 0x80) return 0;
    return 1;
}

/* Return the value through a barrier the optimiser cannot see through.
 * std.common.crypto.constant_time decides on this value, so a stub that
 * returned 0 would make every comparison of secrets succeed. */
long long rt_black_box(long long value)
{
    __asm__ volatile("" : "+r"(value) : : "memory");
    return value;
}

/* --- network stack runtime symbols (object/bool/enum/virtq/dma) ----------- */

int64_t rt_object_unscoped(RuntimeValue value)
{
    return IS_HEAP(value) ? 1 : 0;
}

int64_t rt_object_release_ok(int64_t token)
{
    return token == 1 ? 1 : 0;
}

RuntimeValue rt_value_bool(RuntimeValue value)
{
    return value ? TRUE_VALUE : FALSE_VALUE;
}

/* Bump heap cannot free enum boxes; fail closed (0 = not freed), matching the
 * hosted runtime contract for non-freeable values. */
int64_t rt_enum_release_fresh(RuntimeValue value)
{
    (void)value;
    return 0;
}

static void rv64_write_le16_volatile(volatile uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xffU);
    p[1] = (uint8_t)((v >> 8) & 0xffU);
}

static void rv64_write_le32_volatile(volatile uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xffU);
    p[1] = (uint8_t)((v >> 8) & 0xffU);
    p[2] = (uint8_t)((v >> 16) & 0xffU);
    p[3] = (uint8_t)((v >> 24) & 0xffU);
}

RuntimeValue rt_virtq_desc_write(RuntimeValue base, RuntimeValue index,
                                 RuntimeValue addr_lo, RuntimeValue addr_hi,
                                 RuntimeValue len, RuntimeValue flags,
                                 RuntimeValue next)
{
    uint64_t b = (uint64_t)base;
    uint64_t idx = (uint64_t)index;
    if (b == 0 || idx > (UINT64_MAX - b) / 16ULL) return 0;
    volatile uint8_t *desc = (volatile uint8_t *)(uintptr_t)(b + (idx * 16ULL));
    rv64_write_le32_volatile(desc + 0, (uint32_t)(uint64_t)addr_lo);
    rv64_write_le32_volatile(desc + 4, (uint32_t)(uint64_t)addr_hi);
    rv64_write_le32_volatile(desc + 8, (uint32_t)(uint64_t)len);
    rv64_write_le16_volatile(desc + 12, (uint16_t)(uint64_t)flags);
    rv64_write_le16_volatile(desc + 14, (uint16_t)(uint64_t)next);
    return 0;
}

/* Copy a contiguous DMA byte buffer into a RuntimeArray whose elements are
 * 8-byte tagged integer slots (matching riscv64's non-byte-packed array ABI). */
RuntimeValue rt_dma_bytes_to_array(RuntimeValue addr, RuntimeValue len_val)
{
    uint64_t len = (uint64_t)len_val;
    if (addr == 0 || len == 0 || len > 0x100000ULL) return rt_array_new(ENCODE_INT(0));
    RuntimeValue arr = rt_array_new(ENCODE_INT((int64_t)len));
    if (arr == NIL_VALUE) return NIL_VALUE;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!a || a->hdr.type != HEAP_ARRAY || a->cap < len) return NIL_VALUE;
    const uint8_t *src = (const uint8_t *)(uintptr_t)(uint64_t)addr;
    RuntimeValue *items = runtime_array_items(a);
    for (uint64_t i = 0; i < len; i++) {
        items[i] = ENCODE_INT((int64_t)src[i]);
    }
    a->len = len;
    return arr;
}
