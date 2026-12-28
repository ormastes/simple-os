/* --- generic collection operations ---------------------------------------
 * Receivers are TAGGED handles, exactly as rt_len / rt_contains above take
 * them. Indices returned to Simple are RAW, matching rt_array_len. */

static RuntimeArray *simpleos_array_from_handle(RuntimeValue v)
{
    if (!IS_HEAP(v)) return 0;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(v);
    if (!a || a->hdr.type != HEAP_ARRAY) return 0;
    return a;
}

RuntimeValue rt_push(RuntimeValue receiver, RuntimeValue value)
{
    return rt_array_push_handle(receiver, value);
}

RuntimeValue rt_pop(RuntimeValue receiver)
{
    RuntimeArray *a = simpleos_array_from_handle(receiver);
    if (a) return rt_array_pop(receiver);
    if (IS_HEAP(receiver)) {
        RuntimeString *s = (RuntimeString *)DECODE_PTR(receiver);
        if (s && s->hdr.type == HEAP_STRING) {
            if (s->len == 0) return rt_string_new(0, 0);
            return rt_string_new((RuntimeValue)(uintptr_t)(s->data + s->len - 1), 1);
        }
    }
    return NIL_VALUE;
}

RuntimeValue rt_clear(RuntimeValue receiver)
{
    RuntimeArray *a = simpleos_array_from_handle(receiver);
    if (a) {
        RuntimeValue *items = runtime_array_items(a);
        for (uint64_t i = 0; i < a->len; i++) items[i] = NIL_VALUE;
        a->len = 0;
        return receiver;
    }
    if (IS_HEAP(receiver)) {
        RuntimeString *s = (RuntimeString *)DECODE_PTR(receiver);
        if (s && s->hdr.type == HEAP_STRING) return rt_string_new(0, 0);
    }
    return receiver;
}

RuntimeValue rt_index_of(RuntimeValue receiver, RuntimeValue needle)
{
    RuntimeArray *a = simpleos_array_from_handle(receiver);
    if (a) {
        RuntimeValue *items = runtime_array_items(a);
        for (uint64_t i = 0; i < a->len; i++) {
            if (items[i] == needle) return (RuntimeValue)(int64_t)i;
            if (rt_string_eq(items[i], needle)) return (RuntimeValue)(int64_t)i;
        }
        return (RuntimeValue)(int64_t)-1;
    }
    if (IS_HEAP(receiver) && IS_HEAP(needle)) {
        RuntimeString *s = (RuntimeString *)DECODE_PTR(receiver);
        RuntimeString *n = (RuntimeString *)DECODE_PTR(needle);
        if (s && n && s->hdr.type == HEAP_STRING && n->hdr.type == HEAP_STRING) {
            if (n->len == 0) return 0;
            if (n->len <= s->len) {
                for (uint64_t i = 0; i + n->len <= s->len; i++) {
                    uint64_t j = 0;
                    while (j < n->len && s->data[i + j] == n->data[j]) j++;
                    if (j == n->len) return (RuntimeValue)(int64_t)i;
                }
            }
        }
    }
    /* Fails CLOSED: -1, never a plausible 0. */
    return (RuntimeValue)(int64_t)-1;
}

/* rt_string_rfind(value, needle) -- the riscv64 freestanding definition of an
 * EXISTING runtime symbol (src/runtime/runtime.h:684), not a new one. The
 * interpreter row's link fails with
 * `ld.lld: error: undefined symbol: rt_string_rfind`, referenced from
 * compiler__hir__hir_lowering___Items__module_lowering__hir_module_package_name.
 *
 * Semantics copied from the hosted rt_string_rfind in src/runtime/runtime_native.c:
 * last index at which `needle` occurs, -1 when absent or either side is not a
 * string, and `s->len` for an EMPTY needle (not 0 — the hosted runtime returns
 * the end position, and a package-name split that got 0 here would silently
 * take the whole string).
 *
 * Return is a RAW int64, matching rt_index_of directly above and this
 * runtime's rt_len — NOT ENCODE_INT. Getting that backwards is the
 * rt_string_bytes tagging defect over again. */
RuntimeValue rt_string_rfind(RuntimeValue value, RuntimeValue needle)
{
    if (!IS_HEAP(value) || !IS_HEAP(needle)) return (RuntimeValue)(int64_t)-1;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(value);
    RuntimeString *n = (RuntimeString *)DECODE_PTR(needle);
    if (!s || !n || s->hdr.type != HEAP_STRING || n->hdr.type != HEAP_STRING) {
        return (RuntimeValue)(int64_t)-1;
    }
    if (n->len == 0) return (RuntimeValue)(int64_t)s->len;
    if (n->len > s->len) return (RuntimeValue)(int64_t)-1;
    for (uint64_t i = (uint64_t)(s->len - n->len) + 1U; i-- > 0;) {
        uint64_t j = 0;
        while (j < n->len && s->data[i + j] == n->data[j]) j++;
        if (j == n->len) return (RuntimeValue)(int64_t)i;
    }
    return (RuntimeValue)(int64_t)-1;
}

RuntimeValue rt_sort(RuntimeValue receiver)
{
    RuntimeArray *a = simpleos_array_from_handle(receiver);
    if (!a || a->len < 2) return receiver;
    RuntimeValue *items = runtime_array_items(a);
    for (uint64_t i = 1; i < a->len; i++) {
        RuntimeValue key = items[i];
        int64_t j = (int64_t)i - 1;
        while (j >= 0 && (int64_t)rt_native_cmp(items[j], key) > 0) {
            items[j + 1] = items[j];
            j--;
        }
        items[j + 1] = key;
    }
    return receiver;
}

RuntimeValue rt_collection_remove(RuntimeValue receiver, RuntimeValue key)
{
    RuntimeArray *a = simpleos_array_from_handle(receiver);
    if (!a) return NIL_VALUE;
    int64_t index = (int64_t)simpleos_raw_or_encoded_int(key);
    if (index < 0 || (uint64_t)index >= a->len) return NIL_VALUE;
    RuntimeValue *items = runtime_array_items(a);
    RuntimeValue removed = items[index];
    for (uint64_t i = (uint64_t)index; i + 1U < a->len; i++) items[i] = items[i + 1U];
    a->len--;
    items[a->len] = NIL_VALUE;
    return removed;
}

