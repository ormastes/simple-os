/*
 * Returns a BOXED value (codegen unboxes it with rt_value_as_float right
 * after the call — see codegen/instr/closures_structs.rs:1711), so the return
 * type is I64, not F64. */
RuntimeValue rt_string_to_float(RuntimeValue value)
{
    if (!IS_HEAP(value)) return NIL_VALUE;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(value);
    if (!s || s->hdr.type != HEAP_STRING || s->len == 0) return NIL_VALUE;

    uint64_t i = 0;
    while (i < s->len && (s->data[i] == ' ' || s->data[i] == '\t' ||
                          s->data[i] == '\n' || s->data[i] == '\r')) i++;
    int neg = 0;
    if (i < s->len && (s->data[i] == '+' || s->data[i] == '-')) {
        neg = (s->data[i] == '-');
        i++;
    }
    double whole = 0.0;
    int any_digit = 0;
    while (i < s->len && s->data[i] >= '0' && s->data[i] <= '9') {
        whole = whole * 10.0 + (double)(s->data[i] - '0');
        any_digit = 1;
        i++;
    }
    if (i < s->len && s->data[i] == '.') {
        i++;
        double scale = 0.1;
        while (i < s->len && s->data[i] >= '0' && s->data[i] <= '9') {
            whole += (double)(s->data[i] - '0') * scale;
            scale *= 0.1;
            any_digit = 1;
            i++;
        }
    }
    if (!any_digit) return NIL_VALUE;
    /* Decimal exponent, so "1e3" and "2.5E-2" parse as they do hosted. */
    if (i < s->len && (s->data[i] == 'e' || s->data[i] == 'E')) {
        uint64_t save = i;
        i++;
        int eneg = 0;
        if (i < s->len && (s->data[i] == '+' || s->data[i] == '-')) {
            eneg = (s->data[i] == '-');
            i++;
        }
        int edigits = 0;
        int exp = 0;
        while (i < s->len && s->data[i] >= '0' && s->data[i] <= '9' && exp < 4096) {
            exp = exp * 10 + (s->data[i] - '0');
            edigits = 1;
            i++;
        }
        if (!edigits) {
            i = save; /* a trailing 'e' with no digits is not an exponent */
        } else {
            for (int k = 0; k < exp; k++) whole = eneg ? whole * 0.1 : whole * 10.0;
        }
    }
    return rt_value_float(neg ? -whole : whole);
}

/* --- weak-FFI integer call thunk -----------------------------------------
 * Direct port of runtime_native.c:7493. Not an rt_* symbol, but the same kind
 * of thing: the compiler's sugar-registry path (apply_rule_ast) emits a call
 * to it, and it had no freestanding definition.
 *
 * `args_value` is a TAGGED array handle and each element is decoded on the way
 * out, exactly as the hosted body decodes with rt_core_as_int — passing tagged
 * values straight through to a native callee would hand it 8x the intended
 * integer. Guarded identically to hosted: a null pointer, a negative or >8
 * argument count, or an array shorter than nargs all return 0 rather than
 * jumping through an unvalidated pointer. */
int64_t spl_wffi_call_i64(int64_t fptr, int64_t args_value, int64_t nargs)
{
    typedef int64_t (*Fn0)(void);
    typedef int64_t (*Fn1)(int64_t);
    typedef int64_t (*Fn2)(int64_t, int64_t);
    typedef int64_t (*Fn3)(int64_t, int64_t, int64_t);
    typedef int64_t (*Fn4)(int64_t, int64_t, int64_t, int64_t);
    typedef int64_t (*Fn5)(int64_t, int64_t, int64_t, int64_t, int64_t);
    typedef int64_t (*Fn6)(int64_t, int64_t, int64_t, int64_t, int64_t, int64_t);
    typedef int64_t (*Fn7)(int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t);
    typedef int64_t (*Fn8)(int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t);

    if (fptr == 0 || nargs < 0 || nargs > 8) return 0;
    int64_t raw[8] = {0};
    if (nargs > 0) {
        RuntimeArray *args = simpleos_array_from_handle((RuntimeValue)args_value);
        if (!args || (uint64_t)nargs > args->len) return 0;
        RuntimeValue *items = runtime_array_items(args);
        for (int64_t i = 0; i < nargs; i++) {
            raw[i] = (int64_t)simpleos_raw_or_encoded_int(items[i]);
        }
    }
    switch (nargs) {
        case 0: return ((Fn0)(uintptr_t)fptr)();
        case 1: return ((Fn1)(uintptr_t)fptr)(raw[0]);
        case 2: return ((Fn2)(uintptr_t)fptr)(raw[0], raw[1]);
        case 3: return ((Fn3)(uintptr_t)fptr)(raw[0], raw[1], raw[2]);
        case 4: return ((Fn4)(uintptr_t)fptr)(raw[0], raw[1], raw[2], raw[3]);
        case 5: return ((Fn5)(uintptr_t)fptr)(raw[0], raw[1], raw[2], raw[3], raw[4]);
        case 6: return ((Fn6)(uintptr_t)fptr)(raw[0], raw[1], raw[2], raw[3], raw[4], raw[5]);
        case 7: return ((Fn7)(uintptr_t)fptr)(raw[0], raw[1], raw[2], raw[3], raw[4], raw[5], raw[6]);
        case 8: return ((Fn8)(uintptr_t)fptr)(raw[0], raw[1], raw[2], raw[3], raw[4], raw[5], raw[6], raw[7]);
        default: return 0;
    }
}

/* ---------------------------------------------------------------------------
 * Ports of three hosted concurrency-primitive constructors.
 *
 * Needed because #209 ("freestanding boot never ran module-global
 * initializers") made every `__module_init_*` in the entry closure LIVE. Their
 * module-level globals construct a mutex, an atomic counter and a thread-local
 * slot, so --gc-sections no longer discards those three references and the
 * riscv64 component link failed with exactly three undefined symbols:
 *   rt_mutex_new         (runtime_native.c:3988; src/lib/nogc_sync_mut/concurrent/mutex.spl:11)
 *   rt_atomic_int_new    (runtime_native.c:676;  src/lib/nogc_sync_mut/atomic.spl:32)
 *   rt_thread_local_new  (compiler_rust/runtime/src/value/sffi/sync.rs:128;
 *                         src/lib/nogc_sync_mut/sffi/concurrent.spl:258)
 * Ports of existing hosted names, not new rt_* symbols.
 *
 * ONLY these three are defined, deliberately, for the same reason stated at the
 * dictionary block above: the load/store/lock/unlock siblings are not pinned
 * down by any caller in this link, and writing an entry point no caller has
 * pinned down is how ABI drift gets introduced. If one of them is ever reached
 * it fails CLOSED at link time with a named undefined symbol rather than
 * silently returning a wrong value.
 *
 * This image is single-hart with no preemption inside these paths, so the
 * atomic/mutex state is plain memory — the seq_cst machinery the hosted
 * versions carry has nothing to order against here.
 * ------------------------------------------------------------------------- */

#define HEAP_MUTEX 12U

typedef struct {
    HeapHeader hdr;
    RuntimeValue value;
    uint32_t locked;
} RuntimeMutex;

RuntimeValue rt_mutex_new(RuntimeValue initial)
{
    RuntimeMutex *m = (RuntimeMutex *)rv_alloc(sizeof(RuntimeMutex));
    if (!m) return NIL_VALUE;
    m->hdr.type = HEAP_MUTEX;
    m->hdr.size = (uint32_t)sizeof(RuntimeMutex);
    m->value = initial;
    m->locked = 0;
    return ENCODE_PTR(m);
}

/* Hosted returns a RAW pointer as the handle (`(int64_t)(intptr_t)value`), not
 * a tagged value, and rt_atomic_int_load casts it straight back — so this port
 * must do the same rather than ENCODE_PTR. */
typedef struct RuntimeAtomicInt {
    int64_t value;
    struct RuntimeAtomicInt *next;
} RuntimeAtomicInt;

/* Boot allocation is single-hart. Recycle released cells because the arena
 * cannot return individual allocations. A live cell points to itself. */
static RuntimeAtomicInt *rv_atomic_free_list;

int64_t rt_atomic_int_new(int64_t initial)
{
    RuntimeAtomicInt *a = rv_atomic_free_list;
    if (a) rv_atomic_free_list = a->next;
    else a = (RuntimeAtomicInt *)rv_alloc(sizeof(*a));
    if (!a) return 0;
    a->value = initial;
    a->next = a;
    return (int64_t)(intptr_t)a;
}

void rt_atomic_int_free(int64_t handle)
{
    uintptr_t addr = (uintptr_t)handle;
    if (addr < (uintptr_t)RV_HEAP_BASE || addr % _Alignof(RuntimeAtomicInt) ||
        addr > (uintptr_t)RV_HEAP_BASE + RV_HEAP_SIZE - sizeof(RuntimeAtomicInt)) return;
    RuntimeAtomicInt *a = (RuntimeAtomicInt *)addr;
    if (a->next != a) return;
    a->value = 0;
    a->next = rv_atomic_free_list;
    rv_atomic_free_list = a;
}

/* Hosted hands out a monotonically increasing opaque id from a counter that
 * starts at 1, so 0 stays available as "no slot". Same contract here. */
int64_t rt_thread_local_new(void)
{
    static int64_t g_thread_local_next = 1;
    return g_thread_local_next++;
}

/* ---------------------------------------------------------------------------
 * Fifth tranche: the 2026-11-05 compiler-growth gap (bug record
 * doc/08_tracking/bug/riscv64_in_guest_kernel_link_blocked_35_symbols_2026-11-05.md).
 *
 * The in-guest INTERPRETER kernel link (--entry-closure over
 * interpreter_hello_entry.spl) failed with 33 undefined symbols in four
 * buckets. Signatures follow the ABI authority documented above (this file's
 * header and the rt_dict_new block): src/compiler_rust/compiler/src/codegen/
 * runtime_sffi.rs's RuntimeFuncSpec table, checked per symbol below; where a
 * freestanding sibling disagrees with that table, the table wins.
 *
 * The honesty rule is the one the aarch64 freestanding runtime states at its
 * SPL_P10_TRAP block, mirrored here verbatim in intent: (1) REAL SEMANTICS
 * where the computation is host-independent; (2) a DEFINED answer ONLY where
 * it is the true one for this lane and the caller is written to recognise it;
 * (3) a NAMED LOUD TRAP for everything else. A plausible-looking wrong value
 * is never allowed.
 * ------------------------------------------------------------------------- */

/* Named fail-closed trap shared by every admitted stub below. Prints the
 * symbol name over the same serial sink as rt_unwrap_or_trap (this file's
 * diagnostics section) and parks the hart in WFI, exactly like the aarch64
 * sibling's rt_trap_unimplemented. A silent park is indistinguishable from
 * any other guest wedge, so this MUST print. */
static void rv_runtime_trap_unimplemented(const char *symbol)
{
    serial_puts("\r\n[TRAP] rv64 freestanding kernel runtime: `");
    serial_puts(symbol ? symbol : "(null)");
    serial_puts("` was called. No host subsystem backs this entry point in the "
                "in-guest S-mode kernel.\r\n[TRAP] Named trap stub, not an "
                "implementation. Core parked.\r\n");
    for (;;) {
        __asm__ volatile("wfi");
    }
}

/* Arity is spelled per the RuntimeFuncSpec table, but a trap body never
 * returns and never reads an argument, so the shape is only documentation. */
#define RV_RUNTIME_TRAP_N(name)                                  \
    int64_t name(void) {                                         \
        rv_runtime_trap_unimplemented(#name);                    \
        return 0;                                                \
    }
#define RV_RUNTIME_TRAP_1(name)                                  \
    int64_t name(int64_t a) {                                    \
        (void)a;                                                 \
        rv_runtime_trap_unimplemented(#name);                    \
        return 0;                                                \
    }
#define RV_RUNTIME_TRAP_2(name)                                  \
    int64_t name(int64_t a, int64_t b) {                         \
        (void)a; (void)b;                                        \
        rv_runtime_trap_unimplemented(#name);                    \
        return 0;                                                \
    }
#define RV_RUNTIME_TRAP_3(name)                                  \
    int64_t name(int64_t a, int64_t b, int64_t c) {              \
        (void)a; (void)b; (void)c;                               \
        rv_runtime_trap_unimplemented(#name);                    \
        return 0;                                                \
    }
#define RV_RUNTIME_TRAP_5(name)                                  \
    int64_t name(int64_t a, int64_t b, int64_t c, int64_t d, int64_t e) { \
        (void)a; (void)b; (void)c; (void)d; (void)e;             \
        rv_runtime_trap_unimplemented(#name);                    \
        return 0;                                                \
    }

/* ---- Bucket 1: pure computation (7). Real semantics, no host dependency. -- */

/* (I64)->(I64), runtime_sffi.rs:899. Same rule as the hosted twin
 * (runtime_native.c:10900): the raw data pointer of the array, 0 when the
 * value is not an array. Inline-item arrays report the inline slot, matching
 * runtime_array_items above. */
int64_t rt_array_data_ptr_text(int64_t collection)
{
    RuntimeArray *a = (RuntimeArray *)0;
    if (IS_HEAP(collection)) {
        RuntimeArray *candidate = (RuntimeArray *)DECODE_PTR(collection);
        if (candidate && candidate->hdr.type == HEAP_ARRAY) a = candidate;
    }
    if (!a) return 0;
    return (int64_t)(intptr_t)runtime_array_items(a);
}

/* (I64)->(I8), runtime_sffi.rs:680. Elements are TAGGED ints (the [i64] and
 * [u8] spellings in utf8.spl / text_bytes.spl are the same physical array), so
 * every element goes through simpleos_raw_or_encoded_int, the same decode the
 * aarch64 sibling's rt_index_arg performs. The codec table is the one
 * src/lib/common/encoding/utf8.spl documents. Semantics follow the hosted
 * twin (runtime_native.c:12441): a value that is not a decodable byte array
 * is REFUSED (0), not reported valid -- the aarch64 sibling answers 1 for a
 * non-array input and that divergence is recorded rather than copied. */
static int64_t rv_utf8_find_invalid(int64_t bytes_value)
{
    if (!IS_HEAP(bytes_value)) return 0;
    RuntimeArray *array = (RuntimeArray *)DECODE_PTR(bytes_value);
    if (!array || array->hdr.type != HEAP_ARRAY) return 0;
    uint64_t i = 0;
    while (i < array->len) {
        uint32_t b0 = (uint32_t)(simpleos_raw_or_encoded_int(array->items[i]) & 0xFF);
        int64_t need;
        uint32_t cp;
        if (b0 < 0x80U) need = 1;
        else if (b0 >= 0xC2U && b0 <= 0xDFU) need = 2;
        else if (b0 >= 0xE0U && b0 <= 0xEFU) need = 3;
        else if (b0 >= 0xF0U && b0 <= 0xF4U) need = 4;
        else return (int64_t)i;
        if (i + (uint64_t)need > array->len) return (int64_t)i;
        if (need == 1) {
            i += 1;
            continue;
        }
        for (int64_t k = 1; k < need; k++) {
            uint32_t bk = (uint32_t)(simpleos_raw_or_encoded_int(array->items[i + (uint64_t)k]) & 0xFF);
            if ((bk & 0xC0U) != 0x80U) return (int64_t)i;
        }
        {
            uint32_t b1 = need > 1 ? (uint32_t)(simpleos_raw_or_encoded_int(array->items[i + 1]) & 0xFF) : 0U;
            uint32_t b2 = need > 2 ? (uint32_t)(simpleos_raw_or_encoded_int(array->items[i + 2]) & 0xFF) : 0U;
            uint32_t b3 = need > 3 ? (uint32_t)(simpleos_raw_or_encoded_int(array->items[i + 3]) & 0xFF) : 0U;
            if (need == 2) {
                cp = ((b0 & 0x1FU) << 6) | (b1 & 0x3FU);
                if (cp < 0x80U) return (int64_t)i;
            } else if (need == 3) {
                cp = ((b0 & 0x0FU) << 12) | ((b1 & 0x3FU) << 6) | (b2 & 0x3FU);
                if (cp < 0x800U) return (int64_t)i;
                if (cp >= 0xD800U && cp <= 0xDFFFU) return (int64_t)i;
            } else {
                cp = ((b0 & 0x07U) << 18) | ((b1 & 0x3FU) << 12) |
                     ((b2 & 0x3FU) << 6) | (b3 & 0x3FU);
                if (cp < 0x10000U || cp > 0x10FFFFU) return (int64_t)i;
            }
        }
        i += (uint64_t)need;
    }
    return -1;
}

int8_t rt_utf8_validate(int64_t bytes_value)
{
    if (!IS_HEAP(bytes_value)) return 0;
    {
        RuntimeArray *array = (RuntimeArray *)DECODE_PTR(bytes_value);
        if (!array || array->hdr.type != HEAP_ARRAY) return 0;
    }
    return rv_utf8_find_invalid(bytes_value) < 0 ? 1 : 0;
}

/* (I64,I64)->(I64), runtime_sffi.rs:420. Raw-address read with a tagged
 * result, the x86_64 freestanding sibling's exact body (rt_extras.c:381):
 * the address and offset are raw words, the loaded word is ENCODE_INT'd. */
int64_t rt_ptr_read_i64(int64_t addr, int64_t offset)
{
    int64_t *p = (int64_t *)((uintptr_t)addr + (uintptr_t)offset);
    return (int64_t)ENCODE_INT(*p);
}

/* The handle and constructor value are both raw i64 words, per runtime_native.c. */
int64_t rt_atomic_int_load(int64_t handle)
{
    RuntimeAtomicInt *a = (RuntimeAtomicInt *)(intptr_t)handle;
    if (!a) return 0;
    return __atomic_load_n(&a->value, __ATOMIC_SEQ_CST);
}

int8_t rt_atomic_int_compare_exchange(int64_t handle, int64_t current, int64_t new_value)
{
    RuntimeAtomicInt *a = (RuntimeAtomicInt *)(intptr_t)handle;
    int64_t expected = current;
    if (!a) return 0;
    return __atomic_compare_exchange_n(&a->value, &expected, new_value, 0,
                                       __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)
               ? 1
               : 0;
}

/* (I64)->(I8), runtime_sffi.rs:720. NOT truthiness: the hosted twin
 * (runtime_native.c:4238) decodes the tagged bool, i.e. answers 1 only for
 * the codegen `true` constant. In this lane's tag table (see
 * rt_value_unbox_int above) that constant is 11, `false` is 19. The x86_64
 * freestanding sibling's body is a truthiness test and contradicts the
 * hosted contract; the hosted twin is mirrored instead. */
