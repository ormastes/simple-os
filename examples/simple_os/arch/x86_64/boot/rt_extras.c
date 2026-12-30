/*
 * SimpleOS x86_64 Baremetal Runtime — Extra Functions
 *
 * Link order: this file is compiled alongside baremetal_stubs.c.
 *
 * Compile:
 *   clang --target=x86_64-unknown-elf -c -ffreestanding -nostdlib \
 *         -fno-pie -mno-red-zone -o /tmp/test_rt.o rt_extras.c
 */

#include <stdint.h>
#include <stddef.h>
#include "../../common/baremetal_runtime.h"
extern RuntimeValue simpleos_wide_int(int64_t value), rt_value_as_u64(RuntimeValue value); /* freestanding_value_registry_impl.h */
extern int simpleos_is_wide_int(RuntimeValue value);
extern RuntimeValue rt_array_new_with_cap_u64(int64_t cap);
extern int simpleos_array_append_block(RuntimeValue dst, RuntimeValue src, uint64_t start, uint64_t count);

/* ===================================================================
 * 1. Shared types, macros, forward declarations
 * =================================================================== */

/* Encode/decode float as tagged RuntimeValue */
static inline RuntimeValue ENCODE_FLOAT(double f) {
    uint64_t bits;
    __builtin_memcpy(&bits, &f, 8);
    return (RuntimeValue)((bits & ~TAG_MASK) | TAG_FLOAT);
}
static inline double DECODE_FLOAT(RuntimeValue v) {
    uint64_t bits = ((uint64_t)v & ~TAG_MASK);
    double f;
    __builtin_memcpy(&f, &bits, 8);
    return f;
}

typedef struct {
    HeapHeader   hdr;
    uint32_t     enum_id;
    uint32_t     discriminant;
    RuntimeValue payload;
} RuntimeEnum;

#define HEAP_CLOSURE 5
#define HEAP_MODULE  6
#define HEAP_ENUM    7

/* Forward declarations — defined in baremetal_stubs.c */
extern void *malloc(size_t sz);
extern void  free(void *p);
extern void *memcpy(void *dst, const void *src, size_t n);
extern void *memset(void *dst, int c, size_t n);
extern size_t strlen(const char *s);

/* Serial output (defined in baremetal_stubs.c) */
extern void serial_puts(const char *s);
extern void serial_putchar(char c);

/* serial_puthex is `static` in baremetal_stubs.c and not linkable from here.
 * The rt_tuple_/rt_closure_ diagnostic prints below are debug-only, so stub
 * them out locally rather than teaching the other TU to export the helper.
 * Silently dropping this .c from the boot link (which was Agent E's
 * x64-desktop-test fault cause) is worse than losing debug spew. */
#define serial_puthex(x) ((void)(x))

/* Functions defined in baremetal_stubs.c that we delegate to */
extern RuntimeValue rt_string_from_cstr(const char *cstr);
extern RuntimeValue rt_string_new(RuntimeValue data, RuntimeValue len_val);
extern RuntimeValue rt_string_concat(RuntimeValue a, RuntimeValue b);
extern RuntimeValue rt_string_len(RuntimeValue str);
extern RuntimeValue rt_value_to_string(RuntimeValue val);
extern RuntimeValue rt_array_new(RuntimeValue cap);
extern int8_t rt_array_push(RuntimeValue arr, RuntimeValue val);
extern RuntimeValue rt_array_get(RuntimeValue arr, RuntimeValue idx);
extern RuntimeValue rt_array_contains(RuntimeValue arr, RuntimeValue val);
extern int8_t rt_typed_words_u64_push(RuntimeValue arr, int64_t val);
extern RuntimeValue rt_lt(RuntimeValue, RuntimeValue), rt_add(RuntimeValue, RuntimeValue), rt_sub(RuntimeValue, RuntimeValue);
extern RuntimeValue rt_mul(RuntimeValue, RuntimeValue), rt_div(RuntimeValue, RuntimeValue);
RuntimeValue rt_value_truthy(RuntimeValue v), rt_value_is_int(RuntimeValue v);
extern RuntimeValue rt_array_len(RuntimeValue arr);
extern RuntimeValue rt_bytes_alloc_packed_cap(RuntimeValue cap_val);
RuntimeValue rt_slice_text_bytes(RuntimeValue value, int64_t start, int64_t end, int64_t step);
extern RuntimeValue rt_array_copy(RuntimeValue arr);
extern RuntimeValue rt_native_eq(RuntimeValue a, RuntimeValue b);
extern RuntimeValue rt_enum_new(RuntimeValue eid, RuntimeValue disc, RuntimeValue payload);
extern RuntimeValue baremetal_print_tagged(RuntimeValue val);

/* Helper: decode to RuntimeString */
static RuntimeString *_decode_str(RuntimeValue v) {
    if (!HAS_HEADER(v)) return (RuntimeString *)0;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(v);
    if (!s || s->hdr.type != HEAP_STRING) return (RuntimeString *)0;
    return s;
}

/* Helper: decode to RuntimeArray */
static RuntimeArray *_decode_arr(RuntimeValue v) {
    if (!HAS_HEADER(v)) return (RuntimeArray *)0;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(v);
    if (!a || a->hdr.type != HEAP_ARRAY) return (RuntimeArray *)0;
    return a;
}

/* ===================================================================
 * 2. GENUINELY IMPLEMENTED — value ops, volatile, ptr, tuple, etc.
 * =================================================================== */

/* ---- rt_value_* (Value boxing/unboxing) ---- */

/* A tagged integer holds 61 bits; more needs a box. */
RuntimeValue rt_value_int(RuntimeValue i) {
    return DECODE_INT(ENCODE_INT(i)) == i ? ENCODE_INT(i) : simpleos_wide_int(i);
}

/* Real f64 ABI, as compiled code calls it (runtime_sffi.rs: rt_value_float
 * [F64] -> [I64], rt_value_as_float [I64] -> [F64]): the double travels in
 * xmm0. These took and returned its bits in integer registers, so boxing
 * stored whatever rdi held. Every [f64] element write was garbage, and the
 * glyph rasterizer's crossing lists filled letters solid or left them empty
 * (bug=simpleos_x86_64_desktop_no_text_array_runtime_2026-12-22). */
RuntimeValue rt_value_float(double f) {
    return ENCODE_FLOAT(f);
}

RuntimeValue rt_value_bool(RuntimeValue b) {
    return b ? TRUE_VALUE : FALSE_VALUE;
}

/* The one reader: a small integer, a boxed one or a bool; 0 for the rest. */
RuntimeValue rt_value_as_int(RuntimeValue v) {
    if (IS_INT(v)) return DECODE_INT(v);
    if (simpleos_is_wide_int(v)) return rt_value_as_u64(v);
    return v == TRUE_VALUE;
}

double rt_value_as_float(RuntimeValue v) {
    return IS_FLOAT(v) ? DECODE_FLOAT(v) : 0.0;
}

RuntimeValue rt_value_as_bool(RuntimeValue v) {
    return rt_value_truthy(v);
}

RuntimeValue rt_value_as_string(RuntimeValue v) {
    return rt_value_to_string(v);
}

RuntimeValue rt_value_truthy(RuntimeValue v) {
    if (IS_NIL(v) || v == FALSE_VALUE) return 0;
    return rt_value_is_int(v) ? rt_value_as_int(v) != 0 : 1;
}

RuntimeValue rt_value_is_nil(RuntimeValue v) {
    return IS_NIL(v) ? 1 : 0;
}

RuntimeValue rt_value_is_int(RuntimeValue v) {
    return IS_INT(v) || simpleos_is_wide_int(v);
}

RuntimeValue rt_value_is_float(RuntimeValue v) {
    return IS_FLOAT(v) ? 1 : 0;
}

RuntimeValue rt_value_is_bool(RuntimeValue v) {
    return v == TRUE_VALUE || v == FALSE_VALUE || v == ENCODE_INT(0) || v == ENCODE_INT(1);
}

RuntimeValue rt_value_is_string(RuntimeValue v) {
    if (!HAS_HEADER(v)) return 0;
    HeapHeader *h = (HeapHeader *)DECODE_PTR(v);
    return (h && h->type == HEAP_STRING) ? 1 : 0;
}

RuntimeValue rt_value_is_array(RuntimeValue v) {
    if (!HAS_HEADER(v)) return 0;
    HeapHeader *h = (HeapHeader *)DECODE_PTR(v);
    return (h && h->type == HEAP_ARRAY) ? 1 : 0;
}

RuntimeValue rt_value_is_dict(RuntimeValue v) {
    if (!HAS_HEADER(v)) return 0;
    HeapHeader *h = (HeapHeader *)DECODE_PTR(v);
    return (h && h->type == HEAP_MAP) ? 1 : 0;
}

RuntimeValue rt_value_type(RuntimeValue v) {
    if (IS_NIL(v))   return rt_string_from_cstr("nil");
    if (rt_value_is_int(v))   return rt_string_from_cstr("int");
    if (IS_FLOAT(v)) return rt_string_from_cstr("float");
    if (HAS_HEADER(v)) {
        HeapHeader *h = (HeapHeader *)DECODE_PTR(v);
        if (h) {
            if (h->type == HEAP_STRING) return rt_string_from_cstr("string");
            if (h->type == HEAP_ARRAY)  return rt_string_from_cstr("array");
            if (h->type == HEAP_MAP)    return rt_string_from_cstr("map");
            if (h->type == HEAP_OBJECT) return rt_string_from_cstr("object");
        }
    }
    return rt_string_from_cstr("unknown");
}

RuntimeValue rt_value_string(RuntimeValue v) {
    return rt_value_to_string(v);
}

RuntimeValue rt_value_clone(RuntimeValue v) {
    /* Simple value clone — primitives are value types, heap objects shallow copy */
    if (!HAS_HEADER(v)) return v;
    HeapHeader *h = (HeapHeader *)DECODE_PTR(v);
    if (!h) return v;
    if (h->type == HEAP_STRING) {
        RuntimeString *s = (RuntimeString *)h;
        return rt_string_new((RuntimeValue)(uintptr_t)s->data, (RuntimeValue)s->len);
    }
    if (h->type == HEAP_ARRAY) {
        return rt_array_copy(v);
    }
    return v;
}

RuntimeValue rt_value_print(RuntimeValue v) {
    baremetal_print_tagged(v);
    return NIL_VALUE;
}

RuntimeValue rt_value_println(RuntimeValue v) {
    baremetal_print_tagged(v);
    serial_puts("\r\n");
    return NIL_VALUE;
}

RuntimeValue rt_value_eq(RuntimeValue a, RuntimeValue b) {
    return rt_native_eq(a, b);
}

/* The operators of baremetal_stubs.c under their other names. */
RuntimeValue rt_value_lt(RuntimeValue a, RuntimeValue b) { return rt_lt(a, b) == TRUE_VALUE; }
RuntimeValue rt_value_add(RuntimeValue a, RuntimeValue b) { return rt_add(a, b); }
RuntimeValue rt_value_sub(RuntimeValue a, RuntimeValue b) { return rt_sub(a, b); }
RuntimeValue rt_value_mul(RuntimeValue a, RuntimeValue b) { return rt_mul(a, b); }
RuntimeValue rt_value_div(RuntimeValue a, RuntimeValue b) { return rt_div(a, b); }

RuntimeValue rt_value_array_new(RuntimeValue cap) {
    return rt_array_new(cap);
}

RuntimeValue rt_value_to_ptr(RuntimeValue v) {
    if (IS_HEAP(v)) return (RuntimeValue)(uintptr_t)DECODE_PTR(v);
    return (RuntimeValue)v;
}

RuntimeValue rt_string_to_int_lenient(RuntimeValue value) {
    RuntimeString *s = _decode_str(value);
    if (!s) return ENCODE_INT(0);
    uint32_t i = 0;
    while (i < s->len) {
        char c = s->data[i];
        if (c != ' ' && c != '\t' && c != '\n' && c != '\r') break;
        i++;
    }
    int64_t sign = 1;
    if (i < s->len && s->data[i] == '-') {
        sign = -1;
        i++;
    } else if (i < s->len && s->data[i] == '+') {
        i++;
    }
    int64_t out = 0;
    while (i < s->len) {
        char c = s->data[i++];
        if (c < '0' || c > '9') break;
        out = (int64_t)((uint64_t)out * 10 + (uint64_t)(c - '0'));
    }
    return rt_value_int(sign < 0 ? (int64_t)(0 - (uint64_t)out) : out);
}

RuntimeValue kernel__scheduler__scheduler_types___scheduler_mapped_entry(
    RuntimeValue user_as,
    RuntimeValue file_bytes,
    RuntimeValue entry
) {
    (void)user_as;
    (void)file_bytes;
    return entry;
}

/* ---- rt_volatile_* (volatile memory access — essential for MMIO) ---- */

__attribute__((weak)) RuntimeValue rt_volatile_read_u8(RuntimeValue addr) {
    return (RuntimeValue)(uint64_t)*(volatile uint8_t *)(uintptr_t)(uint64_t)addr;
}

RuntimeValue rt_volatile_read_u16(RuntimeValue addr) {
    return (RuntimeValue)(uint64_t)*(volatile uint16_t *)(uintptr_t)(uint64_t)addr;
}

RuntimeValue rt_volatile_write_u8(RuntimeValue addr, RuntimeValue val) {
    *(volatile uint8_t *)(uintptr_t)(uint64_t)addr = (uint8_t)(uint64_t)val;
    return NIL_VALUE;
}

RuntimeValue rt_volatile_write_u16(RuntimeValue addr, RuntimeValue val) {
    *(volatile uint16_t *)(uintptr_t)(uint64_t)addr = (uint16_t)(uint64_t)val;
    return NIL_VALUE;
}

RuntimeValue rt_volatile_write_u32(RuntimeValue addr, RuntimeValue val) {
    *(volatile uint32_t *)(uintptr_t)(uint64_t)addr = (uint32_t)(uint64_t)val;
    return NIL_VALUE;
}

/* ---- rt_ptr_* (raw pointer read/write — for unsafe OS code) ----
 * `extern fn rt_ptr_read_i32(addr: i64, offset: i64) -> i32` and its siblings
 * pass and return RAW scalars, as on arm64 and hosted. Tagging the result and
 * untagging the value here stored value>>3 in memory: a round trip only lost
 * the low 3 bits, but framebuffer pixels, page-table reads and HDA DMA
 * descriptors were all wrong by a factor of 8. */


/* Had no definition: the desktop link bound it to a weak body returning 0. */
RuntimeValue rt_ptr_read_u8(RuntimeValue addr, RuntimeValue offset) {
    return (RuntimeValue)*(volatile uint8_t *)((uintptr_t)addr + (uintptr_t)offset);
}

RuntimeValue rt_ptr_read_i16(RuntimeValue addr, RuntimeValue offset) {
    return (RuntimeValue)(int64_t)*(volatile int16_t *)((uintptr_t)addr + (uintptr_t)offset);
}

RuntimeValue rt_ptr_read_i32(RuntimeValue addr, RuntimeValue offset) {
    return (RuntimeValue)(int64_t)*(volatile int32_t *)((uintptr_t)addr + (uintptr_t)offset);
}

RuntimeValue rt_ptr_read_i64(RuntimeValue addr, RuntimeValue offset) {
    return (RuntimeValue)*(volatile int64_t *)((uintptr_t)addr + (uintptr_t)offset);
}

RuntimeValue rt_ptr_write_i16(RuntimeValue addr, RuntimeValue offset, RuntimeValue value) {
    *(volatile int16_t *)((uintptr_t)addr + (uintptr_t)offset) = (int16_t)(int64_t)value;
    return NIL_VALUE;
}

RuntimeValue rt_ptr_write_i32(RuntimeValue addr, RuntimeValue offset, RuntimeValue value) {
    *(volatile int32_t *)((uintptr_t)addr + (uintptr_t)offset) = (int32_t)(int64_t)value;
    return NIL_VALUE;
}

RuntimeValue rt_ptr_write_i64(RuntimeValue addr, RuntimeValue offset, RuntimeValue value) {
    *(volatile int64_t *)((uintptr_t)addr + (uintptr_t)offset) = (int64_t)value;
    return NIL_VALUE;
}

RuntimeValue rt_ptr_to_value(RuntimeValue ptr) {
    return ENCODE_PTR((void *)(uintptr_t)ptr);
}

/* ---- rt_tuple_* (tuple as thin wrapper around array) ---- */

/* ---- rt_error_* (error constructors — return tagged enum or NIL) ---- */

RuntimeValue rt_error_throw(RuntimeValue msg) {
    serial_puts("RUNTIME ERROR: ");
    if (HAS_HEADER(msg)) {
        RuntimeString *s = _decode_str(msg);
        if (s) {
            for (uint32_t i = 0; i < s->len; i++) serial_putchar(s->data[i]);
        }
    }
    serial_puts("\r\n");
    /* On baremetal, errors are fatal — halt */
    for (;;) {
#if defined(__x86_64__) || defined(__i386__)
        __asm__ volatile("cli; hlt");
#endif
    }
    return NIL_VALUE;
}

RuntimeValue rt_error_division_by_zero(void) {
    return rt_error_throw(rt_string_from_cstr("division by zero"));
}

RuntimeValue rt_error_index_oob(RuntimeValue index) {
    (void)index;
    return rt_error_throw(rt_string_from_cstr("index out of bounds"));
}

RuntimeValue rt_error_type_mismatch(RuntimeValue expected, RuntimeValue got) {
    (void)expected; (void)got;
    return rt_error_throw(rt_string_from_cstr("type mismatch"));
}

RuntimeValue rt_error_arg_count(RuntimeValue expected, RuntimeValue got) {
    (void)expected; (void)got;
    return rt_error_throw(rt_string_from_cstr("wrong argument count"));
}

RuntimeValue rt_error_undefined_var(RuntimeValue name) {
    (void)name;
    return rt_error_throw(rt_string_from_cstr("undefined variable"));
}

RuntimeValue rt_error_semantic(RuntimeValue msg) {
    return rt_error_throw(msg);
}

/* ---- rt_math_* (hyperbolic trig — the only 3 missing from baremetal_stubs) ---- */
/* Approximations using exponential series since we have no libm on baremetal */

static double _exp_approx(double x) {
    /* exp(x) via Taylor series — 20 terms gives good precision for |x| < 20 */
    if (x > 700.0) return 1e308;  /* prevent overflow */
    if (x < -700.0) return 0.0;
    double result = 1.0;
    double term = 1.0;
    for (int i = 1; i <= 25; i++) {
        term *= x / (double)i;
        result += term;
    }
    return result;
}

RuntimeValue rt_math_sinh(RuntimeValue x_raw) {
    double x;
    __builtin_memcpy(&x, &x_raw, 8);
    double ep = _exp_approx(x);
    double em = _exp_approx(-x);
    double result = (ep - em) / 2.0;
    RuntimeValue r;
    __builtin_memcpy(&r, &result, 8);
    return r;
}

RuntimeValue rt_math_cosh(RuntimeValue x_raw) {
    double x;
    __builtin_memcpy(&x, &x_raw, 8);
    double ep = _exp_approx(x);
    double em = _exp_approx(-x);
    double result = (ep + em) / 2.0;
    RuntimeValue r;
    __builtin_memcpy(&r, &result, 8);
    return r;
}

RuntimeValue rt_math_tanh(RuntimeValue x_raw) {
    double x;
    __builtin_memcpy(&x, &x_raw, 8);
    double ep = _exp_approx(x);
    double em = _exp_approx(-x);
    double result = (ep - em) / (ep + em);
    RuntimeValue r;
    __builtin_memcpy(&r, &result, 8);
    return r;
}

/* ---- rt_object_field_* (struct field access by index) ---- */

RuntimeValue rt_object_field_get(RuntimeValue object, uint32_t idx) {
    if (!HAS_HEADER(object)) return NIL_VALUE;
    HeapHeader *h = (HeapHeader *)DECODE_PTR(object);
    if (!h || h->type != HEAP_OBJECT) return NIL_VALUE;
    /* Object layout: HeapHeader + uint32_t field_count + RuntimeValue fields[] */
    uint32_t *count_ptr = (uint32_t *)(h + 1);
    uint32_t count = *count_ptr;
    RuntimeValue *fields = (RuntimeValue *)(count_ptr + 1);
    /* Also handle alignment padding: fields may be at 8-byte boundary */
    if (idx >= count) return NIL_VALUE;
    return fields[idx];
}

RuntimeValue rt_object_field_set(RuntimeValue object, uint32_t idx, RuntimeValue value) {
    if (!HAS_HEADER(object)) return 0;
    HeapHeader *h = (HeapHeader *)DECODE_PTR(object);
    if (!h || h->type != HEAP_OBJECT) return 0;
    uint32_t *count_ptr = (uint32_t *)(h + 1);
    uint32_t count = *count_ptr;
    RuntimeValue *fields = (RuntimeValue *)(count_ptr + 1);
    if (idx >= count) return 0;
    fields[idx] = value;
    return 1;
}

RuntimeValue rt_field_set(RuntimeValue object, uint32_t idx, RuntimeValue value) {
    return rt_object_field_set(object, idx, value);
}

/* ---- rt_closure_* (first-class closures) ----
 *
 * PORT, not a new symbol. All four names are declared in
 * src/runtime/runtime.h:664-667 and defined for the hosted target in
 * src/runtime/runtime_native.c (rt_closure_new at :8042). The riscv64
 * freestanding sibling carries the same port at
 * examples/09_embedded/simple_os/arch/riscv64/boot/baremetal_runtime_core.inc.c:1317.
 *
 * Until now x86_64 had the three ACCESSORS but no allocator: baremetal_stubs.c
 * deliberately left `rt_closure_new` unresolved, so it bound to auto_stubs.c's
 * WEAK 8-argument `return NIL_VALUE` catch-all. The image linked clean and then
 * faulted at 0x080059f1 the moment a closure was called, because every closure
 * value was NIL and the indirect call went through a NULL func_ptr. That is the
 * mcp component row. A stub here is precisely the failure mode, so this is a
 * real allocator.
 *
 * PARAMETER WIDTHS ARE NOT FREE CHOICES — they are the codegen ABI, declared in
 * src/compiler_rust/compiler/src/codegen/runtime_sffi.rs:678-681:
 *   rt_closure_new         (I64, I32)      -> I64
 *   rt_closure_set_capture (I64, I32, I64) -> I8
 *   rt_closure_get_capture (I64, I32)      -> I64
 *   rt_closure_func_ptr    (I64)           -> I64
 * and matched by the Rust runtime (value/objects.rs:177,198,213,227), whose
 * index/count parameters are `u32`. The accessors below previously declared
 * those parameters as 64-bit RuntimeValue, which leaves the upper half of the
 * register undefined; the same defect trapped the riscv64 lane and is recorded
 * in that file's port comment.
 *
 * Differences from the hosted definition, and why each is correct here:
 *   * `rt_core_register_closure` is dropped: this runtime has no collector and
 *     never frees, so every closure is already immortal.
 *   * captures are filled with NIL_VALUE explicitly rather than relying on
 *     zeroing — NIL_VALUE is TAG_SPECIAL (0x3), not 0.
 *   * func_ptr is stored RAW (untagged): codegen passes and expects a bare code
 *     address, and tagging it would corrupt the indirect call.
 *
 * Layout is the one the pre-existing accessors already assumed, kept verbatim
 * so nothing that reads a closure has to change:
 *   HeapHeader | func_ptr i64 @+0 | capture_count u32 @+8 | pad | captures @+16
 */

typedef struct {
    HeapHeader   hdr;
    int64_t      func_ptr;
    uint32_t     capture_count;
    uint32_t     _pad;
    RuntimeValue captures[];
} RuntimeClosure;

_Static_assert(offsetof(RuntimeClosure, func_ptr) == sizeof(HeapHeader),
               "closure func_ptr must follow the header immediately");
_Static_assert(offsetof(RuntimeClosure, captures) == sizeof(HeapHeader) + 16,
               "closure captures must sit 16 bytes past the header: the accessors read them there");

/* Reject a handle that is not a closure rather than reading a foreign field. */
static RuntimeClosure *_as_closure(RuntimeValue value) {
    if (!HAS_HEADER(value)) return (RuntimeClosure *)0;
    RuntimeClosure *c = (RuntimeClosure *)DECODE_PTR(value);
    if (!c || c->hdr.type != HEAP_CLOSURE) return (RuntimeClosure *)0;
    return c;
}

RuntimeValue rt_closure_new(RuntimeValue func_ptr, uint32_t capture_count) {
    int64_t count = (int64_t)capture_count;
    if (!func_ptr || count < 0) return NIL_VALUE;
    /* Bounded like every other allocation in this file. */
    if (count > 4096) return NIL_VALUE;
    RuntimeClosure *c = (RuntimeClosure *)rt_object_alloc(
        sizeof(RuntimeClosure) + (size_t)count * sizeof(RuntimeValue));
    if (!c) return NIL_VALUE;
    runtime_heap_header_init(&c->hdr, HEAP_CLOSURE);
    c->hdr.size = (uint32_t)(sizeof(RuntimeClosure) + (size_t)count * sizeof(RuntimeValue));
    c->func_ptr = (int64_t)func_ptr;
    c->capture_count = (uint32_t)count;
    c->_pad = 0;
    for (int64_t i = 0; i < count; i++) c->captures[i] = NIL_VALUE;
    return ENCODE_PTR(c);
}

RuntimeValue rt_closure_func_ptr(RuntimeValue closure) {
    RuntimeClosure *c = _as_closure(closure);
    return c ? (RuntimeValue)c->func_ptr : 0;
}

RuntimeValue rt_closure_get_capture(RuntimeValue closure, uint32_t index) {
    RuntimeClosure *c = _as_closure(closure);
    if (!c || index >= c->capture_count) return NIL_VALUE;
    return c->captures[index];
}

/* Returns I8 per the codegen spec, not a tagged RuntimeValue. */
int8_t rt_closure_set_capture(RuntimeValue closure, uint32_t index, RuntimeValue value) {
    RuntimeClosure *c = _as_closure(closure);
    if (!c || index >= c->capture_count) return 0;
    c->captures[index] = value;
    return 1;
}

/* The compiler tells here what the entry of a closure does with boxed f64
 * values, so that a caller may free them early. Nothing is freed in this
 * runtime, so nothing is kept: 0 is "nothing known" (runtime_native.c). */
int64_t rt_closure_set_boundary_facts(RuntimeValue closure, int64_t facts) {
    (void)closure; (void)facts;
    return 0;
}

/* ---- rt_string_builder_* (loop string accumulation) ----
 *
 * PORT of hosted names (runtime.h:403-407, runtime_native.c), mirroring the
 * riscv64 freestanding port. Found by probe there, not by reading codegen:
 * `acc = acc + x` inside a loop does NOT lower to repeated rt_string_concat —
 * codegen rewrites it into a builder. x86_64 freestanding had none of these, so
 * every such call bound to auto_stubs.c's weak nil stub and every accumulated
 * string came back empty.
 *
 * rt_string_builder_push takes TWO arguments and the second is a tagged string
 * HANDLE, not a raw char* plus length (runtime.h:405). Getting that wrong is
 * what produced NUL bytes and a hang on riscv64.
 */

#define HEAP_STRING_BUILDER 13

typedef struct {
    HeapHeader hdr;
    uint32_t   len;
    uint32_t   cap;
    char      *data;
} RuntimeStringBuilder;

RuntimeValue rt_string_builder_new(void) {
    RuntimeStringBuilder *b = (RuntimeStringBuilder *)rt_object_alloc(sizeof(RuntimeStringBuilder));
    if (!b) return NIL_VALUE;
    /* DISTINCT heap type so a builder handle can never be read back as a
     * RuntimeString by rt_string_len / rt_string_data. */
    runtime_heap_header_init(&b->hdr, HEAP_STRING_BUILDER);
    b->hdr.size = (uint32_t)sizeof(RuntimeStringBuilder);
    b->len = 0;
    b->cap = 64;
    b->data = (char *)malloc(b->cap);
    if (!b->data) return NIL_VALUE;
    b->data[0] = 0;
    return ENCODE_PTR(b);
}

RuntimeValue rt_string_builder_len(RuntimeValue builder) {
    if (!HAS_HEADER(builder)) return 0;
    RuntimeStringBuilder *b = (RuntimeStringBuilder *)DECODE_PTR(builder);
    if (!b || b->hdr.type != HEAP_STRING_BUILDER) return 0;
    return (RuntimeValue)(int64_t)b->len;
}

RuntimeValue rt_string_builder_push(RuntimeValue builder, RuntimeValue string) {
    if (!HAS_HEADER(builder)) return builder;
    RuntimeStringBuilder *b = (RuntimeStringBuilder *)DECODE_PTR(builder);
    if (!b || b->hdr.type != HEAP_STRING_BUILDER) return builder;

    RuntimeString *s = HAS_HEADER(string) ? (RuntimeString *)DECODE_PTR(string) : (RuntimeString *)0;
    if (!s || s->hdr.type != HEAP_STRING) return builder;
    uint32_t add = (uint32_t)s->len;
    const char *src = s->data;
    if (add == 0) return builder;

    if (b->len + add + 1U > b->cap) {
        /* DOUBLE rather than reallocating per push: the freestanding heap does
         * not free, so per-append reallocation exhausts it. */
        uint32_t want = b->cap ? b->cap : 64U;
        while (want < b->len + add + 1U) want *= 2U;
        char *grown = (char *)malloc(want);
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

RuntimeValue rt_string_builder_finish(RuntimeValue builder) {
    if (!HAS_HEADER(builder)) return rt_string_new((RuntimeValue)(uintptr_t)"", 0);
    RuntimeStringBuilder *b = (RuntimeStringBuilder *)DECODE_PTR(builder);
    if (!b || b->hdr.type != HEAP_STRING_BUILDER) {
        return rt_string_new((RuntimeValue)(uintptr_t)"", 0);
    }
    return rt_string_new((RuntimeValue)(uintptr_t)b->data, (RuntimeValue)(int64_t)b->len);
}

/* ---- rt_generator_* (coroutine state machine) ---- */
/* Generator layout: HeapHeader + state(i64) + ctx(RV) + slot_count(u32) + slots[] */
#define HEAP_GENERATOR 8

typedef struct {
    HeapHeader   hdr;
    int64_t      state;
    RuntimeValue ctx;
    uint32_t     slot_count;
    uint32_t     _pad;
    RuntimeValue slots[];
} RuntimeGenerator;

RuntimeValue rt_generator_new(RuntimeValue slot_count) {
    uint32_t sc = (uint32_t)(int64_t)slot_count;
    RuntimeGenerator *g = (RuntimeGenerator *)rt_object_alloc(sizeof(RuntimeGenerator) + sc * sizeof(RuntimeValue));
    if (!g) return NIL_VALUE;
    runtime_heap_header_init(&g->hdr, HEAP_GENERATOR);
    g->hdr.size = (uint32_t)(sizeof(RuntimeGenerator) + sc * sizeof(RuntimeValue));
    g->state = 0;
    g->ctx = NIL_VALUE;
    g->slot_count = sc;
    g->_pad = 0;
    for (uint32_t i = 0; i < sc; i++) g->slots[i] = NIL_VALUE;
    return ENCODE_PTR(g);
}

static RuntimeGenerator *_decode_gen(RuntimeValue v) {
    if (!HAS_HEADER(v)) return (RuntimeGenerator *)0;
    RuntimeGenerator *g = (RuntimeGenerator *)DECODE_PTR(v);
    if (!g || g->hdr.type != HEAP_GENERATOR) return (RuntimeGenerator *)0;
    return g;
}

RuntimeValue rt_generator_get_state(RuntimeValue gen) {
    RuntimeGenerator *g = _decode_gen(gen);
    return g ? (RuntimeValue)g->state : -1;
}

RuntimeValue rt_generator_set_state(RuntimeValue gen, RuntimeValue state) {
    RuntimeGenerator *g = _decode_gen(gen);
    if (g) g->state = (int64_t)state;
    return NIL_VALUE;
}

RuntimeValue rt_generator_get_ctx(RuntimeValue gen) {
    RuntimeGenerator *g = _decode_gen(gen);
    return g ? g->ctx : NIL_VALUE;
}

RuntimeValue rt_generator_mark_done(RuntimeValue gen) {
    RuntimeGenerator *g = _decode_gen(gen);
    if (g) g->state = -1;
    return NIL_VALUE;
}

RuntimeValue rt_generator_load_slot(RuntimeValue gen, RuntimeValue index) {
    RuntimeGenerator *g = _decode_gen(gen);
    uint64_t i = (uint64_t)index;
    if (!g || i >= g->slot_count) return NIL_VALUE;
    return g->slots[i];
}

RuntimeValue rt_generator_store_slot(RuntimeValue gen, RuntimeValue index, RuntimeValue val) {
    RuntimeGenerator *g = _decode_gen(gen);
    uint64_t i = (uint64_t)index;
    if (!g || i >= g->slot_count) return NIL_VALUE;
    g->slots[i] = val;
    return NIL_VALUE;
}

RuntimeValue rt_generator_next(RuntimeValue gen) {
    /* The actual resumption is done by compiled code; this just checks state */
    RuntimeGenerator *g = _decode_gen(gen);
    if (!g || g->state == -1) return NIL_VALUE; /* done */
    return g->ctx;
}

/* ---- rt_async_* (coroutine-like async state machine) ---- */
/* Same layout as generator for simple baremetal async */

RuntimeValue rt_async_get_ctx(RuntimeValue future) {
    return rt_generator_get_ctx(future);
}

RuntimeValue rt_async_get_state(RuntimeValue future) {
    return rt_generator_get_state(future);
}

RuntimeValue rt_async_set_state(RuntimeValue future, RuntimeValue state) {
    return rt_generator_set_state(future, state);
}

RuntimeValue rt_async_mark_done(RuntimeValue future) {
    return rt_generator_mark_done(future);
}

/* These are no-ops on single-core baremetal — no real async scheduler */

/* ---- rt_atomic_* (shared freestanding slot owner) ---- */

typedef int64_t spl_i64;
typedef uint64_t spl_u64;
#include "../../../../../../src/runtime/startup/baremetal/atomic_slot_owner.inc.c"

RuntimeValue rt_atomic_int_new(RuntimeValue initial) {
    return (RuntimeValue)simpleos_atomic_core_new((spl_i64)initial);
}

RuntimeValue rt_atomic_int_load(RuntimeValue handle) {
    return (RuntimeValue)simpleos_atomic_core_load((spl_i64)handle);
}

RuntimeValue rt_atomic_int_store(RuntimeValue handle, RuntimeValue value) {
    simpleos_atomic_core_store((spl_i64)handle, (spl_i64)value);
    return NIL_VALUE;
}

RuntimeValue rt_atomic_int_swap(RuntimeValue handle, RuntimeValue value) {
    return (RuntimeValue)simpleos_atomic_core_swap((spl_i64)handle, (spl_i64)value);
}

RuntimeValue rt_atomic_int_compare_exchange(RuntimeValue handle, RuntimeValue current, RuntimeValue new_val) {
    return (RuntimeValue)simpleos_atomic_core_compare_exchange(
        (spl_i64)handle, (spl_i64)current, (spl_i64)new_val);
}

RuntimeValue rt_atomic_int_fetch_add(RuntimeValue handle, RuntimeValue value) {
    return (RuntimeValue)simpleos_atomic_core_fetch_add((spl_i64)handle, (spl_i64)value);
}

RuntimeValue rt_atomic_int_fetch_sub(RuntimeValue handle, RuntimeValue value) {
    return (RuntimeValue)simpleos_atomic_core_fetch_sub((spl_i64)handle, (spl_i64)value);
}

RuntimeValue rt_atomic_int_fetch_and(RuntimeValue handle, RuntimeValue value) {
    return (RuntimeValue)simpleos_atomic_core_fetch_and((spl_i64)handle, (spl_i64)value);
}

RuntimeValue rt_atomic_int_fetch_or(RuntimeValue handle, RuntimeValue value) {
    return (RuntimeValue)simpleos_atomic_core_fetch_or((spl_i64)handle, (spl_i64)value);
}

RuntimeValue rt_atomic_int_fetch_xor(RuntimeValue handle, RuntimeValue value) {
    return (RuntimeValue)simpleos_atomic_core_fetch_xor((spl_i64)handle, (spl_i64)value);
}

RuntimeValue rt_atomic_int_free(RuntimeValue handle) {
    simpleos_atomic_core_free((spl_i64)handle);
    return NIL_VALUE;
}

/* Atomic bool */
static RuntimeValue simpleos_atomic_bool_arg(RuntimeValue value) {
    if (value == TAGGED_BOOL_FALSE) return 0;
    if (value == TAGGED_BOOL_TRUE) return 1;
    return value ? 1 : 0;
}

RuntimeValue rt_atomic_bool_new(RuntimeValue initial) {
    return rt_atomic_int_new(simpleos_atomic_bool_arg(initial));
}

RuntimeValue rt_atomic_bool_load(RuntimeValue handle) {
    return rt_atomic_int_load(handle) ? 1 : 0;
}

RuntimeValue rt_atomic_bool_store(RuntimeValue handle, RuntimeValue value) {
    return rt_atomic_int_store(handle, simpleos_atomic_bool_arg(value));
}

RuntimeValue rt_atomic_bool_swap(RuntimeValue handle, RuntimeValue value) {
    return rt_atomic_int_swap(handle, simpleos_atomic_bool_arg(value)) ? 1 : 0;
}

RuntimeValue rt_atomic_bool_compare_exchange(RuntimeValue handle,
                                             RuntimeValue current,
                                             RuntimeValue new_value) {
    return rt_atomic_int_compare_exchange(handle,
        simpleos_atomic_bool_arg(current), simpleos_atomic_bool_arg(new_value));
}

RuntimeValue rt_atomic_bool_fetch_and(RuntimeValue handle, RuntimeValue value) {
    return rt_atomic_int_fetch_and(handle, simpleos_atomic_bool_arg(value)) ? 1 : 0;
}

RuntimeValue rt_atomic_bool_fetch_or(RuntimeValue handle, RuntimeValue value) {
    return rt_atomic_int_fetch_or(handle, simpleos_atomic_bool_arg(value)) ? 1 : 0;
}

RuntimeValue rt_atomic_bool_fetch_not(RuntimeValue handle) {
    return rt_atomic_int_fetch_xor(handle, 1) ? 1 : 0;
}

RuntimeValue rt_atomic_bool_free(RuntimeValue handle) {
    return rt_atomic_int_free(handle);
}

/* ---- rt_shared_* / rt_unique_* / rt_weak_* (smart pointers) ---- */
/* On baremetal single-core: shared = ref-counted wrapper, unique = just a box */

typedef struct {
    HeapHeader   hdr;
    uint32_t     ref_count;
    uint32_t     _pad;
    RuntimeValue value;
} SharedBox;

#define HEAP_SHARED 9
#define HEAP_UNIQUE 10
#define HEAP_WEAK   11

RuntimeValue rt_shared_new(RuntimeValue value) {
    SharedBox *b = (SharedBox *)rt_object_alloc(sizeof(SharedBox));
    if (!b) return NIL_VALUE;
    runtime_heap_header_init(&b->hdr, HEAP_SHARED);
    b->hdr.size = (uint32_t)sizeof(SharedBox);
    b->ref_count = 1;
    b->_pad = 0;
    b->value = value;
    return ENCODE_PTR(b);
}

RuntimeValue rt_shared_get(RuntimeValue shared) {
    if (!HAS_HEADER(shared)) return NIL_VALUE;
    SharedBox *b = (SharedBox *)DECODE_PTR(shared);
    if (!b || b->hdr.type != HEAP_SHARED) return NIL_VALUE;
    return b->value;
}

RuntimeValue rt_shared_clone(RuntimeValue shared) {
    if (!HAS_HEADER(shared)) return shared;
    SharedBox *b = (SharedBox *)DECODE_PTR(shared);
    if (!b || b->hdr.type != HEAP_SHARED) return shared;
    b->ref_count++;
    return shared;
}

RuntimeValue rt_shared_ref_count(RuntimeValue shared) {
    if (!HAS_HEADER(shared)) return ENCODE_INT(0);
    SharedBox *b = (SharedBox *)DECODE_PTR(shared);
    if (!b || b->hdr.type != HEAP_SHARED) return ENCODE_INT(0);
    return ENCODE_INT((int64_t)b->ref_count);
}

RuntimeValue rt_shared_release(RuntimeValue shared) {
    if (!HAS_HEADER(shared)) return NIL_VALUE;
    SharedBox *b = (SharedBox *)DECODE_PTR(shared);
    if (!b || b->hdr.type != HEAP_SHARED) return NIL_VALUE;
    if (b->ref_count > 0) b->ref_count--;
    return NIL_VALUE;
}

RuntimeValue rt_shared_downgrade(RuntimeValue shared) {
    /* Create a weak reference — on baremetal, just store the pointer */
    if (!HAS_HEADER(shared)) return NIL_VALUE;
    SharedBox *b = (SharedBox *)DECODE_PTR(shared);
    if (!b || b->hdr.type != HEAP_SHARED) return NIL_VALUE;
    /* Store the SharedBox pointer as a "weak" ref */
    SharedBox *w = (SharedBox *)rt_object_alloc(sizeof(SharedBox));
    if (!w) return NIL_VALUE;
    runtime_heap_header_init(&w->hdr, HEAP_WEAK);
    w->hdr.size = (uint32_t)sizeof(SharedBox);
    w->ref_count = 0;
    w->value = shared; /* store original shared ref */
    return ENCODE_PTR(w);
}

RuntimeValue rt_unique_new(RuntimeValue value) {
    SharedBox *b = (SharedBox *)rt_object_alloc(sizeof(SharedBox));
    if (!b) return NIL_VALUE;
    runtime_heap_header_init(&b->hdr, HEAP_UNIQUE);
    b->hdr.size = (uint32_t)sizeof(SharedBox);
    b->ref_count = 1;
    b->value = value;
    return ENCODE_PTR(b);
}

RuntimeValue rt_unique_get(RuntimeValue unique) {
    if (!HAS_HEADER(unique)) return NIL_VALUE;
    SharedBox *b = (SharedBox *)DECODE_PTR(unique);
    if (!b || b->hdr.type != HEAP_UNIQUE) return NIL_VALUE;
    return b->value;
}

RuntimeValue rt_unique_set(RuntimeValue unique, RuntimeValue value) {
    if (!HAS_HEADER(unique)) return NIL_VALUE;
    SharedBox *b = (SharedBox *)DECODE_PTR(unique);
    if (!b || b->hdr.type != HEAP_UNIQUE) return NIL_VALUE;
    b->value = value;
    return NIL_VALUE;
}

RuntimeValue rt_weak_new(RuntimeValue shared_value, RuntimeValue shared_addr) {
    (void)shared_addr;
    return rt_shared_downgrade(shared_value);
}

RuntimeValue rt_weak_upgrade(RuntimeValue weak) {
    if (!HAS_HEADER(weak)) return NIL_VALUE;
    SharedBox *w = (SharedBox *)DECODE_PTR(weak);
    if (!w || w->hdr.type != HEAP_WEAK) return NIL_VALUE;
    return w->value;
}

RuntimeValue rt_weak_is_valid(RuntimeValue weak) {
    if (!HAS_HEADER(weak)) return 0;
    SharedBox *w = (SharedBox *)DECODE_PTR(weak);
    if (!w || w->hdr.type != HEAP_WEAK) return 0;
    return !IS_NIL(w->value) ? 1 : 0;
}

/* ---- rt_rwlock_* (single-core: no real locking needed) ---- */

RuntimeValue rt_rwlock_new(RuntimeValue initial) {
    /* Just box the value */
    return rt_shared_new(initial);
}

RuntimeValue rt_rwlock_read(RuntimeValue lock) {
    return rt_shared_get(lock);
}

RuntimeValue rt_rwlock_write(RuntimeValue lock) {
    return rt_shared_get(lock);
}

RuntimeValue rt_rwlock_set(RuntimeValue lock, RuntimeValue value) {
    if (!HAS_HEADER(lock)) return NIL_VALUE;
    SharedBox *b = (SharedBox *)DECODE_PTR(lock);
    if (!b || b->hdr.type != HEAP_SHARED) return NIL_VALUE;
    b->value = value;
    return NIL_VALUE;
}

RuntimeValue rt_rwlock_try_read(RuntimeValue lock) {
    return rt_shared_get(lock);
}

RuntimeValue rt_rwlock_try_write(RuntimeValue lock) {
    return rt_shared_get(lock);
}

/* ---- rt_future_* (promise/future — single-core stub) ---- */

typedef struct {
    HeapHeader   hdr;
    int64_t      state; /* 0=pending, 1=resolved, 2=rejected */
    RuntimeValue result;
} RuntimeFuture;

#define HEAP_FUTURE 12

RuntimeValue rt_future_new(void) {
    RuntimeFuture *f = (RuntimeFuture *)rt_object_alloc(sizeof(RuntimeFuture));
    if (!f) return NIL_VALUE;
    runtime_heap_header_init(&f->hdr, HEAP_FUTURE);
    f->hdr.size = (uint32_t)sizeof(RuntimeFuture);
    f->state = 0;
    f->result = NIL_VALUE;
    return ENCODE_PTR(f);
}

RuntimeValue rt_future_resolve(RuntimeValue future, RuntimeValue value) {
    if (!HAS_HEADER(future)) return NIL_VALUE;
    RuntimeFuture *f = (RuntimeFuture *)DECODE_PTR(future);
    if (!f || f->hdr.type != HEAP_FUTURE) return NIL_VALUE;
    f->state = 1;
    f->result = value;
    return NIL_VALUE;
}

RuntimeValue rt_future_reject(RuntimeValue future, RuntimeValue error) {
    if (!HAS_HEADER(future)) return NIL_VALUE;
    RuntimeFuture *f = (RuntimeFuture *)DECODE_PTR(future);
    if (!f || f->hdr.type != HEAP_FUTURE) return NIL_VALUE;
    f->state = 2;
    f->result = error;
    return NIL_VALUE;
}

RuntimeValue rt_future_is_ready(RuntimeValue future) {
    if (!HAS_HEADER(future)) return 0;
    RuntimeFuture *f = (RuntimeFuture *)DECODE_PTR(future);
    if (!f || f->hdr.type != HEAP_FUTURE) return 0;
    return f->state != 0 ? 1 : 0;
}

RuntimeValue rt_future_get_result(RuntimeValue future) {
    if (!HAS_HEADER(future)) return NIL_VALUE;
    RuntimeFuture *f = (RuntimeFuture *)DECODE_PTR(future);
    if (!f || f->hdr.type != HEAP_FUTURE) return NIL_VALUE;
    return f->result;
}

RuntimeValue rt_future_await(RuntimeValue future) {
    /* Synchronous on baremetal */
    return rt_future_get_result(future);
}

/* ---- rt_random_* (seedable xorshift64 PRNG, never for secrets) ---- */

extern int64_t rt_rdrand(void);
static uint64_t _prng_state = 0;    /* 0: not seeded yet */

RuntimeValue rt_random_seed(RuntimeValue seed) {
    _prng_state = (uint64_t)seed;
    if (_prng_state == 0) _prng_state = 1;
    return NIL_VALUE;
}

RuntimeValue rt_random_getstate(void) {
    if (_prng_state == 0) _prng_state = (uint64_t)rt_rdrand();
    return (RuntimeValue)(int64_t)_prng_state;
}

RuntimeValue rt_random_setstate(RuntimeValue state) {
    _prng_state = (uint64_t)(int64_t)state;
    if (_prng_state == 0) _prng_state = 1;
    return NIL_VALUE;
}

static uint64_t _prng_next(void) {
    if (_prng_state == 0) _prng_state = (uint64_t)rt_rdrand();
    uint64_t x = _prng_state;
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    _prng_state = x;
    return x;
}

RuntimeValue rt_random_random(void) {
    /* Return double in [0, 1) as raw bits */
    uint64_t r = _prng_next();
    double d = (double)(r >> 11) / (double)(1ULL << 53);
    RuntimeValue rv;
    __builtin_memcpy(&rv, &d, 8);
    return rv;
}

RuntimeValue rt_random_randint(RuntimeValue min, RuntimeValue max) {
    int64_t lo = (int64_t)min;
    int64_t hi = (int64_t)max;
    if (lo >= hi) return rt_value_int(lo);
    uint64_t range = (uint64_t)hi - (uint64_t)lo;
    uint64_t r = _prng_next() % range;
    return rt_value_int((int64_t)((uint64_t)lo + r));
}

/* `length` random bytes as 2*length lowercase hex digits, or NIL. Callers use it
 * for tokens and salts, so it draws from the entropy source, not the PRNG. */
extern int simpleos_entropy_read(uint8_t *out, uint64_t count);
RuntimeValue rt_random_hex(RuntimeValue len_rv) {
    static const char hex[] = "0123456789abcdef";
    int64_t len = (int64_t)len_rv;
    if (len <= 0 || len > (1 << 20)) return NIL_VALUE;
    uint8_t *raw = (uint8_t *)malloc((size_t)len + 1);
    char *text = (char *)malloc((size_t)len * 2 + 1);
    RuntimeValue result = NIL_VALUE;
    if (raw && text && simpleos_entropy_read(raw, (uint64_t)len)) {
        for (int64_t i = 0; i < len; i++) {
            text[i * 2] = hex[raw[i] >> 4];
            text[i * 2 + 1] = hex[raw[i] & 0xF];
            ((volatile uint8_t *)raw)[i] = 0;
        }
        text[len * 2] = 0;
        result = rt_string_from_cstr(text);
    }
    if (raw) {
        volatile uint8_t *rp = (volatile uint8_t *)raw;
        for (int64_t i = 0; i <= len; i++) rp[i] = 0;
    }
    if (text) {
        volatile uint8_t *tp = (volatile uint8_t *)text;
        for (int64_t i = 0; i <= len * 2; i++) tp[i] = 0;
    }
    free(raw);
    free(text);
    return result;
}

/* ---- rt_rdrand (x86 hardware random) ---- */

/* ---- rt_memory_barrier (full memory fence) ---- */

/* the kernel starts one CPU */
RuntimeValue rt_cpu_count(void) { return ENCODE_INT(1); }

/* ---- rt_platform_name ---- */

RuntimeValue rt_platform_name(void) {
    return rt_string_from_cstr("x86_64-baremetal-simpleos");
}

/* ---- rt_method_not_found / rt_contains ---- */

RuntimeValue rt_method_not_found(RuntimeValue name) {
    serial_puts("FATAL: method not found: ");
    RuntimeString *s = _decode_str(name);
    if (s) for (uint32_t i = 0; i < s->len; i++) serial_putchar(s->data[i]);
    serial_puts("\r\n");
    for (;;) {
#if defined(__x86_64__)
        __asm__ volatile("cli; hlt");
#endif
    }
    return NIL_VALUE;
}

extern int64_t rt_map_has(RuntimeValue map, RuntimeValue key);

RuntimeValue rt_contains(RuntimeValue haystack, RuntimeValue needle) {
    if (rt_map_has(haystack, needle)) return 1;
    /* Array contains check */
    if (_decode_arr(haystack)) return rt_array_contains(haystack, needle);
    /* String contains check */
    RuntimeString *s = _decode_str(haystack);
    RuntimeString *n = _decode_str(needle);
    if (s && n) {
        if (n->len == 0) return 1;
        if (n->len > s->len) return 0;
        for (uint32_t i = 0; i <= s->len - n->len; i++) {
            uint32_t j;
            for (j = 0; j < n->len; j++) {
                if (s->data[i + j] != n->data[j]) break;
            }
            if (j == n->len) return 1;
        }
    }
    return 0;
}

RuntimeValue rt_range(RuntimeValue start, RuntimeValue end) {
    int64_t s = rt_value_as_int(start);
    int64_t e = rt_value_as_int(end);
    RuntimeValue arr = rt_array_new(ENCODE_INT(e > s ? e - s : 0));
    for (int64_t i = s; i < e; i++) {
        rt_array_push(arr, rt_value_int(i));
    }
    return arr;
}

static int64_t _rv_to_index(RuntimeValue v) {
    /* Cranelift bare-metal slice lowering passes raw indices, not boxed ints. */
    return (int64_t)v;
}

/* Bounds count from the end when negative, as in the hosted runtime. A slice of
 * a packed [u8] is packed: compiled byte code reads it as raw bytes. */
RuntimeValue rt_slice(RuntimeValue collection, RuntimeValue start, RuntimeValue end, RuntimeValue step) {
    int64_t s = _rv_to_index(start);
    int64_t e = _rv_to_index(end);
    int64_t stride = _rv_to_index(step);
    if (stride == 0) return NIL_VALUE;

    RuntimeArray *a = _decode_arr(collection);
    if (a) {
        int64_t len = (int64_t)a->len;
        if (s < 0) s += len;
        if (e < 0) e += len;
        if (s < 0) s = 0;
        if (s > len) s = len;
        if (e < 0) e = 0;
        if (e > len) e = len;
        int64_t count = 0;
        if (stride > 0 && s < e) count = (e - s - 1) / stride + 1;
        if (stride < 0 && s > e) count = (s - e - 1) / -stride + 1;
        int packed = (a->hdr.gc_flags & BAREMETAL_GC_BYTE_PACKED) != 0;
        RuntimeValue result = packed ? rt_bytes_alloc_packed_cap(ENCODE_INT(count))
                            : a->hdr.gc_flags & BAREMETAL_GC_WORDS_PACKED ? rt_array_new_with_cap_u64(count)
                                     : rt_array_new(ENCODE_INT(count));
        if (stride == 1 && simpleos_array_append_block(result, collection, (uint64_t)s, (uint64_t)count)) return result;
        for (int64_t i = s; count > 0; count--, i += stride)
            if (i < len && a->hdr.gc_flags & BAREMETAL_GC_WORDS_PACKED) rt_typed_words_u64_push(result, a->items[i]);
            else rt_array_push(result, i < len ? runtime_array_element(a, (uint64_t)i) : NIL_VALUE);
        return result;
    }

    if (stride != 1) return _decode_str(collection) ? rt_string_from_cstr("") : NIL_VALUE;
    return rt_slice_text_bytes(collection, start, end, step);
}

/* `s.substring(a, b)`: byte offsets, clamped, never counted from the end. */
RuntimeValue rt_slice_text_bytes(RuntimeValue value, int64_t start, int64_t end, int64_t step) {
    RuntimeString *str = _decode_str(value);
    if (!str) return _decode_arr(value) ? rt_slice(value, start, end, step) : NIL_VALUE;
    int64_t len = (int64_t)str->len;
    int64_t finish = end < 0 ? 0 : (end > len ? len : end);
    int64_t begin = start < 0 ? 0 : (start > finish ? finish : start);
    if (step != 1) finish = begin;
    return rt_string_new((RuntimeValue)(uintptr_t)(str->data + begin), (RuntimeValue)(finish - begin));
}

RuntimeValue rt_string_slice_fresh(RuntimeValue value, int64_t start, int64_t end, int64_t step) {
    return rt_slice_text_bytes(value, start, end, step);
}

/* ---- Miscellaneous genuinely useful ---- */

/* Standalone extras fallback; the bare-metal boot owner is strong. */
__attribute__((weak)) RuntimeValue rt_char_from_code(RuntimeValue code) {
    int64_t c = (int64_t)code;
    if (c < 0 || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF))
        return rt_string_from_cstr("");
    char buf[5] = { 0, 0, 0, 0, 0 };
    RuntimeValue len = 1;
    if (c < 0x80) {
        buf[0] = (char)c;
    } else if (c < 0x800) {
        len = 2;
        buf[0] = (char)(0xC0 | (c >> 6));
        buf[1] = (char)(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
        len = 3;
        buf[0] = (char)(0xE0 | (c >> 12));
        buf[1] = (char)(0x80 | ((c >> 6) & 0x3F));
        buf[2] = (char)(0x80 | (c & 0x3F));
    } else {
        len = 4;
        buf[0] = (char)(0xF0 | (c >> 18));
        buf[1] = (char)(0x80 | ((c >> 12) & 0x3F));
        buf[2] = (char)(0x80 | ((c >> 6) & 0x3F));
        buf[3] = (char)(0x80 | (c & 0x3F));
    }
    return rt_string_new((RuntimeValue)(uintptr_t)buf, len);
}

RuntimeValue rt_str_hash(RuntimeValue str) {
    RuntimeString *s = _decode_str(str);
    if (!s) return ENCODE_INT(0);
    /* FNV-1a hash */
    uint64_t h = 0xcbf29ce484222325ULL;
    for (uint32_t i = 0; i < s->len; i++) {
        h ^= (uint64_t)(unsigned char)s->data[i];
        h *= 0x100000001b3ULL;
    }
    return simpleos_word_value(h);
}

RuntimeValue rt_text_byte_len(RuntimeValue str) {
    RuntimeString *s = _decode_str(str);
    return s ? ENCODE_INT((int64_t)s->len) : ENCODE_INT(0);
}

extern int simpleos_decode_str_view(RuntimeValue v, const char **out_ptr, uint32_t *out_len);

RuntimeValue rt_text_to_bytes(RuntimeValue str) {
    const char *p = (const char *)0;
    uint32_t len = 0;
    if (!simpleos_decode_str_view(str, &p, &len)) return rt_array_new(ENCODE_INT(0));
    RuntimeValue arr = rt_array_new(ENCODE_INT(len));
    for (uint32_t i = 0; i < len; i++) {
        rt_array_push(arr, ENCODE_INT((int64_t)(unsigned char)p[i]));
    }
    return arr;
}

RuntimeValue rt_bytes_from_raw(RuntimeValue ptr, RuntimeValue len) {
    uint8_t *p = (uint8_t *)(uintptr_t)ptr;
    int64_t n = (int64_t)len;
    if (!p || n <= 0) return rt_array_new(ENCODE_INT(0));
    RuntimeValue arr = rt_array_new(ENCODE_INT(n));
    for (int64_t i = 0; i < n; i++) {
        rt_array_push(arr, ENCODE_INT((int64_t)p[i]));
    }
    return arr;
}

RuntimeValue rt_bytes_to_text(RuntimeValue arr_rv) {
    RuntimeArray *a = _decode_arr(arr_rv);
    if (!a || a->len == 0) return rt_string_from_cstr("");
    RuntimeString *s = (RuntimeString *)rt_object_alloc(sizeof(RuntimeString) + a->len + 1);
    if (!s) return NIL_VALUE;
    runtime_heap_header_init(&s->hdr, HEAP_STRING);
    s->hdr.size = (uint32_t)(sizeof(RuntimeString) + a->len + 1);
    s->len = a->len;
    for (uint32_t i = 0; i < a->len; i++) {
        s->data[i] = (char)(int64_t)rt_value_as_int(runtime_array_element(a, (uint64_t)i));
    }
    s->data[a->len] = '\0';
    return ENCODE_PTR(s);
}

RuntimeValue rt_uuid_v4(void) {
    uint8_t raw[16];
    if (!simpleos_entropy_read(raw, sizeof(raw))) return NIL_VALUE;
    static const char hex[] = "0123456789abcdef";
    /* 8-4-4-4-12 format */
    char buf[37];
    int pos = 0;
    for (int i = 0; i < 32; i++) {
        if (i == 8 || i == 12 || i == 16 || i == 20) buf[pos++] = '-';
        buf[pos++] = hex[(raw[i / 2] >> ((i & 1) * 4)) & 0xF];
    }
    buf[pos] = '\0';
    /* Fix version (4) and variant (8/9/a/b) */
    buf[14] = '4';
    buf[19] = hex[8 + (raw[8] & 0x3)];
    return rt_string_from_cstr(buf);
}

RuntimeValue rt_list_dir_recursive(RuntimeValue path) {
    (void)path;
    /* No filesystem on baremetal — return empty array */
    return rt_array_new(ENCODE_INT(0));
}

RuntimeValue rt_sleep_secs(RuntimeValue secs) {
    /* Busy-wait delay on baremetal — very approximate */
    int64_t s = rt_value_as_int(secs);
    for (int64_t i = 0; i < s * 100000000LL; i++) {
        __asm__ volatile("" ::: "memory");
    }
    return NIL_VALUE;
}

RuntimeValue rt_wait(RuntimeValue ms) {
    int64_t millis = rt_value_as_int(ms);
    for (int64_t i = 0; i < millis * 100000LL; i++) {
        __asm__ volatile("" ::: "memory");
    }
    return NIL_VALUE;
}

/* ---- rt_time_* (TSC-based approximation, no real RTC on baremetal) ---- */

#if defined(__x86_64__)
static inline uint64_t _rdtsc(void) {
    uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}
#else
static inline uint64_t _rdtsc(void) { return 0; }
#endif

static uint64_t _boot_tsc = 0;

RuntimeValue rt_time_now(void) {
    if (_boot_tsc == 0) _boot_tsc = _rdtsc();
    uint64_t elapsed = _rdtsc() - _boot_tsc;
    /* Approximate: assume ~2 GHz TSC */
    return ENCODE_INT((int64_t)(elapsed / 2000000));
}

RuntimeValue rt_time_ms(void) {
    return rt_time_now();
}

RuntimeValue rt_time_millis(void) {
    return rt_time_now();
}

RuntimeValue rt_time_now_micros(void) {
    if (_boot_tsc == 0) _boot_tsc = _rdtsc();
    uint64_t elapsed = _rdtsc() - _boot_tsc;
    return ENCODE_INT((int64_t)(elapsed / 2000));
}

RuntimeValue rt_time_now_unix_millis(void) {
    return rt_time_now();
}

RuntimeValue rt_time_now_iso(void) {
    return rt_string_from_cstr("1970-01-01T00:00:00Z");
}

RuntimeValue rt_timestamp_to_iso(RuntimeValue ts) { (void)ts; return rt_string_from_cstr("1970-01-01T00:00:00Z"); }
RuntimeValue rt_timestamp_to_string(RuntimeValue ts) { (void)ts; return rt_string_from_cstr("1970-01-01T00:00:00Z"); }
RuntimeValue rt_timestamp_diff_seconds(RuntimeValue a, RuntimeValue b) { return rt_sub(a, b); }

/* ---- rt_hash_* (crypto hashes — stub on baremetal, FNV for basic hashing) ---- */

RuntimeValue rt_hash_text(RuntimeValue str) {
    return rt_str_hash(str);
}

/* ---- rt_debug_* (debugger hooks — all no-ops on baremetal) ---- */

RuntimeValue rt_debug_stack_trace(void) { return rt_array_new(ENCODE_INT(0)); }
RuntimeValue rt_debug_current_file(void) { return rt_string_from_cstr(""); }
RuntimeValue rt_debug_locals(void) { return rt_array_new(ENCODE_INT(0)); }
RuntimeValue rt_debug_globals(void) { return rt_array_new(ENCODE_INT(0)); }

/* ---- rt_is_* predicates (misc) ---- */

/* ---- rt_fault_* (execution limits — no-ops on baremetal) ---- */

/* ---- rt_gc_* ---- */

RuntimeValue rt_gc_malloc(RuntimeValue size) { return (RuntimeValue)(uintptr_t)malloc((size_t)size); }

/* ---- rt_get_* / rt_set_* / misc CLI ---- */

RuntimeValue rt_get_args(void) { return rt_array_new(ENCODE_INT(0)); }
RuntimeValue rt_hostname(void) { return rt_string_from_cstr("simpleos"); }

/* A function that this kernel does not have is not defined here either: the
 * link then fails with its name. A stand-in that answers nil or 0 passes for
 * success, and x86_64_image.shs refuses it. */

/* --- std.sys.args FFI: present-but-empty on SimpleOS until Phase 2 wires
 * argv through syscall 13. Returning 0 / "" / [] keeps std.sys.args.args()
 * callable from baremetal code without unresolved-symbol link errors.
 * Signatures match the Simple-side extern declarations at
 *   src/compiler_rust/lib/std/src/sys/args.spl:6-8
 *   rt_args_count() -> i32       (raw i32, not RuntimeValue)
 *   rt_args_get(i32) -> text     (raw i32 index, heap-tagged text)
 *   rt_args_all()  -> List<text> (heap-tagged array). */
extern RuntimeValue rt_array_new(RuntimeValue cap_val);
extern RuntimeValue rt_string_from_cstr(const char *cstr);
int32_t       rt_args_count(void)             { return 0; }
RuntimeValue  rt_args_get(int32_t index)      { (void)index; return rt_string_from_cstr(""); }
RuntimeValue  rt_args_all(void)               { return rt_array_new((RuntimeValue)0); }

/* --- Host CLI (process management, env, paths) --- */

/* CLI handle-based I/O (52 functions from rt_cli_handle_* and rt_cli_run_*) */

/* --- Host env/set --- */

/* --- Host file I/O --- */
/* rt_file_exists: codegen lowers every Simple call to (ptr, len) (text_arg_indices),
 * so a Simple @export("C") named rt_file_exists cannot be ABI-correct. Bridge the
 * raw pair to the kernel VFS via a weak, non-rt Simple export; kernels that do not
 * provide it keep the old "absent" answer. */
extern int64_t simpleos_vfs_file_exists_text(RuntimeValue path) __attribute__((weak));
_Bool rt_file_exists(const uint8_t *path_ptr, uint64_t path_len) {
    if (!simpleos_vfs_file_exists_text || !path_ptr || path_len == 0) return 0;
    RuntimeValue s = rt_string_new((RuntimeValue)(uintptr_t)path_ptr, (RuntimeValue)path_len);
    return simpleos_vfs_file_exists_text(s) != 0;
}

/* --- Host I/O (io_*, epoll, terminal, stdin/out) --- */

/* rt_stdout_write / rt_stderr_write — emit Simple-string bytes to the
 * COM1 serial port. On SimpleOS the UART is the shared stdout/stderr
 * sink (no tty/pty layer yet); both names route to the same physical
 * path. This replaces the old NOP1 stubs so std.io.Stdout / std.io.Stderr
 * and host/sys_simple.rt_stdout_write callers actually produce output. */
static RuntimeValue rt_serial_write_value(RuntimeValue data) {
    if (HAS_HEADER(data)) {
        HeapHeader *h = (HeapHeader *)DECODE_PTR(data);
        if (h && h->type == HEAP_STRING) {
            RuntimeString *s = (RuntimeString *)h;
            if (s->len < 0x100000) {
                for (uint32_t i = 0; i < s->len; i++) serial_putchar(s->data[i]);
                return ENCODE_INT((int64_t)s->len);
            }
        }
    }
    return ENCODE_INT(0);
}
__attribute__((weak)) RuntimeValue rt_stdout_write(RuntimeValue data) { return rt_serial_write_value(data); }
__attribute__((weak)) RuntimeValue rt_stdout_flush(RuntimeValue a) { (void)a; return NIL_VALUE; }
__attribute__((weak)) RuntimeValue rt_stderr_write(RuntimeValue data) { return rt_serial_write_value(data); }
__attribute__((weak)) RuntimeValue rt_stderr_flush(RuntimeValue a) { (void)a; return NIL_VALUE; }

/* --- Host path operations --- */

/* --- Host process --- */

/* --- Host concurrency (actors, channels, threads, barriers, mutexes) --- */

/* --- Host async I/O --- */

/* --- Host async executor --- */

/* --- Host testing (BDD, coverage, contracts, hooks) --- */

/* --- Host network (HTTP, TCP, TLS, FTP, SSH, SFTP, WebSocket) --- */

/* --- Host database (SQLite) --- */

/* --- Host regex --- */

/* --- Host debug tools (perf, ptrace, DWARF) --- */

/* --- Host GUI/graphics (lyon, font, image) --- */

/* --- Host multimedia (SDL2, gamepad, audio) --- */

/* --- Host GPU (CUDA, Vulkan, Metal, OpenCL/oneAPI, ROCm, SIMD/vec) --- */

/* Vulkan — all 63 stubs */

/* VK command-level stubs */

/* Metal stubs */

/* GPU general */

/* oneAPI/ROCm */

/* SIMD/vec stubs */

/* --- Host ML (PyTorch/Torch) --- all 76 stubs */

/* --- Host physics (rapier2d) --- all 50 stubs */

/* --- Host compiler tools (AST, Cranelift, etc.) --- all 105 stubs */

/* Cranelift — all 67 stubs */

/* --- Host tooling (cargo, i18n, package, SDN, etc.) --- */

/* --- Host compress (gzip, tar, zip, deflate) --- */

/* --- Host FFI --- */

/* --- Host crypto --- */

/* --- AOP --- */

/* --- Settlement / store / compiler --- */

/* --- Driver (GPU dispatching) --- */

/* ARM32 — 28 functions */

/* ARM64 — 25 functions */

/* RISC-V 32 — 17 functions */

RuntimeValue generate_css(void) { return rt_string_from_cstr(""); }

RuntimeValue rt_arm_array_empty_exact(void) { return rt_array_new(ENCODE_INT(0)); }
RuntimeValue rt_arm_array_slice_bytes(void) { return rt_array_new(ENCODE_INT(0)); }
/* [u8] builders must honor the native packed contract (BYTE_PACKED flag,
 * 1 byte/element). Builders live in baremetal_stubs.c next to the layout. */
extern RuntimeValue rt_bytes_alloc_packed_empty(void);
extern RuntimeValue rt_bytes_alloc_packed(RuntimeValue len_val);
extern RuntimeValue rt_bytes_alloc_packed_cap(RuntimeValue cap_val);
/* HONOUR the capacity. This used to be `(void)capacity;` -- see the comment on
 * rt_bytes_alloc_packed_cap in baremetal_stubs.c: discarding it forced every
 * exactly-pre-sized caller through rt_array_push_handle's doubling growth, and
 * because free() is a no-op on the bump heap each doubling leaked its old
 * buffer. Falls back to the previous empty-array behaviour for a non-positive
 * or out-of-range request. */
RuntimeValue rt_byte_array_new(RuntimeValue capacity) {
    /* Simple passes the extern i64 RAW. rt_bytes_alloc_packed_cap sniffs a
     * zero low tag as ENCODE_INT, so a multiple-of-8 capacity (25125512) was
     * shifted to cap/8 and the buffer regrew by doubling. Encode explicitly. */
    int64_t raw = (int64_t)capacity;
    if (raw < 0 || raw > 0x4000000LL) return rt_bytes_alloc_packed_empty();
    RuntimeValue rv = rt_bytes_alloc_packed_cap(ENCODE_INT(raw));
    if (rv == (RuntimeValue)3 /* NIL */) return rt_bytes_alloc_packed_empty();
    return rv;
}
RuntimeValue rt_bytes_alloc(int64_t size) { return rt_bytes_alloc_packed(ENCODE_INT(size)); }
/* Typed element access on [u8] and [u32]. Arguments and results are raw
 * integers; an array holds raw bytes when packed and tagged slots otherwise. */
static uint64_t _typed_le(RuntimeValue array, int64_t index, int count, int *ok) {
    RuntimeArray *a = _decode_arr(array);
    *ok = a && index >= 0 && (uint64_t)index + (uint64_t)count <= a->len;
    uint64_t value = 0;
    for (int i = 0; *ok && i < count; i++)
        value |= ((uint64_t)rt_value_as_int(runtime_array_element(a, (uint64_t)index + i)) & 0xFF) << (i * 8);
    return value;
}
static int8_t _typed_set(RuntimeValue array, int64_t index, uint64_t value) {
    RuntimeArray *a = _decode_arr(array);
    if (a && index < 0) index += (int64_t)a->len;
    if (!a || index < 0 || (uint64_t)index >= a->len) return 0;
    if (a->hdr.gc_flags & BAREMETAL_GC_BYTE_PACKED) ((uint8_t *)a->items)[index] = (uint8_t)value;
    else a->items[index] = a->hdr.gc_flags & BAREMETAL_GC_WORDS_PACKED ? (RuntimeValue)value : simpleos_word_value(value);
    return 1;
}
int64_t rt_bytes_u32_le_at(RuntimeValue a, int64_t i) { int ok; return (int64_t)_typed_le(a, i, 4, &ok); }
int64_t rt_bytes_u64_le_at(RuntimeValue a, int64_t i) { int ok; return (int64_t)_typed_le(a, i, 8, &ok); }
int64_t rt_typed_bytes_u32_le_at(RuntimeValue a, int64_t i) { return rt_bytes_u32_le_at(a, i); }
int64_t rt_typed_bytes_u64_le_at(RuntimeValue a, int64_t i) { return rt_bytes_u64_le_at(a, i); }
extern int64_t rt_string_free(RuntimeValue value);
int64_t rt_string_release_fresh(RuntimeValue value, int64_t unscoped) {
    return unscoped == 1 ? rt_string_free(value) : 0;
}
int8_t rt_bytes_u8_set(RuntimeValue a, int64_t i, int64_t v) { return _typed_set(a, i, (uint64_t)v & 0xFF); }
int64_t rt_typed_bytes_u64_le_unchecked(RuntimeValue a, int64_t i) { return rt_bytes_u64_le_at(a, i); }
int64_t rt_typed_bytes_u8_unchecked(RuntimeValue a, int64_t i) { int ok; return (int64_t)_typed_le(a, i, 1, &ok); }
int8_t rt_typed_words_u32_set(RuntimeValue a, int64_t i, int64_t v) { return _typed_set(a, i, (uint64_t)v & 0xFFFFFFFFULL); }
int8_t rt_typed_bytes_u8_push(RuntimeValue array, int64_t value) {
    return rt_array_push(array, ENCODE_INT((uint64_t)value & 0xFF));
}
int8_t rt_typed_words_u32_push(RuntimeValue array, int64_t value) {
    return rt_array_push(array, ENCODE_INT((uint64_t)value & 0xFFFFFFFFULL));
}
RuntimeValue rt_file_mmap_read_text_rv(void) { return rt_string_from_cstr(""); }
RuntimeValue rt_io_tcp_drain_line(void) { return rt_string_from_cstr(""); }
RuntimeValue rt_io_tcp_read_exact(void) { return rt_string_from_cstr(""); }
RuntimeValue rt_simd_profile_name(void) { return rt_string_from_cstr("scalar"); }
RuntimeValue rt_simd_str_equal(RuntimeValue a, RuntimeValue b) { return rt_native_eq(a, b); }
RuntimeValue rt_text_count_codepoints(RuntimeValue value) { return rt_string_len(value); }
RuntimeValue rt_utf8_count_codepoints(RuntimeValue value) { return rt_string_len(value); }
#include "../../common/boot/text_codepoint_runtime.h"

/* Stage-2 Simple v1.0.2 runtime helpers for x86_64 freestanding kernels. */
extern RuntimeValue rt_string_data(RuntimeValue str);
extern int64_t rt_string_char_count(RuntimeValue value);
extern RuntimeValue rt_panic(RuntimeValue msg);
extern RuntimeValue simpleos_word_value(uint64_t word);

#define SIMPLEOS_RT_VALUE_HEAP_UNIT 0x554E5431U

static uint32_t _simpleos_utf8_decode_lossy(const uint8_t *p, int64_t i, int64_t n) {
    uint8_t b0 = p[i];
    if (b0 < 0x80u) return b0;
    if ((b0 & 0xE0u) == 0xC0u && i + 1 < n)
        return ((uint32_t)(b0 & 0x1Fu) << 6) | (uint32_t)(p[i + 1] & 0x3Fu);
    if ((b0 & 0xF0u) == 0xE0u && i + 2 < n)
        return ((uint32_t)(b0 & 0x0Fu) << 12) | ((uint32_t)(p[i + 1] & 0x3Fu) << 6) | (uint32_t)(p[i + 2] & 0x3Fu);
    if ((b0 & 0xF8u) == 0xF0u && i + 3 < n)
        return ((uint32_t)(b0 & 0x07u) << 18) | ((uint32_t)(p[i + 1] & 0x3Fu) << 12) | ((uint32_t)(p[i + 2] & 0x3Fu) << 6) | (uint32_t)(p[i + 3] & 0x3Fu);
    return 0xFFFDu;
}

int64_t rt_string_index_char(int64_t string, int64_t index) {
    int64_t len = (int64_t)rt_string_len((RuntimeValue)string);
    const uint8_t *p = (const uint8_t *)(uintptr_t)rt_string_data((RuntimeValue)string);
    if (!p || len < 0) return NIL_VALUE;
    int64_t count = rt_string_char_count((RuntimeValue)string);
    int64_t want = index < 0 ? count + index : index;
    if (want < 0 || want >= count) {
        rt_panic(rt_string_from_cstr("error: string index out of bounds"));
        return NIL_VALUE;
    }
    int64_t cp = -1;
    for (int64_t i = 0; i < len; i++) {
        if ((p[i] & 0xC0u) == 0x80u) continue;
        if (++cp == want) {
            uint32_t code = _simpleos_utf8_decode_lossy(p, i, len);
            return (int64_t)((((1ULL << 40) | ((uint64_t)code & 0x1FFFFFULL)) << 3) | TAG_SPECIAL);
        }
    }
    return NIL_VALUE;
}

int64_t rt_raw_bool_to_string(int64_t raw) {
    return (int64_t)rt_string_from_cstr(raw != 0 ? "true" : "false");
}

int64_t rt_value_u64_compact(int64_t bits) {
    return (int64_t)simpleos_word_value((uint64_t)bits);
}

typedef struct {
    uint32_t kind;
    uint32_t transient_scope_id;
    uint64_t unit_type_id;
    int64_t inner_tagged_val;
} SimpleosCoreUnit;

static const SimpleosCoreUnit *_simpleos_as_heap_unit(int64_t value) {
    if (!IS_HEAP(value)) return (const SimpleosCoreUnit *)0;
    uintptr_t raw = (uintptr_t)DECODE_PTR(value);
    if (raw < 0x10000ULL) return (const SimpleosCoreUnit *)0;
    const SimpleosCoreUnit *u = (const SimpleosCoreUnit *)raw;
    return u->kind == SIMPLEOS_RT_VALUE_HEAP_UNIT ? u : (const SimpleosCoreUnit *)0;
}

int8_t rt_value_is_unit(int64_t value) {
    return _simpleos_as_heap_unit(value) != (const SimpleosCoreUnit *)0 ? 1 : 0;
}

int64_t rt_unit_inner(int64_t value) {
    const SimpleosCoreUnit *u = _simpleos_as_heap_unit(value);
    return u ? u->inner_tagged_val : NIL_VALUE;
}

/* Freestanding kernels do not run numeric-box RC reclamation (same contract as rt_free). */
int64_t rt_num_box_rc_retain(int64_t value) { (void)value; return 0; }
int64_t rt_num_box_rc_release(int64_t value) { (void)value; return 0; }

/* End of rt_extras.c */
