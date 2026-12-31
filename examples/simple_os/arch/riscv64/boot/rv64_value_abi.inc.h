/* Shared by the two RV64 boot runtime translation units. Keep the ordinary
 * RuntimeEnum layout unchanged. Only an explicit user-defined None variant
 * needs the extra flag provided by reserved2 in the hosted runtime. */
typedef struct {
    RuntimeEnum base;
    uint32_t named_none;
} Rv64NamedNone;

static RuntimeEnum *rv64_option_enum(RuntimeValue value)
{
    if (!IS_HEAP(value)) return NULL;
    uintptr_t p = (uintptr_t)DECODE_PTR(value);
    /* Runtime objects may originate in any of the boot heap arenas. */
    if (p < (uintptr_t)__heap_start || p > (uintptr_t)__heap_end - sizeof(RuntimeEnum))
        return NULL;
    RuntimeEnum *e = (RuntimeEnum *)p;
    return e->hdr.type == HEAP_ENUM && e->hdr.size >= sizeof(*e) ? e : NULL;
}

RuntimeValue rt_enum_new_none(RuntimeValue id, RuntimeValue disc, RuntimeValue payload)
{
    Rv64NamedNone *marked = (Rv64NamedNone *)rv_alloc(sizeof(*marked));
    if (!marked) return NIL_VALUE;
    marked->base.hdr.type = HEAP_ENUM;
    marked->base.hdr.size = sizeof(*marked);
    marked->base.enum_id = (uint32_t)id;
    marked->base.discriminant = (uint32_t)disc;
    marked->base.payload = payload;
    marked->named_none = 1;
    return ENCODE_PTR(marked);
}

/* The hosted answer for a value that is no enum is -1: 0 is a variant. */
RuntimeValue rt_enum_discriminant(RuntimeValue value)
{
    RuntimeEnum *e = rv64_option_enum(value);
    return e ? (RuntimeValue)e->discriminant : -1;
}

RuntimeValue rt_enum_id(RuntimeValue value)
{
    RuntimeEnum *e = rv64_option_enum(value);
    return e ? (RuntimeValue)e->enum_id : -1;
}

int8_t rt_is_none(RuntimeValue value)
{
    if (value == NIL_VALUE) return 1;
    RuntimeEnum *e = rv64_option_enum(value);
    /* Option has ID 1 and supports ordinal and hashed discriminants. */
    return e && e->enum_id == 1U &&
           (e->discriminant == 1U || e->discriminant == 2371748697U);
}

int8_t rt_is_some(RuntimeValue value)
{
    return !rt_is_none(value);
}

int8_t rt_is_none_variant(RuntimeValue value)
{
    if (rt_is_none(value)) return 1;
    RuntimeEnum *e = rv64_option_enum(value);
    return e && e->hdr.size == sizeof(Rv64NamedNone) &&
           (uintptr_t)e <= (uintptr_t)__heap_end - sizeof(Rv64NamedNone) &&
           ((Rv64NamedNone *)e)->named_none == 1;
}

RuntimeValue rt_unwrap_or_self(RuntimeValue value)
{
    RuntimeEnum *e = rv64_option_enum(value);
    return e && e->enum_id == 1U ? e->payload : value;
}

/* A signed tagged integer has 61 payload bits. Preserve full-width values
 * in the same heap kind as the hosted runtime when those bits do not fit. */
#define RV64_WIDE_INT_KIND 0x494e5431U
#define HEAP_WIDE_UINT 21U /* the same box, made by rt_value_u64 */
typedef struct {
    HeapHeader hdr;
    int64_t value;
} Rv64WideInt;

RuntimeValue rt_value_int_wide(int64_t value)
{
    RuntimeValue word = ENCODE_INT(value);
    if (DECODE_INT(word) == value) return word;
    Rv64WideInt *box = (Rv64WideInt *)rv_alloc(sizeof(*box));
    if (!box) return NIL_VALUE;
    box->hdr.type = RV64_WIDE_INT_KIND;
    box->hdr.size = sizeof(*box);
    box->value = value;
    return ENCODE_PTR(box);
}

int64_t rt_value_as_int_wide(RuntimeValue value)
{
    if (!IS_HEAP(value)) return DECODE_INT(value);
    uintptr_t p = (uintptr_t)DECODE_PTR(value);
    if (p >= (uintptr_t)__heap_start && p <= (uintptr_t)__heap_end - sizeof(Rv64WideInt)) {
        Rv64WideInt *box = (Rv64WideInt *)p;
        if ((box->hdr.type == RV64_WIDE_INT_KIND || box->hdr.type == HEAP_WIDE_UINT) && box->hdr.size == sizeof(*box))
            return box->value;
    }
    /* Erased container elements can also be opaque heap handles. */
    return value;
}

/* Full-width u64 boxing for erased slots. Values that fit the 61-bit tagged
 * int lane stay tagged; larger ones are boxed so no high bits are lost. */
typedef struct {
    HeapHeader hdr;
    uint64_t value;
} RuntimeWideUInt;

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
        uintptr_t p = (uintptr_t)DECODE_PTR(value);
        if (p >= (uintptr_t)__heap_start && p <= (uintptr_t)__heap_end - sizeof(RuntimeWideUInt)) {
            HeapHeader *h = (HeapHeader *)p;
            if ((h->type == HEAP_WIDE_UINT || h->type == RV64_WIDE_INT_KIND) && h->size == sizeof(RuntimeWideUInt))
                return (RuntimeValue)((RuntimeWideUInt *)h)->value;
        }
    }
    if (IS_INT(value)) return (RuntimeValue)((uint64_t)value >> 3);
    return value;
}

/* Fast-path u64 Dynamic/Any box: TAG_INT immediate for u < 2^60 (zero
 * allocation), HEAP_WIDE_UINT box for u >= 2^60 (matching x86_64/host). */
int64_t rt_value_u64_compact(int64_t bits)
{
    uint64_t value = (uint64_t)bits;
    if (value <= (uint64_t)(INT64_MAX >> 3)) return (int64_t)ENCODE_INT((int64_t)value);
    return (int64_t)rt_value_u64((RuntimeValue)bits);
}

int64_t __simple_intrinsic_bounds_check(int64_t index, int64_t len)
{
    if (index >= 0 && index < len) return 0;
    serial_puts("[TRAP] array index out of bounds\r\n");
    rt_qemu_exit_failure();
    for (;;) __asm__ volatile("wfi");
}
