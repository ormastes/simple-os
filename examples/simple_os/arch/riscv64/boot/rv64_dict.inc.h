#ifndef SIMPLEOS_RV64_DICT_INC_H
#define SIMPLEOS_RV64_DICT_INC_H

/* --- dictionaries ---------------------------------------------------------
 * No dict existed in this arch tree at all.
 *
 * HISTORY, because the previous note here was actively misleading and cost a
 * lane: it said rt_dict_set / rt_dict_get were "deliberately NOT defined here
 * because nothing in this link calls them". The premise was wrong. The
 * interpreter lane's dict traffic does not arrive as `.set()` / `.get()` — it
 * arrives as SUBSCRIPT (`d[k] = v`, `d[k]`), which lowers to
 * rt_index_set / rt_index_get, and those two DID exist and silently dropped
 * every dict write (see the comment on rt_index_set above). So "nothing calls
 * them" was true of the names and false of the operation, and the resulting
 * hole was invisible precisely because a dropped write raises nothing.
 *
 * Both entry points are therefore defined below, over this same layout, and
 * the subscript path routes into the shared helpers rather than duplicating
 * the lookup rule.
 *
 * KEY EQUALITY is raw-handle identity first, then rt_string_eq — the rule
 * rt_dict_contains already used, kept deliberately rather than widened. Struct
 * keys (SymbolId) compare by handle identity, which is correct for every use on
 * this lane: the keys handed to `d[k]` come back out of `.keys()`/`.values()`
 * as the SAME handles, and the interpreter's `main` lookup iterates `.values()`
 * and never re-derives a key. A structural comparator for arbitrary struct keys
 * is a real gap, but it is a DIFFERENT one, and inventing it here unpinned
 * would be exactly the ABI drift the old note rightly warned about.
 *
 * CAPACITY: rt_dict_new caps at 1024 with no growth. A store past capacity
 * FAILS LOUD on serial and returns 0 rather than dropping the pair — a silent
 * drop here is the very defect this block exists to end.
 *
 * HEAP_DICT itself is #defined up with the other heap kinds, because rt_len /
 * rt_index_get / rt_index_set all sit above this point and must recognise a
 * dict receiver. */

typedef struct {
    HeapHeader hdr;
    uint64_t len;
    uint64_t cap;
    RuntimeValue *keys;
    RuntimeValue *vals;
} RuntimeDict;

RuntimeValue rt_dict_new(int64_t cap_hint)
{
    uint64_t cap = (uint64_t)(cap_hint > 0 ? cap_hint : 16);
    if (cap < 16U) cap = 16U;
    if (cap > 1024U) cap = 1024U;
    RuntimeDict *d = (RuntimeDict *)rv_alloc(sizeof(RuntimeDict) + cap * 2U * sizeof(RuntimeValue));
    if (!d) return NIL_VALUE;
    d->hdr.type = HEAP_DICT;
    d->hdr.size = (uint32_t)(sizeof(RuntimeDict) + cap * 2U * sizeof(RuntimeValue));
    d->len = 0;
    d->cap = cap;
    d->keys = (RuntimeValue *)((unsigned char *)d + sizeof(RuntimeDict));
    d->vals = d->keys + cap;
    for (uint64_t i = 0; i < cap; i++) { d->keys[i] = NIL_VALUE; d->vals[i] = NIL_VALUE; }
    return ENCODE_PTR(d);
}

static RuntimeDict *simpleos_dict_from_handle(RuntimeValue v)
{
    if (!IS_HEAP(v)) return 0;
    RuntimeDict *d = (RuntimeDict *)DECODE_PTR(v);
    if (!d || d->hdr.type != HEAP_DICT) return 0;
    return d;
}

int8_t rt_dict_contains(int64_t dict, int64_t key)
{
    RuntimeDict *d = simpleos_dict_from_handle((RuntimeValue)dict);
    if (!d) return 0;
    for (uint64_t i = 0; i < d->len; i++) {
        if (d->keys[i] == (RuntimeValue)key) return 1;
        if (rt_string_eq(d->keys[i], (RuntimeValue)key)) return 1;
    }
    return 0;
}

/* Shared key rule for the store/lookup entry points below: raw handle identity
 * first, then rt_string_eq for text keys — the identical rule rt_dict_contains
 * above spells out inline, kept in one place here so the new paths cannot drift
 * from each other. */
static int simpleos_dict_key_eq(RuntimeValue a, RuntimeValue b)
{
    if (a == b) return 1;
    return rt_string_eq(a, b) ? 1 : 0;
}

/* Slot index of `key`, or -1. */
static int64_t simpleos_dict_find_slot(RuntimeDict *d, RuntimeValue key)
{
    for (uint64_t i = 0; i < d->len; i++) {
        if (simpleos_dict_key_eq(d->keys[i], key)) return (int64_t)i;
    }
    return -1;
}

uint64_t simpleos_dict_count(RuntimeValue dict)
{
    RuntimeDict *d = simpleos_dict_from_handle(dict);
    return d ? d->len : 0;
}

RuntimeValue simpleos_dict_lookup(RuntimeValue dict, RuntimeValue key)
{
    RuntimeDict *d = simpleos_dict_from_handle(dict);
    if (!d) return NIL_VALUE;
    int64_t slot = simpleos_dict_find_slot(d, key);
    return slot < 0 ? NIL_VALUE : d->vals[slot];
}

int8_t simpleos_dict_store(RuntimeValue dict, RuntimeValue key, RuntimeValue item)
{
    RuntimeDict *d = simpleos_dict_from_handle(dict);
    if (!d) return 0;
    int64_t slot = simpleos_dict_find_slot(d, key);
    if (slot >= 0) { d->vals[slot] = item; return 1; }
    if (d->len >= d->cap) {
        /* LOUD, never silent. rt_dict_new does not grow, and a dropped pair
         * here would reproduce exactly the invisible-write defect this block
         * was written to end. */
        serial_puts("\r\n[FATAL] rt_dict_set: dictionary capacity exhausted, "
                    "refusing to drop a key\r\n");
        return 0;
    }
    d->keys[d->len] = key;
    d->vals[d->len] = item;
    d->len++;
    return 1;
}

/* rt_dict_set -- the riscv64 freestanding definition of an EXISTING runtime
 * symbol (src/runtime/runtime.h:746, `int8_t rt_dict_set(int64_t, int64_t,
 * int64_t)`), not a new one.
 *
 * THIS IS THE riscv64 IN-GUEST INTERPRETER ROW'S BLOCKER. Measured from the
 * kept link objects of the pre-fix build: `nm -u mod_*.o` lists rt_dict_set as
 * REFERENCED by generated guest code, and no boot TU defined it. It did not
 * surface as a link error because this lane's "Freestanding unresolved
 * precheck deferred to linker" bridge supplies a silent stub for it — a call
 * that succeeds and does nothing, which is the worst possible failure mode and
 * the one this tree has now been bitten by three times.
 *
 * Consequence: every insertion into `HirModule.functions` was discarded, the
 * dict stayed empty, `module.functions.values()` yielded an empty array, the
 * `f.name == "main"` loop in InterpreterBackendImpl.interpret_hir_module never
 * executed its body once, and the row failed with "module has no main
 * function" — with the HIR itself perfectly well-formed. That is why the
 * symptom pointed at iteration or text compare: both were innocent.
 *
 * Returns int8_t 1/0 (success/failure), matching the hosted declaration. */
int8_t rt_dict_set(int64_t dict, int64_t key, int64_t value)
{
    return simpleos_dict_store((RuntimeValue)dict, (RuntimeValue)key, (RuntimeValue)value);
}

/* rt_dict_get / rt_dict_len mirror the hosted signatures
 * (runtime.h:745, and `int64_t rt_dict_len(int64_t)` returning a RAW count,
 * the same basis as this runtime's rt_len). Defined because a dict that can be
 * written must be readable and measurable by name, not only by subscript. */
int64_t rt_dict_get(int64_t dict, int64_t key)
{
    return (int64_t)simpleos_dict_lookup((RuntimeValue)dict, (RuntimeValue)key);
}

int64_t rt_dict_len(int64_t dict)
{
    RuntimeDict *d = simpleos_dict_from_handle((RuntimeValue)dict);
    return d ? (int64_t)d->len : 0;
}

int64_t rt_dict_keys(int64_t dict)
{
    RuntimeDict *d = simpleos_dict_from_handle((RuntimeValue)dict);
    RuntimeValue out = rt_array_new(ENCODE_INT(16));
    if (!d || out == NIL_VALUE) return (int64_t)out;
    for (uint64_t i = 0; i < d->len; i++) out = rt_array_push_handle(out, d->keys[i]);
    return (int64_t)out;
}

int64_t rt_dict_values(int64_t dict)
{
    RuntimeDict *d = simpleos_dict_from_handle((RuntimeValue)dict);
    RuntimeValue out = rt_array_new(ENCODE_INT(16));
    if (!d || out == NIL_VALUE) return (int64_t)out;
    for (uint64_t i = 0; i < d->len; i++) out = rt_array_push_handle(out, d->vals[i]);
    return (int64_t)out;
}
#endif
