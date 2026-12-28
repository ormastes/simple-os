#define TEXT_JOIN_PART(array, i) runtime_array_items(array)[i]
#define TEXT_JOIN_ALLOC(size) rv_alloc(size)
#include "../../common/boot/baremetal_text_join.h"
RuntimeValue rt_string_join(RuntimeValue array_value, RuntimeValue separator)
{
    return text_join(array_value, separator);
}

/* `for x in <text>` must bind one 1-char text per CODEPOINT, not per byte.
 * The hosted rt_for_iterable routes text through rt_string_chars for exactly
 * that reason (a byte walk ran 6 times over a 5-character "café," and bound
 * garbage); rt_string_chars above already does the UTF-8 walk, so this is the
 * same fix in the same shape. Dicts do not exist in this runtime, so the
 * hosted dict-entries branch has no counterpart here. */
RuntimeValue rt_for_iterable(RuntimeValue collection)
{
    if (IS_HEAP(collection)) {
        HeapHeader *h = (HeapHeader *)DECODE_PTR(collection);
        if (h && h->type == HEAP_STRING) return rt_string_chars(collection);
    }
    return collection;
}

/* rt_value_int MUST tag. The comment that used to sit here claimed "this
 * runtime has no separate boxed-integer representation" and returned `value`
 * verbatim. That premise was false, and the identity body was the root cause of
 * `for x in <array>` binding a good element on iteration 1 and nil on every
 * later iteration in freestanding riscv64
 * (doc/08_tracking/bug/freestanding_riscv64_for_in_array_yields_nil_after_first_element_2026-08-31.md).
 *
 * The link this file participates in also contains baremetal_stubs.c, whose
 * rt_index_get opens with `if (!IS_INT(index)) return NIL_VALUE;` — i.e. it
 * REQUIRES a TAG_INT-encoded index, using the very TAG_MASK/TAG_INT/DECODE_INT
 * macros this file defines at lines 22-32 and then declined to use here. MIR
 * lowering of a counted `for` emits BoxInt on the induction variable, cranelift
 * lowers BoxInt to `call rt_value_int`, and the identity body handed
 * rt_index_get a RAW index:
 *
 *   raw 0 -> 0 & 7 == 0 -> IS_INT true  -> DECODE_INT(0) == 0 -> element 0, CORRECT
 *   raw 1..6            -> IS_INT false -> NIL_VALUE
 *
 * which is exactly the observed "correct once, nil thereafter" signature.
 *
 * Tagging here matches the hosted runtime contract, under which rt_index_get
 * takes a TAGGED index and rt_array_get takes a RAW one (runtime_native.c
 * calls `rt_array_get(arr, i)` with a bare loop counter). rt_index_get already
 * bridges the two by DECODE_INT-ing before it delegates. The unbox side needs
 * no change: rt_value_unbox_int below routes through
 * simpleos_raw_or_encoded_int, which accepts either form. */
RuntimeValue rt_value_int(RuntimeValue value)
{
    return ENCODE_INT(value);
}

/* The TAGGED-BOOL arm is load-bearing and was missing until 2026-09-01.
 *
 * simpleos_raw_or_encoded_int is `IS_INT(v) ? DECODE_INT(v) : v` -- it decodes
 * TAG_INT and passes EVERYTHING ELSE through verbatim. A Simple bool is not
 * TAG_INT: codegen encodes `true` as 11 and `false` as 19, both TAG_SPECIAL.
 * So an unboxed `false` came back as 19, and every consumer that tests the
 * result for non-zero read it as TRUE -- 19 is non-zero, and so is 11, so BOTH
 * bools answered true.
 *
 * That is the whole of the riscv64 row-2 hang. `parse_statement` destructures
 * `try_parse_bare_ident_string_call()`'s `return (false, 0)` early exit through
 * rt_tuple_get -> rt_value_unbox_int -> `bnez`; the flag read `true`, so
 * parse_expr() was never called, no token was consumed, and parse_block()'s
 * `while true:` spun allocating until the bump arena was gone.
 *
 * The contract this restores is not invented here. It is what the canonical
 * hosted runtime does (src/compiler_rust/runtime/src/value/sffi/value_ops.rs:80-87,
 * SPECIAL_TRUE -> 1, SPECIAL_FALSE -> 0), what the codegen comments already
 * describe as the decision table ("tagged true/false -> 1/0",
 * codegen/instr/mod.rs:1598), and what the SIBLING freestanding implementation
 * in arch/common/boot/freestanding_value_registry_impl.h:112-119 already
 * implements. This definition was simply an incomplete port of the same name.
 *
 * The literals 11 and 19 are spelled out rather than using the
 * TAGGED_BOOL_TRUE/FALSE macros in arch/common/baremetal_runtime.h: this file
 * is #included into a TU that does not see that header (it was tried, and the
 * build failed with "use of undeclared identifier 'TAGGED_BOOL_TRUE'"), and the
 * sibling implementation in freestanding_value_registry_impl.h:112 spells them
 * out the same way.
 *
 * Do NOT push the bool arm down into simpleos_raw_or_encoded_int: its other
 * callers pass sizes, capacities and lengths, where a raw 11 or 19 is a
 * legitimate count and must NOT be rewritten to 1 or 0. */
RuntimeValue rt_value_unbox_int(RuntimeValue value)
{
    if (value == 11) return 1;  /* tagged true  */
    if (value == 19) return 0;  /* tagged false */
    return (RuntimeValue)(int64_t)simpleos_raw_or_encoded_int(value);
}

/* Second tranche of hosted-ABI ports, added for the test-runner component row
 * (app.test_runner.nogc_sync_mut.test_executor_parsing.parse_test_output).
 * Same status as the tranche above: ports of names already declared in
 * src/runtime/runtime.h and already implemented for hosted targets, NOT new
 * rt_* symbols. Signatures are taken from that header verbatim. */

/* Byte (not codepoint) access, matching the hosted rt_string_byte_at. This is
 * deliberately the BYTE form even though rt_string_char_code_at above is the
 * codepoint form — they are different entry points with different contracts,
 * and parse_test_output's scanners want bytes. */
RuntimeValue rt_string_byte_at(RuntimeValue str, RuntimeValue index)
{
    if (!IS_HEAP(str)) return 0;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
    int64_t i = (int64_t)index;
    if (!s || s->hdr.type != HEAP_STRING || i < 0 || (uint32_t)i >= s->len) return 0;
    return (RuntimeValue)(int64_t)(uint8_t)s->data[i];
}

/* Substring containment for text; element containment for an array. The hosted
 * rt_contains is polymorphic over both, so this is too. */
/* Forward declaration: rt_contains's dict arm delegates here, but the dict
 * section (and the RuntimeDict type) is defined later in this TU. Signature
 * matches src/runtime/runtime.h:746 and the definition below. */
int8_t rt_dict_contains(int64_t dict, int64_t key);

RuntimeValue rt_contains(RuntimeValue collection, RuntimeValue value)
{
    if (!IS_HEAP(collection)) return 0;
    HeapHeader *h = (HeapHeader *)DECODE_PTR(collection);
    if (!h) return 0;

    if (h->type == HEAP_STRING) {
        RuntimeString *s = (RuntimeString *)h;
        if (!IS_HEAP(value)) return 0;
        RuntimeString *needle = (RuntimeString *)DECODE_PTR(value);
        if (!needle || needle->hdr.type != HEAP_STRING) return 0;
        if (needle->len == 0) return 1;
        if (needle->len > s->len) return 0;
        for (uint32_t i = 0; i + needle->len <= s->len; i++) {
            uint32_t j = 0;
            while (j < needle->len && s->data[i + j] == needle->data[j]) j++;
            if (j == needle->len) return 1;
        }
        return 0;
    }

    if (h->type == HEAP_ARRAY) {
        RuntimeArray *a = (RuntimeArray *)h;
        RuntimeValue *items = runtime_array_items(a);
        for (uint64_t i = 0; i < a->len; i++) {
            if (items[i] == value) return 1;
            if (rt_string_eq(items[i], value)) return 1;
        }
        return 0;
    }

    /* DICT arm -- hosted parity, and the SAME defect family as the tag-11 gap
     * in the inline `.len()` path and the dict arm added to rt_len above.
     * `.has` / `.contains` / `.contains_key` on a Dict lower to rt_contains,
     * NOT to rt_dict_contains (codegen/llvm/emitter.rs:324 and
     * codegen/instr/closures_structs.rs:117 map all of them to "rt_contains"),
     * and the hosted rt_contains answers dicts via rt_core_dict_has
     * (runtime_native.c). This port handled only HEAP_STRING and HEAP_ARRAY
     * and fell through to `return 0`, so EVERY `dict.has(k)` answered FALSE
     * in-guest on a dict that provably held the key.
     *
     * MEASURED 2026-09-01, in-guest under real OpenSBI v1.4 fw_payload, nonce
     * 8d03ec284ec3be32, from the build-and-run row's own run half:
     *
     *     FAIL run error: function 'add' not found
     *       [PROBE hit=N hasidx=Y dictlen=2 vals=2]
     *
     * i.e. the interpreter's name index held BOTH functions (dictlen=2, built
     * from the same 2 module functions, vals=2), and `.has("add")` still said
     * no. resolve_function_by_name then fail-closed on has_fn_index and never
     * ran the linear scan that would have found it.
     *
     * Key rule is delegated to rt_dict_contains (defined at the dict section
     * below) so the two cannot drift. It is CALLED, not spelled inline: the
     * RuntimeDict type is not declared until line ~2101, well after this
     * function, so an inline `RuntimeDict *d = ...` here is an undeclared-type
     * error that fails this whole TU and cascades into the link. (Measured --
     * that is exactly what the first attempt at this fix did.) A file-scope
     * forward declaration is placed immediately above rt_contains; its
     * signature matches src/runtime/runtime.h:746 and the definition below. */
    if (h->type == HEAP_DICT) {
        return rt_dict_contains((int64_t)collection, (int64_t)value) ? 1 : 0;
    }
    return 0;
}

/* Split on a delimiter, returning an array of strings. An empty delimiter
 * returns the whole input as a single element rather than exploding into
 * characters — that is the hosted behaviour and callers rely on it. Each piece
 * is ONE allocation (rt_string_new over the byte range), never a per-character
 * concat: the freestanding bump heap never frees, so the concat form is what
 * exhausted it in the rt_slice incident recorded above. */
RuntimeValue rt_string_split(RuntimeValue value, RuntimeValue delimiter)
{
    RuntimeValue out = rt_array_new(ENCODE_INT(16));
    if (!IS_HEAP(value)) return out;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(value);
    if (!s || s->hdr.type != HEAP_STRING) return out;

    RuntimeString *d = IS_HEAP(delimiter) ? (RuntimeString *)DECODE_PTR(delimiter) : (RuntimeString *)0;
    if (d && d->hdr.type != HEAP_STRING) d = 0;
    if (!d || d->len == 0) {
        return rt_array_push_handle(out, value);
    }

    uint32_t start = 0;
    for (uint32_t i = 0; i + d->len <= s->len;) {
        uint32_t j = 0;
        while (j < d->len && s->data[i + j] == d->data[j]) j++;
        if (j == d->len) {
            out = rt_array_push_handle(
                out, rt_string_new((RuntimeValue)(uintptr_t)(s->data + start), (RuntimeValue)(i - start)));
            i += d->len;
            start = i;
        } else {
            i++;
        }
    }
    out = rt_array_push_handle(
        out, rt_string_new((RuntimeValue)(uintptr_t)(s->data + start), (RuntimeValue)(s->len - start)));
    return out;
}

/* Third tranche of hosted-ABI ports, added for the dev-tool component row
 * (compiler.tools.lint._LintMain.os_freestanding_lints). Same status as the
 * two tranches above: ports, not new rt_* symbols.
 */

/* Index of the first occurrence, or -1. Polymorphic over text (substring
 * search, byte offsets) and array (element search), mirroring rt_contains
 * above and the hosted rt_find. -1 for "absent" is load-bearing: callers
 * branch on `< 0`, so returning 0 would read as "found at the start". */
RuntimeValue rt_find(RuntimeValue collection, RuntimeValue value)
{
    if (!IS_HEAP(collection)) return (RuntimeValue)(int64_t)-1;
    HeapHeader *h = (HeapHeader *)DECODE_PTR(collection);
    if (!h) return (RuntimeValue)(int64_t)-1;

    if (h->type == HEAP_STRING) {
        RuntimeString *s = (RuntimeString *)h;
        if (!IS_HEAP(value)) return (RuntimeValue)(int64_t)-1;
        RuntimeString *needle = (RuntimeString *)DECODE_PTR(value);
        if (!needle || needle->hdr.type != HEAP_STRING) return (RuntimeValue)(int64_t)-1;
        if (needle->len == 0) return 0;
        if (needle->len > s->len) return (RuntimeValue)(int64_t)-1;
        for (uint32_t i = 0; i + needle->len <= s->len; i++) {
            uint32_t j = 0;
            while (j < needle->len && s->data[i + j] == needle->data[j]) j++;
            if (j == needle->len) return (RuntimeValue)(int64_t)i;
        }
        return (RuntimeValue)(int64_t)-1;
    }

    if (h->type == HEAP_ARRAY) {
        RuntimeArray *a = (RuntimeArray *)h;
        RuntimeValue *items = runtime_array_items(a);
        for (uint64_t i = 0; i < a->len; i++) {
            if (items[i] == value) return (RuntimeValue)(int64_t)i;
            if (rt_string_eq(items[i], value)) return (RuntimeValue)(int64_t)i;
        }
    }
    return (RuntimeValue)(int64_t)-1;
}

/* Fourth tranche of hosted-ABI ports: the STRING BUILDER.
 *
 * Found by probe, not by reading codegen: `acc = acc + x` inside a loop does
 * not lower to repeated rt_string_concat — codegen rewrites it into a builder
 * (rt_string_builder_new / _push / _finish, with rt_string_data + rt_string_len
 * to read the appended piece). The freestanding riscv64 runtime had none of
 * these, so a product module that accumulates a string in a loop fails to link
 * here. Ports of names already declared in src/runtime/runtime.h, not new rt_*
 * symbols.
 *
 * Because the bump heap never frees, growth DOUBLES rather than reallocating
 * per push — per-append reallocation is exactly the pattern that exhausted the
 * heap in the rt_slice incident recorded above.
 */

typedef struct {
    HeapHeader hdr;
    uint32_t len;
    uint32_t cap;
    char *data;
} RuntimeStringBuilder;

RuntimeValue rt_string_builder_new(void)
{
    RuntimeStringBuilder *b = (RuntimeStringBuilder *)rv_alloc(sizeof(RuntimeStringBuilder));
    if (!b) return NIL_VALUE;
    /* Tagged as a DISTINCT heap type so a builder handle can never be read as a
     * RuntimeString by rt_string_len / rt_string_data above. */
    b->hdr.type = HEAP_STRING_BUILDER;
    b->hdr.size = (uint32_t)sizeof(RuntimeStringBuilder);
    b->len = 0;
    b->cap = 64;
    b->data = (char *)rv_alloc(b->cap);
    if (!b->data) return NIL_VALUE;
    b->data[0] = 0;
    return ENCODE_PTR(b);
}

RuntimeValue rt_string_builder_len(RuntimeValue builder)
{
    if (!IS_HEAP(builder)) return 0;
    RuntimeStringBuilder *b = (RuntimeStringBuilder *)DECODE_PTR(builder);
    if (!b || b->hdr.type != HEAP_STRING_BUILDER) return 0;
    return (RuntimeValue)(int64_t)b->len;
}

/* Signature MUST match the hosted contract: runtime.h:405 declares
 *   int64_t rt_string_builder_push(int64_t handle, int64_t string);
 * — TWO arguments, and the second is a tagged string HANDLE, not a raw char*
 * with a separate length. This port previously took (builder, data, len) and
 * cast argument 2 straight to `const char *`, so codegen's 2-argument call
 * made it copy bytes out of the string object's HEADER and take a garbage
 * length from an uninitialised register. That is why an in-guest
 * `acc = acc + "x"` loop produced NUL bytes instead of text (probe step 9a)
 * and then hung (step 9b), and it is the defect behind the caret row's empty
 * `extract_json_string` result and the test-runner row's wrong counts. */
RuntimeValue rt_string_builder_push(RuntimeValue builder, RuntimeValue string)
{
    if (!IS_HEAP(builder)) return builder;
    RuntimeStringBuilder *b = (RuntimeStringBuilder *)DECODE_PTR(builder);
    if (!b || b->hdr.type != HEAP_STRING_BUILDER) return builder;

    RuntimeString *s = IS_HEAP(string) ? (RuntimeString *)DECODE_PTR(string) : (RuntimeString *)0;
    if (!s || s->hdr.type != HEAP_STRING) return builder;
    uint32_t add = (uint32_t)s->len;
    const char *src = s->data;
    if (add == 0) return builder;

    if (b->len + add + 1U > b->cap) {
        uint32_t want = b->cap ? b->cap : 64U;
        while (want < b->len + add + 1U) want *= 2U;
        char *grown = (char *)rv_alloc(want);
        if (!grown) return builder;
        for (uint32_t i = 0; i < b->len; i++) grown[i] = b->data[i];
        b->data = grown;
        b->cap = want;
    }
    for (uint32_t i = 0; i < add; i++) b->data[b->len + i] = src[i];
    b->len += add;
    b->data[b->len] = 0;
    return builder;
}

RuntimeValue rt_string_builder_finish(RuntimeValue builder)
{
    if (!IS_HEAP(builder)) return rt_string_new((RuntimeValue)(uintptr_t)"", 0);
    RuntimeStringBuilder *b = (RuntimeStringBuilder *)DECODE_PTR(builder);
    if (!b || b->hdr.type != HEAP_STRING_BUILDER) {
        return rt_string_new((RuntimeValue)(uintptr_t)"", 0);
    }
    return rt_string_new((RuntimeValue)(uintptr_t)b->data, (RuntimeValue)(int64_t)b->len);
}

RuntimeValue rt_string_builder_free(RuntimeValue builder)
{
    /* The bump heap never frees; this exists so the symbol resolves. */
    (void)builder;
    return NIL_VALUE;
}

/* ---------------------------------------------------------------------------
 * Closures.
 *
 * PORT, not a new symbol: rt_closure_new / rt_closure_set_capture /
 * rt_closure_get_capture / rt_closure_func_ptr are all declared in
 * src/runtime/runtime.h (lines 664-667) and defined for the hosted target in
 * src/runtime/runtime_native.c (rt_closure_new at :8042). What follows is the
 * same contract re-expressed against this file's bump heap and tagged-value
 * encoding, so a freestanding image can carry a closure-valued struct field.
 *
 * The MCP dispatcher needs exactly this: DispatchEntry.handler is a closure,
 * so without these four symbols the component kernel does not LINK. Stubbing
 * them would produce a dispatcher that silently handles nothing, which is why
 * they are implemented rather than stubbed.
 *
 * Differences from the hosted definition, and why each is correct here:
 *   * calloc -> rv_alloc plus an explicit fill. rv_alloc does NOT zero, and
 *     zeroing would be wrong anyway: NIL_VALUE is TAG_SPECIAL (0x3), not 0, so
 *     the captures are filled with NIL_VALUE explicitly rather than relying on
 *     allocator behaviour.
 *   * rt_core_register_closure is dropped. That call exists hosted so the GC
 *     can trace closures; this runtime has no collector and never frees, so
 *     every closure is already immortal — the property registration buys.
 *   * func_ptr is stored raw (not tagged). Codegen passes and expects a raw
 *     code address on both lanes; tagging it here would corrupt the
 *     indirect call.
 * ------------------------------------------------------------------------- */

typedef struct {
    HeapHeader   hdr;
    uint64_t     func_ptr;
    uint64_t     capture_count;
    RuntimeValue captures[];
} RuntimeClosure;

/* Reject a handle that is not a closure rather than reading a foreign field. */
static RuntimeClosure *as_closure(RuntimeValue value)
{
    if (!IS_HEAP(value)) return 0;
    RuntimeClosure *c = (RuntimeClosure *)DECODE_PTR(value);
    if (!c || c->hdr.type != HEAP_CLOSURE) return 0;
    return c;
}

/* PARAMETER WIDTHS ARE NOT FREE CHOICES — they are the codegen ABI, declared in
 * src/compiler_rust/compiler/src/codegen/runtime_sffi.rs:678-681:
 *   rt_closure_new         (I64, I32)      -> I64
 *   rt_closure_set_capture (I64, I32, I64) -> I8
 *   rt_closure_get_capture (I64, I32)      -> I64
 *   rt_closure_func_ptr    (I64)           -> I64
 * and matched by the Rust runtime (value/objects.rs:177,198,213,227), whose
 * index/count parameters are `u32`. Declaring these as 64-bit RuntimeValue —
 * as this port first did — leaves the upper half of the register undefined, so
 * the count/index read as garbage, the capture lookup falls out of range, and
 * the indirect call goes through a NULL func_ptr. That is a trap, and it is
 * exactly what the mcp row did in-guest. */
RuntimeValue rt_closure_new(RuntimeValue func_ptr, uint32_t capture_count)
{
    int64_t count = (int64_t)capture_count;
    if (!func_ptr || count < 0) return NIL_VALUE;
    /* Bounded like every other allocation in this file: the arena is 1 MiB. */
    if (count > 4096) return NIL_VALUE;
    RuntimeClosure *c = (RuntimeClosure *)rv_alloc(
        sizeof(RuntimeClosure) + (size_t)count * sizeof(RuntimeValue));
    if (!c) return NIL_VALUE;
    c->hdr.type = HEAP_CLOSURE;
    c->hdr.size = (uint32_t)(sizeof(RuntimeClosure) + (size_t)count * sizeof(RuntimeValue));
    c->func_ptr = (uint64_t)(uintptr_t)func_ptr;
    c->capture_count = (uint64_t)count;
    for (int64_t i = 0; i < count; i++) c->captures[i] = NIL_VALUE;
    return ENCODE_PTR(c);
}

/* Returns I8 per the codegen spec, not a tagged RuntimeValue. */
int8_t rt_closure_set_capture(RuntimeValue closure, uint32_t index, RuntimeValue value)
{
    RuntimeClosure *c = as_closure(closure);
    if (!c || (uint64_t)index >= c->capture_count) return 0;
    c->captures[index] = value;
    return 1;
}

RuntimeValue rt_closure_get_capture(RuntimeValue closure, uint32_t index)
{
    RuntimeClosure *c = as_closure(closure);
    if (!c || (uint64_t)index >= c->capture_count) return NIL_VALUE;
    return c->captures[index];
}

RuntimeValue rt_closure_func_ptr(RuntimeValue closure)
{
    RuntimeClosure *c = as_closure(closure);
    return c ? (RuntimeValue)(uintptr_t)c->func_ptr : 0;
}

/* The compiler tells here what the entry of a closure does with boxed f64
 * values, so that a caller may free them early. Nothing is freed in this runtime,
 * so nothing is kept: 0 is "nothing known" (runtime_native.c). */
int64_t rt_closure_set_boundary_facts(RuntimeValue closure, int64_t facts)
{
    (void)closure; (void)facts;
    return 0;
}

/* ---------------------------------------------------------------------------
 * Four more PORTS of hosted names, needed by the MCP dispatch closure:
 *   rt_array_concat  (runtime.h:505, runtime_native.c:7218)
 *   rt_native_cmp    (runtime.h:677, runtime_native.c:3798)
 *   rt_bytes_to_text (runtime.c:3633 / runtime_native.c:6946 — defined hosted
 *                     but NOT declared in runtime.h; still a port of an
 *                     existing hosted name, not a new symbol)
 *
 * The hosted array carries FLAG_BYTES / FLAG_U64_PACKED and switches element
 * width on them. This runtime's RuntimeArray has no flags — every element is a
 * RuntimeValue slot — so the ports are the same CONTRACT expressed in the one
 * representation this file has, rather than a transcription of code whose
 * branches cannot exist here.
 * ------------------------------------------------------------------------- */

RuntimeValue rt_bytes_to_text(RuntimeValue bytes_value)
{
    RuntimeArray *a = IS_HEAP(bytes_value) ? (RuntimeArray *)DECODE_PTR(bytes_value) : (RuntimeArray *)0;
    if (a && a->hdr.type != HEAP_ARRAY) a = 0;
    if (!a || a->len == 0) {
        return rt_string_new((RuntimeValue)(uintptr_t)"", 0);
    }
    /* Same 4096 bound every other allocating string entry in this file uses. */
    if (a->len > 4096U) return rt_string_new((RuntimeValue)(uintptr_t)"", 0);
    RuntimeString *out = (RuntimeString *)rv_alloc(sizeof(RuntimeString) + (size_t)a->len + 1U);
    if (!out) return NIL_VALUE;
    out->hdr.type = HEAP_STRING;
    out->hdr.size = (uint32_t)(sizeof(RuntimeString) + (size_t)a->len + 1U);
    out->len = a->len;
    RuntimeValue *items = runtime_array_items(a);
    /* Tolerate both slot forms: raw bytes, and the tagged ints that rt_string_bytes
     * and arrays built in Simple hold. */
    for (uint64_t i = 0; i < a->len; i++) {
        out->data[i] = (char)(uint8_t)(simpleos_raw_or_encoded_int(items[i]) & 0xFFU);
    }
    out->data[a->len] = 0;
    return ENCODE_PTR(out);
}

