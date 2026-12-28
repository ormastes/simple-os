RuntimeValue rt_native_cmp(RuntimeValue left, RuntimeValue right)
{
    RuntimeString *sa = IS_HEAP(left) ? (RuntimeString *)DECODE_PTR(left) : (RuntimeString *)0;
    RuntimeString *sb = IS_HEAP(right) ? (RuntimeString *)DECODE_PTR(right) : (RuntimeString *)0;
    if (sa && sa->hdr.type != HEAP_STRING) sa = 0;
    if (sb && sb->hdr.type != HEAP_STRING) sb = 0;
    /* Text on either side routes to the text comparator, exactly as hosted. */
    if (sa || sb) return rt_text_cmp_any(left, right);
    /* The hosted float branch has no counterpart here: this runtime never boxes
     * f64 (TAG_FLOAT values are raw bit patterns, see f64_to_bits), so an
     * ordered float compare would be a guess. Integers only. */
    int64_t a = (int64_t)simpleos_raw_or_encoded_int(left);
    int64_t b = (int64_t)simpleos_raw_or_encoded_int(right);
    if (a < b) return (RuntimeValue)(int64_t)-1;
    if (a > b) return (RuntimeValue)(int64_t)1;
    return 0;
}

/* ===========================================================================
 * FOURTH TRANCHE — hosted-ABI ports for the in-guest INTERPRETER row.
 *
 * Same status as the three tranches above: these are PORTS of symbols that
 * already exist in the hosted runtime (src/runtime/runtime_native.c,
 * src/runtime/runtime.c) and in the x86_64 baremetal siblings
 * (arch/x86_64/boot/{baremetal_stubs,rt_extras,auto_stubs,
 * runtime_service_owners}.c). Not one new rt_* symbol is invented here.
 *
 * WHY THEY LIVE IN THIS FILE rather than a new translation unit: every one of
 * them needs the bump heap (rv_alloc), the tag macros, and the RuntimeString /
 * RuntimeArray layouts, all of which are `static` or file-local here. A
 * separate TU would need a second heap, and two heaps in one image is the
 * defect, not the fix.
 *
 * THE ABI IS TAKEN FROM CODEGEN, NOT FROM THE SIBLINGS. The authority is
 * src/compiler_rust/compiler/src/codegen/runtime_sffi.rs's RuntimeFuncSpec
 * table, which is what cranelift actually emits calls against. Where a sibling
 * disagrees with that table the table wins, and the disagreements are real:
 *
 *   - rt_dict_new   : table (I64)->(I64); x86_64 baremetal declares `(void)`.
 *   - rt_env_get    : table (I64,I64)->(I64) i.e. RAW ptr+len, matching
 *                     runtime_native.c; x86_64 baremetal takes one tagged
 *                     RuntimeValue.
 *   - rt_value_float / rt_value_as_float : the table says (F64)->(I64) and
 *                     (I64)->(F64). On riscv64 an F64 travels in fa0, an I64
 *                     in a0 — they are DIFFERENT REGISTER FILES. x86_64's
 *                     rt_extras.c declares both sides as RuntimeValue, which
 *                     happens to be survivable nowhere and is simply drift.
 *                     Getting this wrong here reads an untouched fa0.
 *
 * That is the same failure class as the rt_value_int identity body documented
 * at line 951: a signature that merely links is not a signature that works.
 * =========================================================================== */

/* --- float boxing ---------------------------------------------------------
 * f64_to_bits (line 182) established this file's legacy TAG_FLOAT form as
 * `(bits << 3) | TAG_FLOAT`, which DISCARDS the top 3 bits of the double —
 * the sign and two exponent bits. That is lossy enough to turn a negative
 * number positive, so rt_value_float must not use it. Floats are boxed in a
 * heap cell instead, which is exact. f64_to_bits itself is left untouched --
 * it is reached only by spl_f64_to_bits and predates this pair -- and
 * rt_value_as_float below still decodes the legacy shifted form, so values
 * produced by either scheme read back correctly. */
#define HEAP_FLOAT 10U

typedef struct {
    HeapHeader hdr;
    double value;
} RuntimeFloat;

RuntimeValue rt_value_float(double f)
{
    RuntimeFloat *cell = (RuntimeFloat *)rv_alloc(sizeof(RuntimeFloat));
    if (!cell) return NIL_VALUE;
    cell->hdr.type = HEAP_FLOAT;
    cell->hdr.size = (uint32_t)sizeof(RuntimeFloat);
    cell->value = f;
    return ENCODE_PTR(cell);
}

double rt_value_as_float(RuntimeValue value)
{
    if (IS_HEAP(value)) {
        HeapHeader *h = (HeapHeader *)DECODE_PTR(value);
        if (h && h->type == HEAP_FLOAT) return ((RuntimeFloat *)h)->value;
        return 0.0;
    }
    /* Legacy shifted TAG_FLOAT, and plain integers, both round-trip. */
    if (((uintptr_t)value & TAG_MASK) == TAG_FLOAT) {
        uint64_t bits = (uint64_t)value >> 3;
        double out;
        __builtin_memcpy(&out, &bits, sizeof(out));
        return out;
    }
    return (double)(int64_t)simpleos_raw_or_encoded_int(value);
}

RuntimeValue rt_value_as_int(RuntimeValue value)
{
    if (IS_HEAP(value)) {
        HeapHeader *h = (HeapHeader *)DECODE_PTR(value);
        if (h && h->type == HEAP_FLOAT) return (RuntimeValue)(int64_t)((RuntimeFloat *)h)->value;
        return 0;
    }
    return (RuntimeValue)(int64_t)simpleos_raw_or_encoded_int(value);
}

/* --- diagnostics and traps ------------------------------------------------ */

static void simpleos_serial_put_i64(int64_t v)
{
    serial_put_dec(v);
}

static void simpleos_serial_put_string_value(RuntimeValue v)
{
    if (!IS_HEAP(v)) { serial_put_dec((int64_t)simpleos_raw_or_encoded_int(v)); return; }
    HeapHeader *h = (HeapHeader *)DECODE_PTR(v);
    if (!h) { serial_puts("<nil>"); return; }
    if (h->type == HEAP_STRING) {
        RuntimeString *s = (RuntimeString *)h;
        for (uint64_t i = 0; i < s->len; i++) serial_putchar(s->data[i]);
        return;
    }
    if (h->type == HEAP_FLOAT) {
        /* Integral part plus three fractional digits: enough to be readable
         * without dragging a full dtoa into a freestanding image. */
        double d = ((RuntimeFloat *)h)->value;
        if (d < 0) { serial_putchar('-'); d = -d; }
        int64_t whole = (int64_t)d;
        serial_put_dec(whole);
        serial_putchar('.');
        double frac = d - (double)whole;
        for (int i = 0; i < 3; i++) {
            frac *= 10.0;
            int digit = (int)frac;
            serial_putchar((char)('0' + digit));
            frac -= (double)digit;
        }
        return;
    }
    RuntimeValue as_text = rt_value_to_string(v);
    if (as_text != v && IS_HEAP(as_text)) { simpleos_serial_put_string_value(as_text); return; }
    serial_puts("<value>");
}

void rt_print_value(RuntimeValue value)
{
    simpleos_serial_put_string_value(value);
}

void rt_println_value(RuntimeValue value)
{
    simpleos_serial_put_string_value(value);
    serial_putchar('\r');
    serial_putchar('\n');
}

void rt_eprint_value(RuntimeValue value)
{
    /* One UART, so stderr and stdout share it; the tag is what distinguishes
     * them in a transcript. */
    serial_puts("[stderr] ");
    simpleos_serial_put_string_value(value);
    serial_putchar('\r');
    serial_putchar('\n');
}

RuntimeValue rt_function_not_found(RuntimeValue name_ptr, uint64_t name_len)
{
    serial_puts("[WARN] unresolved fn: ");
    const char *p = (const char *)(uintptr_t)name_ptr;
    if (p) {
        for (uint64_t i = 0; i < name_len && i < 128U; i++) serial_putchar(p[i]);
    }
    serial_puts("\r\n");
    return NIL_VALUE;
}

/* rt_unwrap_or_trap MUST TRAP. This is the symbol behind the 2026-08-18
 * NULL-GOT SIGSEGV: codegen emitted the call, nothing defined it, the link
 * tolerated the undefined symbol, and the NULL GOT slot became a jump to
 * address 0. A body that quietly returns NIL_VALUE would be strictly worse
 * than that crash, because it would convert a hard failure into a silently
 * wrong value that propagates. Unwrapping a nil is a program defect, so it
 * halts the guest loudly and non-zero. */
