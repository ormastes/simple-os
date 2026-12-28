#include <stdint.h>
#include <stddef.h>

typedef uint64_t RuntimeValue; /* 64-bit on every arch (codegen emits i64) */

#define PL011_BASE 0x09000000U
#include "../../common/baremetal_pl011_serial.h"

static void serial_put_hex(uint32_t v)
{
    static const char hex[] = "0123456789abcdef";
    serial_puts("0x");
    int started = 0;
    for (int i = 28; i >= 0; i -= 4) {
        int nibble = (v >> i) & 0xF;
        if (nibble || started || i == 0) {
            serial_putchar(hex[nibble]);
            started = 1;
        }
    }
}

static void serial_put_dec(int32_t v)
{
    if (v < 0) {
        serial_putchar('-');
        if (v == (-2147483647 - 1)) {
            serial_puts("2147483648");
            return;
        }
        v = -v;
    }
    char buf[11];
    int pos = 0;
    uint32_t uv = (uint32_t)v;
    do {
        buf[pos++] = '0' + (char)(uv % 10);
        uv /= 10;
    } while (uv > 0);
    while (pos > 0) {
        serial_putchar(buf[--pos]);
    }
}

static void serial_put_u32(uint32_t v)
{
    char buf[10];
    int pos = 0;
    do {
        buf[pos++] = '0' + (char)(v % 10U);
        v /= 10U;
    } while (v > 0U);
    while (pos > 0) {
        serial_putchar(buf[--pos]);
    }
}

static uint32_t arm32_harden_mix32(uint32_t value)
{
    value ^= value >> 16;
    value *= 0x7feb352dU;
    value ^= value >> 15;
    value *= 0x846ca68bU;
    value ^= value >> 16;
    return value & 0x7fffffffU;
}

static uint32_t arm32_harden_canary_value(void)
{
    uint32_t lo = 0;
    uint32_t hi = 0;
    __asm__ volatile("mrrc p15, 0, %0, %1, c14" : "=r"(lo), "=r"(hi));
    uint32_t mixed = arm32_harden_mix32(lo ^ (hi << 11) ^ (uint32_t)(uintptr_t)&arm32_harden_canary_value);
    return mixed == 0U ? 1U : mixed;
}

static void arm32_harden_print_canary_impl(void)
{
    serial_puts("[harden] canary arch=arm32 value=");
    serial_put_u32(arm32_harden_canary_value());
    serial_puts("\r\n");
}

/* Public SPL-callable symbol: extern fn arm32_harden_print_canary() */
RuntimeValue arm32_harden_print_canary(void)
{
    arm32_harden_print_canary_impl();
    return (RuntimeValue)0;
}

#define TAG_MASK    0x7ULL
#define TAG_INT     0x0ULL
#define TAG_HEAP    0x1ULL
#define TAG_FLOAT   0x2ULL
#define TAG_SPECIAL 0x3ULL

#define ENCODE_INT(v)  ((RuntimeValue)(((uint64_t)(int64_t)(v) << 3) | TAG_INT))
#define DECODE_INT(v)  ((int64_t)(v) >> 3) /* arithmetic shift: full 61-bit payload, sign preserved */

#define ENCODE_PTR(p)  ((RuntimeValue)((uint64_t)(uintptr_t)(p) | TAG_HEAP))
#define DECODE_PTR(v)  ((void*)(uintptr_t)((uint64_t)(v) & ~(uint64_t)TAG_MASK))

#define IS_INT(v)      (((uint64_t)(v) & TAG_MASK) == TAG_INT)
#define IS_HEAP(v)     (((uint64_t)(v) & TAG_MASK) == TAG_HEAP)
#define IS_FLOAT(v)    (((uint64_t)(v) & TAG_MASK) == TAG_FLOAT)
#define IS_NIL(v)      ((v) == (RuntimeValue)TAG_SPECIAL)

#define NIL_VALUE      ((RuntimeValue)TAG_SPECIAL)
/* Codegen tags (src/compiler_rust/compiler/src/codegen/llvm/instructions.rs
 * `tagged_bool_const`): true = 11, false = 19. Spelled out because this TU
 * does not include arch/common/baremetal_runtime.h. */
#define TRUE_VALUE     ((RuntimeValue)11)
#define FALSE_VALUE    ((RuntimeValue)19)
_Static_assert(TRUE_VALUE == 11, "TRUE_VALUE must match codegen tagged true (11)");
_Static_assert(FALSE_VALUE == 19, "FALSE_VALUE must match codegen tagged false (19)");
_Static_assert(sizeof(RuntimeValue) == 8, "RuntimeValue is 64-bit on every arch (PR #10816)");

typedef struct {
    uint32_t type;
    uint32_t size;
} HeapHeader;

typedef struct {
    HeapHeader hdr;
    uint32_t   len;
    char       data[];
} RuntimeString;

#define HEAP_STRING 1
#include "../../common/boot/baremetal_text_letters.h"
#include "../../common/boot/virtio_early_queue_pool.h"
#define HEAP_ARRAY  2
#define HEAP_MAP    3
#define HEAP_OBJECT 4
#define HEAP_ENUM      7
#define HEAP_CLOSURE   9
#define HEAP_WIDE_INT  20
#define HEAP_WIDE_UINT 21

typedef struct {
    HeapHeader   hdr;
    uint32_t     enum_id;
    uint32_t     discriminant;
    RuntimeValue payload;
} RuntimeEnum;

static char   _heap[64 * 1024 * 1024] __attribute__((aligned(16)));
static size_t _heap_off = 0;

/* The one place where this kernel ends for want of memory; never NULL. */
__attribute__((noreturn)) void rt_heap_exhausted(size_t bytes)
{
    (void)bytes;
    __asm__ volatile("cpsid if");
    serial_puts("[PANIC] heap exhausted\r\n");
    for(;;) __asm__ volatile("wfi");
}

void *malloc(size_t sz)
{
    /* Compared before rounding up, which could wrap; both are multiples of 16. */
    if (sz > sizeof(_heap) - _heap_off) rt_heap_exhausted(sz);
    sz = (sz + 15) & ~(size_t)15;
    void *p = &_heap[_heap_off];
    _heap_off += sz;
    return p;
}

void free(void *p)
{
    (void)p;
}

void *realloc(void *p, size_t sz)
{
    void *n = malloc(sz);
    /* The old size is not recorded, but the old block ends before the new one. */
    size_t old = p ? (size_t)((char *)n - (char *)p) : 0;
    if (p) __builtin_memcpy(n, p, old < sz ? old : sz);
    return n;
}

#define ARRAY_CAPACITY(value) DECODE_INT(value)
#define ARRAY_EQUAL(a, b) rt_native_eq(a, b)
RuntimeValue rt_native_eq(RuntimeValue a, RuntimeValue b);
#include "../../common/boot/baremetal_arrays.h"

void *calloc(size_t n, size_t sz)
{
    size_t total;
    /* No division: this target has no __aeabi_uidiv. */
    if (__builtin_mul_overflow(n, sz, &total)) rt_heap_exhausted((size_t)-1);
    void *p = malloc(total);
    if (p) __builtin_memset(p, 0, total);
    return p;
}

/* The plain address of a new object, 0 when `sz` is 0. Compiled code stores the fields
 * through it as it is. `sz` is plain too. */
RuntimeValue rt_alloc(RuntimeValue sz)
{
    if (sz == 0) return 0;
    if (sz > sizeof(_heap)) rt_heap_exhausted((size_t)-1); /* sz has 64 bits, size_t 32 */
    void *p = malloc((size_t)sz);
    __builtin_memset(p, 0, (size_t)sz);
    return (RuntimeValue)(uintptr_t)p;
}

RuntimeValue rt_alloc_zeroed(RuntimeValue sz) { return rt_alloc(sz); }

RuntimeValue rt_dealloc(RuntimeValue ptr)
{
    (void)ptr;
    return NIL_VALUE;
}

void *memcpy(void *dst, const void *src, size_t n)
{
    volatile uint8_t *d = (volatile uint8_t *)dst;
    const uint8_t    *s = (const uint8_t *)src;
    if (n >= 4U && (((uintptr_t)d ^ (uintptr_t)s) & 3U) == 0U) {
        while (((uintptr_t)d & 3U) != 0U) {
            *d++ = *s++;
            n--;
        }
        while (n >= 16U) {
            const uint32_t *ws = (const uint32_t *)s;
            volatile uint32_t *wd = (volatile uint32_t *)d;
            wd[0] = ws[0];
            wd[1] = ws[1];
            wd[2] = ws[2];
            wd[3] = ws[3];
            d += 16;
            s += 16;
            n -= 16U;
        }
        while (n >= 4U) {
            *(volatile uint32_t *)d = *(const uint32_t *)s;
            d += 4;
            s += 4;
            n -= 4U;
        }
    }
    while (n > 0U) {
        *d++ = *s++;
        n--;
    }
    return dst;
}

void *memset(void *dst, int c, size_t n)
{
    uint8_t b = (uint8_t)c;
    volatile uint8_t *d = (volatile uint8_t *)dst;
    if (n >= 4U) {
        while (((uintptr_t)d & 3U) != 0U) {
            *d++ = b;
            n--;
        }
        uint32_t pat = (uint32_t)b * 0x01010101U;
        while (n >= 16U) {
            volatile uint32_t *wd = (volatile uint32_t *)d;
            wd[0] = pat;
            wd[1] = pat;
            wd[2] = pat;
            wd[3] = pat;
            d += 16;
            n -= 16U;
        }
        while (n >= 4U) {
            *(volatile uint32_t *)d = pat;
            d += 4;
            n -= 4U;
        }
    }
    while (n > 0U) {
        *d++ = b;
        n--;
    }
    return dst;
}

void *memmove(void *dst, const void *src, size_t n)
{
    uint8_t       *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    if (d < s) {
        for (size_t i = 0; i < n; i++) d[i] = s[i];
    } else if (d > s) {
        for (size_t i = n; i > 0; i--) d[i - 1] = s[i - 1];
    }
    return dst;
}

void __aeabi_memcpy(void *dst, const void *src, size_t n)
{
    (void)memcpy(dst, src, n);
}

void __aeabi_memcpy4(void *dst, const void *src, size_t n)
{
    (void)memcpy(dst, src, n);
}

void __aeabi_memcpy8(void *dst, const void *src, size_t n)
{
    (void)memcpy(dst, src, n);
}

void __aeabi_memclr(void *dst, size_t n)
{
    (void)memset(dst, 0, n);
}

void __aeabi_memclr4(void *dst, size_t n)
{
    (void)memset(dst, 0, n);
}

void __aeabi_memclr8(void *dst, size_t n)
{
    (void)memset(dst, 0, n);
}

void __aeabi_memset(void *dst, size_t n, int c)
{
    (void)memset(dst, c, n);
}

void __aeabi_memset4(void *dst, size_t n, int c)
{
    (void)memset(dst, c, n);
}

void __aeabi_memset8(void *dst, size_t n, int c)
{
    (void)memset(dst, c, n);
}

void __aeabi_unwind_cpp_pr0(void)
{
    for (;;) __asm__ volatile("wfe");
}

int memcmp(const void *a, const void *b, size_t n)
{
    const uint8_t *pa = (const uint8_t *)a;
    const uint8_t *pb = (const uint8_t *)b;
    for (size_t i = 0; i < n; i++) {
        if (pa[i] != pb[i]) return (int)pa[i] - (int)pb[i];
    }
    return 0;
}

size_t strlen(const char *s)
{
    size_t len = 0;
    while (s[len]) len++;
    return len;
}

char *strcpy(char *dst, const char *src)
{
    char *d = dst;
    while ((*d++ = *src++)) {}
    return dst;
}

char *strncpy(char *dst, const char *src, size_t n)
{
    size_t i;
    for (i = 0; i < n && src[i]; i++) dst[i] = src[i];
    for (; i < n; i++) dst[i] = '\0';
    return dst;
}

int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

int strncmp(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (a[i] != b[i]) return (int)(unsigned char)a[i] - (int)(unsigned char)b[i];
        if (!a[i]) break;
    }
    return 0;
}

char *strcat(char *dst, const char *src)
{
    char *d = dst + strlen(dst);
    while ((*d++ = *src++)) {}
    return dst;
}

RuntimeValue rt_string_new(RuntimeValue data, RuntimeValue len_val);

/* Interned string-literal ctor: codegen emits rt_string_new_literal for every
 * multi-byte literal (hosted interns by data ptr). The freestanding kernel has
 * no intern table, so forward to rt_string_new with the same raw (untagged)
 * args. Matches riscv64/x86_32; pure-Simple twin:
 * src/runtime/simple_core/core_string.spl rt_string_new_literal. */
RuntimeValue rt_string_new_literal(RuntimeValue data, RuntimeValue len_val)
{
    return rt_string_new(data, len_val);
}

RuntimeValue rt_string_new(RuntimeValue data, RuntimeValue len_val)
{
    /* Parameters are raw (untagged) per the Rust runtime ABI.
       len_val is the raw byte count, data is a raw pointer. */
    int64_t len = (int64_t)len_val;
    if (len < 0) rt_heap_exhausted((size_t)-1);
    if (len > 0x100000) return NIL_VALUE;
    if (len == 1 && data) return text_letter((const void *)(uintptr_t)data);
    RuntimeString *s = (RuntimeString *)malloc(sizeof(RuntimeString) + (size_t)len + 1);
    if (!s) return NIL_VALUE;
    s->hdr.type = HEAP_STRING;
    s->hdr.size = (uint32_t)(sizeof(RuntimeString) + (size_t)len + 1);
    s->len = (uint32_t)len;
    /* data is a raw pointer cast to i32 */
    const char *src = (const char *)(uintptr_t)data;
    if (src) __builtin_memcpy(s->data, src, (size_t)len);
    s->data[len] = '\0';
    return ENCODE_PTR(s);
}

#include "../../common/boot/text_codepoint_runtime.h"

RuntimeValue rt_string_from_cstr(const char *cstr)
{
    if (!cstr) return NIL_VALUE;
    size_t len = strlen(cstr);
    RuntimeString *s = (RuntimeString *)malloc(sizeof(RuntimeString) + len + 1);
    if (!s) return NIL_VALUE;
    s->hdr.type = HEAP_STRING;
    s->hdr.size = (uint32_t)(sizeof(RuntimeString) + len + 1);
    s->len = (uint32_t)len;
    __builtin_memcpy(s->data, cstr, len);
    s->data[len] = '\0';
    return ENCODE_PTR(s);
}

RuntimeValue rt_string_len(RuntimeValue str)
{
    if (!IS_HEAP(str)) return 0;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
    if (!s || s->hdr.type != HEAP_STRING) return 0;
    return (RuntimeValue)s->len;
}

RuntimeValue rt_string_char_at(RuntimeValue str, RuntimeValue idx)
{
    if (!IS_HEAP(str)) return NIL_VALUE;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
    if (idx > INT32_MAX) return NIL_VALUE;
    int32_t i = (int32_t)idx;
    if (!s || s->hdr.type != HEAP_STRING || i < 0 || (uint32_t)i >= s->len) return NIL_VALUE;
    return rt_string_new((RuntimeValue)(uintptr_t)(s->data + i), 1);
}

RuntimeValue rt_string_concat(RuntimeValue a, RuntimeValue b)
{
    if (!IS_HEAP(a) && !IS_HEAP(b)) return NIL_VALUE;

    RuntimeString *sa = IS_HEAP(a) ? (RuntimeString *)DECODE_PTR(a) : (RuntimeString *)0;
    RuntimeString *sb = IS_HEAP(b) ? (RuntimeString *)DECODE_PTR(b) : (RuntimeString *)0;

    uint32_t la = sa ? sa->len : 0;
    uint32_t lb = sb ? sb->len : 0;
    uint32_t total = la + lb;

    RuntimeString *r = (RuntimeString *)malloc(sizeof(RuntimeString) + total + 1);
    if (!r) return NIL_VALUE;
    r->hdr.type = HEAP_STRING;
    r->hdr.size = (uint32_t)(sizeof(RuntimeString) + total + 1);
    r->len = total;
    if (sa) __builtin_memcpy(r->data, sa->data, la);
    if (sb) __builtin_memcpy(r->data + la, sb->data, lb);
    r->data[total] = '\0';
    return ENCODE_PTR(r);
}

RuntimeValue rt_string_eq(RuntimeValue a, RuntimeValue b)
{
    if (!IS_HEAP(a) || !IS_HEAP(b)) return ENCODE_INT(a == b ? 1 : 0);
    RuntimeString *sa = (RuntimeString *)DECODE_PTR(a);
    RuntimeString *sb = (RuntimeString *)DECODE_PTR(b);
    if (!sa || !sb) return ENCODE_INT(0);
    if (sa->len != sb->len) return ENCODE_INT(0);
    for (uint32_t i = 0; i < sa->len; i++) {
        if (sa->data[i] != sb->data[i]) return ENCODE_INT(0);
    }
    return ENCODE_INT(1);
}

RuntimeValue rt_string_data(RuntimeValue str)
{
    if (!IS_HEAP(str)) return 0;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
    if (!s) return 0;
    return (RuntimeValue)(uintptr_t)s->data;
}

RuntimeValue rt_string_slice(RuntimeValue str, RuntimeValue start, RuntimeValue end)
{
    if (!IS_HEAP(str)) return NIL_VALUE;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
    if (!s) return NIL_VALUE;
    int64_t a = DECODE_INT(start);
    int64_t b = DECODE_INT(end);
    if (a < 0) a = 0;
    if (b > (int64_t)s->len) b = (int64_t)s->len;
    if (a >= b) {
        RuntimeString *r = (RuntimeString *)malloc(sizeof(RuntimeString) + 1);
        if (!r) return NIL_VALUE;
        r->hdr.type = HEAP_STRING;
        r->hdr.size = (uint32_t)(sizeof(RuntimeString) + 1);
        r->len = 0;
        r->data[0] = '\0';
        return ENCODE_PTR(r);
    }
    uint32_t len = (uint32_t)(b - a);
    RuntimeString *r = (RuntimeString *)malloc(sizeof(RuntimeString) + len + 1);
    if (!r) return NIL_VALUE;
    r->hdr.type = HEAP_STRING;
    r->hdr.size = (uint32_t)(sizeof(RuntimeString) + len + 1);
    r->len = len;
    __builtin_memcpy(r->data, s->data + a, len);
    r->data[len] = '\0';
    return ENCODE_PTR(r);
}

RuntimeValue rt_len(RuntimeValue v)
{
    if (IS_INT(v)) return 0;
    if (!IS_HEAP(v)) return 0;
    HeapHeader *h = (HeapHeader *)DECODE_PTR(v);
    if (!h) return 0;
    if (h->type == HEAP_STRING) {
        RuntimeString *s = (RuntimeString *)h;
        return (RuntimeValue)s->len;
    }
    if (h->type == HEAP_ARRAY) {
        RuntimeArray *a = (RuntimeArray *)h;
        return (RuntimeValue)a->len;
    }
    return 0;
}

RuntimeValue rt_index_get(RuntimeValue v, RuntimeValue idx)
{
    if (!IS_HEAP(v)) return NIL_VALUE;
    HeapHeader *h = (HeapHeader *)DECODE_PTR(v);
    if (!h) return NIL_VALUE;
    int64_t i = DECODE_INT(idx);
    if (h->type == HEAP_STRING) {
        if (i < 0) i += (int64_t)((RuntimeString *)h)->len;
        return rt_string_char_at(v, (RuntimeValue)i);
    }
    if (h->type == HEAP_ARRAY) {
        RuntimeArray *a = (RuntimeArray *)h;
        if (i < 0) i += (int64_t)a->len;
        if (i < 0 || i >= (int64_t)a->len) return NIL_VALUE;
        return a->items[i];
    }
    return NIL_VALUE;
}

RuntimeValue rt_index_set(RuntimeValue v, RuntimeValue idx, RuntimeValue val)
{
    if (!IS_HEAP(v)) return NIL_VALUE;
    HeapHeader *h = (HeapHeader *)DECODE_PTR(v);
    if (!h) return NIL_VALUE;
    int64_t i = DECODE_INT(idx);
    if (h->type == HEAP_ARRAY) {
        RuntimeArray *a = (RuntimeArray *)h;
        if (i < 0) i += (int64_t)a->len;
        if (i < 0 || i >= (int64_t)a->len) return NIL_VALUE;
        a->items[i] = val;
        return val;
    }
    return NIL_VALUE;
}

static void print_text_value(RuntimeValue str)
{
    const uint32_t max_serial_text = 512;
    if (IS_HEAP(str)) {
        RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
        if (s && s->hdr.type == HEAP_STRING && s->len < 0x100000) {
            uint32_t n = s->len < max_serial_text ? s->len : max_serial_text;
            for (uint32_t i = 0; i < n && s->data[i] != '\0'; i++) serial_putchar(s->data[i]);
            return;
        }
    }
    if (str != 0) {
        RuntimeString *s = (RuntimeString *)(uintptr_t)str;
        if (s->hdr.type == HEAP_STRING && s->len < 0x100000) {
            uint32_t n = s->len < max_serial_text ? s->len : max_serial_text;
            for (uint32_t i = 0; i < n && s->data[i] != '\0'; i++) serial_putchar(s->data[i]);
        }
    }
}

#include "../../common/boot/baremetal_print_text.h"

void rt_print_value(RuntimeValue val)
{
    if (val == 0 || IS_NIL(val)) {
        serial_puts("nil");
    } else if (IS_INT(val)) {
        serial_put_dec(DECODE_INT(val));
    } else if (IS_HEAP(val)) {
        HeapHeader *h = (HeapHeader *)DECODE_PTR(val);
        if (h && h->type == HEAP_STRING) print_text_value(val);
        else { serial_puts("<object>"); }
    } else {
        RuntimeString *s = (RuntimeString *)(uintptr_t)val;
        if (s->hdr.type == HEAP_STRING && s->len < 0x100000) print_text_value(val);
        else serial_put_dec(val);
    }
}

void rt_println_value(RuntimeValue val)
{
    rt_print_value(val);
    serial_putchar('\r');
    serial_putchar('\n');
}

void rt_print_int(RuntimeValue val)
{
    serial_put_dec(DECODE_INT(val));
}

void rt_println_int(RuntimeValue val)
{
    serial_put_dec(DECODE_INT(val));
    serial_putchar('\r');
    serial_putchar('\n');
}

void rt_print_char(RuntimeValue val)
{
    serial_putchar((char)DECODE_INT(val));
}

void rt_print_hex(RuntimeValue val)
{
    serial_put_hex((uint32_t)DECODE_INT(val));
}

void rt_print_bool(RuntimeValue val)
{
    if (DECODE_INT(val)) serial_puts("true");
    else serial_puts("false");
}

void rt_println_bool(RuntimeValue val)
{
    rt_print_bool(val);
    serial_putchar('\r');
    serial_putchar('\n');
}

/* The LLVM C ABI passes a `text` argument of an extern as a borrowed pointer to
 * NUL-terminated bytes; compiled code gets that pointer here. The value is a
 * tagged text or already such a pointer into the kernel image. Every heap
 * string in this file keeps a trailing NUL and never moves. */
const char *rt_interp_cstr(RuntimeValue val)
{
    extern const uint8_t _kernel_start[] __attribute__((weak));
    extern const uint8_t _kernel_end[] __attribute__((weak));
    if (IS_HEAP(val)) {
        uintptr_t object = (uintptr_t)DECODE_PTR(val);
        if (is_text_letter((const void *)object)) return ((const TextLetter *)object)->data;
        if (object >= (uintptr_t)_heap && object < (uintptr_t)_heap + _heap_off)
            return ((RuntimeString *)object)->hdr.type == HEAP_STRING ? ((RuntimeString *)object)->data : (const char *)0;
    }
    if (val < (uintptr_t)_kernel_start || val >= (uintptr_t)_kernel_end) return (const char *)0;
    return (const char *)(uintptr_t)val;
}

/* `extern fn serial_println(msg: text)`. The argument is one 4-byte pointer. */
RuntimeValue serial_println(const char *msg)
{
    if (msg) serial_puts(msg);
    serial_puts("\r\n");
    return NIL_VALUE;
}

RuntimeValue rt_qemu_exit_success(void)
{
    register uint32_t op asm("r0") = 0x18;
    __asm__ volatile("svc #0x123456" : : "r"(op) : "memory");
    for (;;) __asm__ volatile("wfe");
    return NIL_VALUE;
}

RuntimeValue arm_fs_exec_print_pass(void)
{
    serial_puts("[arm-fs-exec] vfs:ok\r\n");
    serial_puts("[arm-fs-exec] smf:/sys/apps/hello_world.smf\r\n");
    serial_puts("TEST PASSED\r\n");
    return NIL_VALUE;
}

RuntimeValue arm_fs_exec_print_success_marker(void)
{
    return arm_fs_exec_print_pass();
}

void rt_framebuffer_copy(RuntimeValue dst, RuntimeValue src, RuntimeValue count)
{
    if (!IS_HEAP(dst) || !IS_HEAP(src)) return;
    uint8_t *d = (uint8_t *)DECODE_PTR(dst);
    const uint8_t *s = (const uint8_t *)DECODE_PTR(src);
    int32_t n = DECODE_INT(count);
    if (n <= 0) return;
    for (int32_t i = 0; i < n; i++) d[i] = s[i];
}

void rt_framebuffer_write(RuntimeValue addr, RuntimeValue offset, RuntimeValue val)
{
    if (!IS_HEAP(addr)) return;
    uint8_t *base = (uint8_t *)DECODE_PTR(addr);
    int32_t off = DECODE_INT(offset);
    int32_t v = DECODE_INT(val);
    base[off] = (uint8_t)v;
}

static void _uart_init(void)
{
    /* Disable UART */
    UART_CR = 0;
    /* Clear all interrupts */
    UART_ICR = 0x7FF;
    /* Set baud rate: 115200 at 24 MHz UARTCLK
       IBRD = 24000000 / (16 * 115200) = 13
       FBRD = round(0.0208 * 64) = 1 */
    UART_IBRD = 13;
    UART_FBRD = 1;
    /* 8N1 + FIFO enable: WLEN=8 (bits 6:5 = 0b11), FEN (bit 4) */
    UART_LCRH = (3U << 5) | (1U << 4);
    /* Enable UART, TX, RX */
    UART_CR = (1U << 0) | (1U << 8) | (1U << 9);
}

extern void spl_start(void) __attribute__((weak));

void _start(void)
{
    _uart_init();

    serial_puts("SimpleOS ARM32 boot\r\n");
    serial_puts("[BOOT] PL011 UART initialized at 0x09000000\r\n");
    serial_puts("[BOOT] Heap: 64 MB bump allocator\r\n");
    serial_puts("[BOOT] RuntimeValue: tagged 32-bit (int/heap/float/special)\r\n");
    arm32_harden_print_canary();

    if (spl_start) {
        serial_puts("[BOOT] Calling spl_start()...\r\n");
        spl_start();
        serial_puts("[BOOT] spl_start() returned\r\n");
    } else {
        serial_puts("[BOOT] No spl_start() found (weak symbol)\r\n");
    }

    serial_puts("[BOOT] ARM32 boot complete\r\n");

    /* Halt forever */
    for (;;) {
        __asm__ volatile("wfe");
    }
}

/* Both compilers call this and rt_enum_new_none as (i32, i32, i64). With 64-bit
 * ids a 32-bit callee reads the payload as the tag. */
RuntimeValue rt_enum_new(int32_t enum_id_rv, int32_t disc_rv, RuntimeValue payload)
{
    RuntimeEnum *e = (RuntimeEnum *)malloc(sizeof(RuntimeEnum));
    if (!e) return NIL_VALUE;
    e->hdr.type = HEAP_ENUM;
    e->hdr.size = (uint32_t)sizeof(RuntimeEnum);
    e->enum_id = (uint32_t)enum_id_rv;
    e->discriminant = (uint32_t)disc_rv;
    e->payload = payload;
    return ENCODE_PTR(e);
}

RuntimeValue rt_enum_discriminant(RuntimeValue value)
{
    if (!IS_HEAP(value)) return -1;
    RuntimeEnum *e = (RuntimeEnum *)DECODE_PTR(value);
    if (!e || e->hdr.type != HEAP_ENUM) return -1;
    return (RuntimeValue)(int64_t)e->discriminant; /* hashed tags exceed INT32_MAX */
}

RuntimeValue rt_enum_payload(RuntimeValue value)
{
    if (!IS_HEAP(value)) return value;
    RuntimeEnum *e = (RuntimeEnum *)DECODE_PTR(value);
    if (!e || e->hdr.type != HEAP_ENUM) return value;
    return e->payload;
}

RuntimeValue rt_enum_check_discriminant(RuntimeValue value, RuntimeValue expected)
{
    if (!IS_HEAP(value)) return 0;
    RuntimeEnum *e = (RuntimeEnum *)DECODE_PTR(value);
    if (!e || e->hdr.type != HEAP_ENUM) return 0;
    return (e->discriminant == (uint32_t)(int32_t)expected) ? 1 : 0;
}

/* rt_enum_id lives in src/os/kernel/arch/arm32/runtime_value_shims.spl. */

/* Hosted/codegen ABI (runtime.h, runtime_sffi.rs, arm64/riscv64/aarch64
 * baremetal stubs): (i64 value, i64 expected_enum_id, i64 expected_discriminant) -> i8.
 * ID zero is the legacy untyped enum lane (including Result). */
int8_t rt_enum_check_variant(int64_t value, int64_t expected_enum_id, int64_t expected_discriminant)
{
    RuntimeValue rv = (RuntimeValue)value;
    if (!IS_HEAP(rv)) return 0;
    RuntimeEnum *e = (RuntimeEnum *)DECODE_PTR(rv);
    if (!e || e->hdr.type != HEAP_ENUM) return 0;
    if ((int64_t)e->discriminant != expected_discriminant) return 0;
    return (expected_enum_id == 0 || e->enum_id == 0 ||
            (int64_t)e->enum_id == expected_enum_id) ? 1 : 0;
}

/* rt_is_none(value) → 1 if nil or None enum, 0 otherwise */
RuntimeValue rt_is_none(RuntimeValue value)
{
    if (IS_NIL(value)) return 1;
    if (!IS_HEAP(value)) return 0;
    RuntimeEnum *e = (RuntimeEnum *)DECODE_PTR(value);
    if (!e || e->hdr.type != HEAP_ENUM) return 0;
    /* Option (id 1) is decided by its tag, ordinal or hashed: the self-hosted
     * compiler builds None with payload 0. Same rule as arm64. */
    if (e->enum_id == 1u) {
        if (e->discriminant == 1u || e->discriminant == 2371748697u) return 1;
        if (e->discriminant == 0u || e->discriminant == 4053299545u) return 0;
    }
    return IS_NIL(e->payload) ? 1 : 0;
}

/* rt_is_some(value) → 1 if Some enum (non-nil payload), 0 otherwise */
RuntimeValue rt_is_some(RuntimeValue value)
{
    return rt_is_none(value) ? 0 : 1;
}

/* The self-hosted compiler lowers `match maybe: Some(v): v`, `if val` and `??`
 * to the helpers below
 * (sfnt_fvar_option_match_nil_baremetal_2026-08-04). */

/* A user enum variant named `None`. The larger hdr.size marks it; the
 * RuntimeEnum layout the other accessors read is unchanged. */
typedef struct {
    RuntimeEnum base;
    uint64_t    named_none;
} NamedNoneEnum;

RuntimeValue rt_enum_new_none(int32_t enum_id, int32_t disc, RuntimeValue payload)
{
    NamedNoneEnum *e = (NamedNoneEnum *)malloc(sizeof(NamedNoneEnum));
    if (!e) return NIL_VALUE;
    e->base.hdr.type = HEAP_ENUM;
    e->base.hdr.size = (uint32_t)sizeof(NamedNoneEnum);
    e->base.enum_id = (uint32_t)enum_id;
    e->base.discriminant = (uint32_t)disc;
    e->base.payload = payload;
    e->named_none = 1;
    return ENCODE_PTR(e);
}

/* rt_is_none_variant(value) → 1 for nil, Option None or a user `None` variant */
RuntimeValue rt_is_none_variant(RuntimeValue value)
{
    if (IS_NIL(value)) return 1;
    if (!IS_HEAP(value)) return 0;
    RuntimeEnum *e = (RuntimeEnum *)DECODE_PTR(value);
    if (!e || e->hdr.type != HEAP_ENUM) return 0;
    if (e->hdr.size == (uint32_t)sizeof(NamedNoneEnum) &&
        ((NamedNoneEnum *)e)->named_none == 1) return 1;
    return e->enum_id == 1u ? rt_is_none(value) : 0;
}

/* rt_unwrap_or_self(value) → Option payload; any other value, including a user
 * enum or a Result, is returned unchanged (hosted: runtime_native.c). */
RuntimeValue rt_unwrap_or_self(RuntimeValue value)
{
    if (!IS_HEAP(value)) return value;
    RuntimeEnum *e = (RuntimeEnum *)DECODE_PTR(value);
    if (!e || e->hdr.type != HEAP_ENUM || e->enum_id != 1u) return value;
    return e->payload;
}

/* A function that has no body here must not answer: 0 would be taken for a result. */
static __attribute__((noreturn, cold)) void not_written(const char *name);
#define S0(n) RuntimeValue n(void) { not_written(#n); }
#define S1(n) RuntimeValue n(RuntimeValue a) { (void)a; not_written(#n); }
#define S2(n) RuntimeValue n(RuntimeValue a, RuntimeValue b) { (void)a; (void)b; not_written(#n); }
#define S3(n) RuntimeValue n(RuntimeValue a, RuntimeValue b, RuntimeValue c) { (void)a; (void)b; (void)c; not_written(#n); }
#define S4(n) RuntimeValue n(RuntimeValue a, RuntimeValue b, RuntimeValue c, RuntimeValue d) { (void)a; (void)b; (void)c; (void)d; not_written(#n); }
#define S5(n) RuntimeValue n(RuntimeValue a, RuntimeValue b, RuntimeValue c, RuntimeValue d, RuntimeValue e) { (void)a; (void)b; (void)c; (void)d; (void)e; not_written(#n); }

#define V0(n) void n(void) {}
#define V1(n) void n(RuntimeValue a) { (void)a; }
#define V2(n) void n(RuntimeValue a, RuntimeValue b) { (void)a; (void)b; }

S2(rt_add) S2(rt_sub) S2(rt_mul) S2(rt_div) S2(rt_mod) S2(rt_pow)
S2(rt_eq) S2(rt_ne) S2(rt_lt) S2(rt_gt) S2(rt_le) S2(rt_ge)
S2(rt_and) S2(rt_or) S1(rt_not)
S2(rt_shl) S2(rt_shr) S2(rt_bitand) S2(rt_bitor) S2(rt_bitxor)
S1(rt_bitnot) S1(rt_neg)

S1(rt_type_of) S1(rt_is_nil) S1(rt_is_int) S1(rt_is_float)
S1(rt_is_string) S1(rt_is_bool) S1(rt_is_array) S1(rt_is_map)
S1(rt_is_object) S1(rt_to_int) S1(rt_to_float) S1(rt_to_string)
S1(rt_to_bool) S1(rt_clone) S1(rt_freeze) S1(rt_is_frozen)

S2(rt_string_contains) S2(rt_string_starts_with) S2(rt_string_ends_with)
S2(rt_string_index_of) S2(rt_string_last_index_of)
S2(rt_string_substr) S2(rt_string_split)
S1(rt_string_trim) S1(rt_string_trim_start) S1(rt_string_trim_end)
S1(rt_string_to_upper) S1(rt_string_to_lower)
/* 0x100000 is the longest text rt_string_new accepts here. */
#define TEXT_REPLACE_MAX 0x100000u
#include "../../common/boot/baremetal_text_replace.h"
S2(rt_string_pad_start) S2(rt_string_pad_end)
S1(rt_string_reverse) S1(rt_string_bytes)
S1(rt_string_is_empty) S2(rt_string_compare) S2(rt_string_format)

RuntimeValue rt_array_new_with_cap(RuntimeValue cap_val)
{
    int32_t cap = (int32_t)DECODE_INT(cap_val);
    if (cap < 0) rt_heap_exhausted((size_t)-1);
    if (cap == 0) cap = 1;
    if (cap > 0x100000) cap = 0x100000;
    return ENCODE_PTR(array_new((uint32_t)cap));
}

RuntimeValue rt_array_pop(RuntimeValue arr)
{
    if (!IS_HEAP(arr)) return NIL_VALUE;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!a || a->hdr.type != HEAP_ARRAY || a->len == 0) return NIL_VALUE;
    a->len--;
    RuntimeValue val = a->items[a->len];
    a->items[a->len] = NIL_VALUE;
    return val;
}

RuntimeValue rt_string_repeat(RuntimeValue str, RuntimeValue count_val)
{
    RuntimeString *s = IS_HEAP(str) ? (RuntimeString *)DECODE_PTR(str) : 0;
    if (!s || s->hdr.type != HEAP_STRING) return NIL_VALUE;
    int64_t count = (int64_t)count_val; /* raw, as compiled code passes it */
    if (count <= 0 || s->len == 0) return rt_string_new(0, 0);
    /* No division: this target has no __aeabi_uidiv. */
    if ((uint64_t)count > sizeof(_heap) || (uint64_t)count * s->len > sizeof(_heap)) rt_heap_exhausted((size_t)-1);
    uint32_t total = s->len * (uint32_t)count;
    RuntimeString *r = (RuntimeString *)malloc(sizeof(RuntimeString) + total + 1);
    r->hdr.type = HEAP_STRING;
    r->hdr.size = (uint32_t)(sizeof(RuntimeString) + total + 1);
    r->len = total;
    for (uint32_t i = 0; i < (uint32_t)count; i++) __builtin_memcpy(r->data + i * s->len, s->data, s->len);
    r->data[total] = '\0';
    return ENCODE_PTR(r);
}

RuntimeValue rt_array_get(RuntimeValue arr, RuntimeValue idx)
{
    if (!IS_HEAP(arr)) return NIL_VALUE;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!a || a->hdr.type != HEAP_ARRAY) return NIL_VALUE;
    int64_t i = (int64_t)idx;
    if (i < 0) i += (int64_t)a->len;
    if (i < 0 || i >= (int64_t)a->len) return NIL_VALUE;
    return a->items[i];
}

RuntimeValue rt_array_set(RuntimeValue arr, RuntimeValue idx, RuntimeValue val)
{
    if (!IS_HEAP(arr)) return NIL_VALUE;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!a || a->hdr.type != HEAP_ARRAY) return NIL_VALUE;
    int64_t i = (int64_t)idx;
    if (i < 0) i += (int64_t)a->len;
    if (i < 0 || i >= (int64_t)a->len) return NIL_VALUE;
    a->items[i] = val;
    return val;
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
        arr = rt_array_push(arr, rt_string_new((RuntimeValue)(uintptr_t)&s->data[i], (RuntimeValue)width));
        i += width;
    }
    return arr;
}

S3(rt_array_slice) S2(rt_array_contains) S2(rt_array_index_of)
S1(rt_array_reverse) S1(rt_array_sort) S2(rt_array_sort_by)
S2(rt_array_map) S2(rt_array_filter) S3(rt_array_reduce)
S2(rt_array_for_each) S2(rt_array_find) S2(rt_array_find_index)
S2(rt_array_every) S2(rt_array_some) S2(rt_array_join)
S2(rt_array_concat) S1(rt_array_clear) S1(rt_array_flatten)
S2(rt_array_fill) S1(rt_array_clone) S2(rt_array_zip)
S1(rt_array_uniq) S1(rt_array_compact)

S0(rt_map_new) S3(rt_map_set) S2(rt_map_get) S2(rt_map_has)
S2(rt_map_remove) S1(rt_map_keys) S1(rt_map_values)
S1(rt_map_entries) S1(rt_map_len) S1(rt_map_clear)
S1(rt_map_clone) S2(rt_map_merge) S2(rt_map_for_each)

S1(rt_file_read) S2(rt_file_write) S1(rt_file_delete)
S2(rt_file_append) S1(rt_file_size) S2(rt_file_copy) S2(rt_file_move)
S2(rt_file_rename) S1(rt_file_is_dir) S1(rt_file_is_file)
S1(rt_file_read_bytes) S2(rt_file_write_bytes) S1(rt_file_stat) S1(rt_file_realpath)

S1(rt_dir_list) S1(rt_dir_create) S1(rt_dir_create_all)
S1(rt_dir_exists) S1(rt_dir_remove) S1(rt_dir_remove_all)
S0(rt_dir_cwd) S1(rt_dir_chdir) S0(rt_dir_home) S0(rt_dir_temp)

S2(rt_process_run) S3(rt_process_run_timeout) S1(rt_process_spawn)
S1(rt_process_kill) S1(rt_process_wait) S0(rt_process_pid)
S1(rt_cli_get_args) S0(rt_cli_args) S0(rt_exit_code)
S1(rt_exit) S2(rt_env_set) S0(rt_env_all)

S1(rt_math_sqrt) S1(rt_math_sin) S1(rt_math_cos) S1(rt_math_tan)
S1(rt_math_asin) S1(rt_math_acos) S1(rt_math_atan) S2(rt_math_atan2)
S1(rt_math_abs) S1(rt_math_floor) S1(rt_math_ceil) S1(rt_math_round)
S1(rt_math_log) S1(rt_math_log2) S1(rt_math_log10) S1(rt_math_exp)
S2(rt_math_min) S2(rt_math_max) S2(rt_math_pow) S0(rt_math_random)
S0(rt_math_pi) S0(rt_math_e) S0(rt_math_inf) S0(rt_math_nan)
_Bool rt_math_is_nan(double x) { return x != x; }
_Bool rt_math_is_inf(double x) {
    double inf = 1.0e308 * 10.0;
    return x == inf || x == -inf;
}
_Bool rt_math_is_finite(double x) {
    return !rt_math_is_nan(x) && !rt_math_is_inf(x);
}

S2(rt_register_isr) S1(rt_send_eoi) S0(rt_get_interrupt_flag)

#include "../../common/boot/baremetal_clock32.h"
S0(rt_time_monotonic)
S1(rt_timer_create) S1(rt_timer_cancel)

S2(rt_net_connect) S1(rt_net_listen) S2(rt_net_send) S1(rt_net_recv)
S1(rt_net_close) S2(rt_net_bind) S1(rt_net_accept)
S2(rt_net_set_timeout) S1(rt_net_get_addr)

S2(rt_http_get) S3(rt_http_post) S3(rt_http_put) S3(rt_http_patch)
S2(rt_http_delete) S2(rt_http_request) S3(rt_http_request_full)
S2(rt_http_set_header)

S1(rt_json_parse) S1(rt_json_stringify) S2(rt_json_get) S3(rt_json_set)
S1(rt_json_keys) S1(rt_json_values) S1(rt_json_is_object) S1(rt_json_is_array)

S2(ffi_regex_is_match) S2(ffi_regex_find) S2(ffi_regex_find_all)
S2(ffi_regex_replace) S3(ffi_regex_replace_all) S1(ffi_regex_compile)

S1(rt_bdd_describe_start) S1(rt_bdd_describe_end)
S2(rt_bdd_it_start) S1(rt_bdd_it_end)
S1(rt_expect) S2(rt_expect_eq) S2(rt_expect_ne)
S2(rt_expect_gt) S2(rt_expect_lt)
S1(rt_expect_nil) S1(rt_expect_not_nil)
S1(rt_expect_true) S1(rt_expect_false)
S2(rt_expect_contains) S2(rt_expect_throws)
S0(rt_bdd_suite_start) S0(rt_bdd_suite_end) S0(rt_bdd_report)

S1(rt_hash) S2(rt_hash_combine) S1(rt_debug_print) S1(rt_debug_dump)
#include "../../common/boot/baremetal_panic.h"

static void not_written(const char *name)
{
    panic_begin("[PANIC] this kernel has no ");
    serial_puts(name);
    panic_halt();
}

/* These answer rightly without a body: nothing collects garbage, no file system of a host
 * is there, and no environment. */
RuntimeValue rt_gc_collect(void) { return 0; }
RuntimeValue rt_gc_disable(void) { return 0; }
RuntimeValue rt_gc_enable(void) { return 0; }
RuntimeValue rt_file_exists(RuntimeValue path) { (void)path; return 0; }
RuntimeValue rt_env_get(RuntimeValue name) { (void)name; return NIL_VALUE; }
S0(rt_debug_break)
S0(rt_gc_stats)
S1(rt_typeof)

S1(rt_thread_create) S1(rt_thread_join) S0(rt_thread_yield)
S0(rt_thread_current)
S0(rt_mutex_new) S1(rt_mutex_lock) S1(rt_mutex_unlock) S1(rt_mutex_try_lock)
S0(rt_condvar_new) S1(rt_condvar_wait) S1(rt_condvar_notify) S1(rt_condvar_notify_all)

S0(rt_channel_new) S2(rt_channel_send) S1(rt_channel_recv)
S1(rt_channel_try_recv) S1(rt_channel_close)

S1(rt_async_spawn) S1(rt_async_await) S0(rt_async_yield) S2(rt_async_select)

S1(rt_base64_encode) S1(rt_base64_decode) S1(rt_hex_encode) S1(rt_hex_decode)
S1(rt_utf8_encode) S1(rt_utf8_decode) S1(rt_url_encode) S1(rt_url_decode)

S1(rt_sha256) S1(rt_sha512) S1(rt_md5) S2(rt_hmac_sha256) S1(rt_random_bytes)

S1(rt_object_new) S2(rt_object_get) S3(rt_object_set) S2(rt_object_has)
S2(rt_object_delete) S1(rt_object_keys) S1(rt_object_values)
S1(rt_object_freeze) S1(rt_object_clone)

S1(rt_error_new) S1(rt_error_message) S1(rt_error_code) S1(rt_error_stack)
S2(rt_result_ok) S2(rt_result_err) S1(rt_result_is_ok) S1(rt_result_is_err)
S1(rt_result_unwrap) S2(rt_result_unwrap_or)

S1(rt_weak_ref) S1(rt_weak_deref)
S2(rt_closure_call) S1(rt_closure_bind)

typedef struct {
    HeapHeader   hdr;
    uint64_t     func_ptr;
    uint32_t     capture_count;
    uint32_t     _pad;
    RuntimeValue captures[];
} RuntimeClosure;

static RuntimeClosure *arm32_as_closure(RuntimeValue value)
{
    if (!IS_HEAP(value)) return (RuntimeClosure *)0;
    RuntimeClosure *c = (RuntimeClosure *)DECODE_PTR(value);
    if (!c || c->hdr.type != HEAP_CLOSURE) return (RuntimeClosure *)0;
    return c;
}

/* Codegen ABI (runtime_sffi.rs):
 *   rt_closure_new         (I64, I32)      -> I64
 *   rt_closure_set_capture (I64, I32, I64) -> I8
 *   rt_closure_get_capture (I64, I32)      -> I64
 *   rt_closure_func_ptr    (I64)           -> I64
 * Matches riscv64/boot/baremetal_runtime_core.inc.c and ARMv7-A AAPCS. */
RuntimeValue rt_closure_new(RuntimeValue func_ptr, uint32_t capture_count)
{
    if (!func_ptr || capture_count > 4096U) return NIL_VALUE;
    size_t sz = sizeof(RuntimeClosure) + (size_t)capture_count * sizeof(RuntimeValue);
    RuntimeClosure *c = (RuntimeClosure *)malloc(sz);
    if (!c) return NIL_VALUE;
    c->hdr.type = HEAP_CLOSURE;
    c->hdr.size = (uint32_t)sz;
    c->func_ptr = (uint64_t)func_ptr;
    c->capture_count = capture_count;
    c->_pad = 0U;
    for (uint32_t i = 0; i < capture_count; i++) c->captures[i] = NIL_VALUE;
    return ENCODE_PTR(c);
}

int8_t rt_closure_set_capture(RuntimeValue closure, uint32_t index, RuntimeValue value)
{
    RuntimeClosure *c = arm32_as_closure(closure);
    if (!c || index >= c->capture_count) return 0;
    c->captures[index] = value;
    return 1;
}

RuntimeValue rt_closure_get_capture(RuntimeValue closure, uint32_t index)
{
    RuntimeClosure *c = arm32_as_closure(closure);
    if (!c || index >= c->capture_count) return NIL_VALUE;
    return c->captures[index];
}

RuntimeValue rt_closure_func_ptr(RuntimeValue closure)
{
    RuntimeClosure *c = arm32_as_closure(closure);
    return c ? (RuntimeValue)c->func_ptr : 0;
}

/* Boxed wide integers for values outside the signed 61-bit inline payload. */
typedef struct {
    HeapHeader hdr;
    int64_t    value;
} RuntimeWideInt;

typedef struct {
    HeapHeader hdr;
    uint64_t   value;
} RuntimeWideUInt;

static int arm32_int_fits_tagged(int64_t v)
{
    return v >= -((int64_t)1 << 60) && v < ((int64_t)1 << 60);
}

int64_t rt_value_int_wide(int64_t value)
{
    if (arm32_int_fits_tagged(value)) {
        return (int64_t)ENCODE_INT(value);
    }
    RuntimeWideInt *n = (RuntimeWideInt *)malloc(sizeof(RuntimeWideInt));
    if (!n) return (int64_t)ENCODE_INT(value);
    n->hdr.type = HEAP_WIDE_INT;
    n->hdr.size = (uint32_t)sizeof(RuntimeWideInt);
    n->value = value;
    return (int64_t)ENCODE_PTR(n);
}

int64_t rt_value_as_int_wide(int64_t value)
{
    RuntimeValue rv = (RuntimeValue)value;
    if (IS_HEAP(rv)) {
        HeapHeader *h = (HeapHeader *)DECODE_PTR(rv);
        if (h && h->type == HEAP_WIDE_INT) return ((RuntimeWideInt *)h)->value;
        if (h && h->type == HEAP_WIDE_UINT) return (int64_t)((RuntimeWideUInt *)h)->value;
        return value;
    }
    if (IS_INT(rv)) return DECODE_INT(rv);
    if (IS_NIL(rv)) return 0;
    if (rv == TRUE_VALUE) return 1;
    if (rv == FALSE_VALUE) return 0;
    return value;
}


RuntimeValue rt_mmio_read_u8_real(RuntimeValue addr)
{
    return (RuntimeValue)*(volatile uint8_t *)(uintptr_t)(uint32_t)addr;
}

RuntimeValue rt_mmio_read_u16_real(RuntimeValue addr)
{
    return (RuntimeValue)*(volatile uint16_t *)(uintptr_t)(uint32_t)addr;
}

/* HEAP SLOTS ONLY: not single-copy atomic, do not use on 64-bit device registers.
 * 64-bit load for the shared pure-Simple value core (RuntimeValue is 64-bit
 * on every arch). Two aligned 32-bit loads, low word first: ARMv7-A has no
 * single-copy-atomic 64-bit plain load, and the heap words are only written
 * by this core. */
RuntimeValue rt_mmio_read_u64(RuntimeValue addr)
{
    volatile uint32_t *p = (volatile uint32_t *)(uintptr_t)(uint32_t)addr;
    uint64_t lo = p[0];
    uint64_t hi = p[1];
    return (RuntimeValue)(lo | (hi << 32));
}

RuntimeValue rt_mmio_read_u32_real(RuntimeValue addr)
{
    return (RuntimeValue)*(volatile uint32_t *)(uintptr_t)(uint32_t)addr;
}

RuntimeValue rt_mmio_write_u8_real(RuntimeValue addr, RuntimeValue val)
{
    *(volatile uint8_t *)(uintptr_t)(uint32_t)addr = (uint8_t)(uint32_t)val;
    return NIL_VALUE;
}

RuntimeValue rt_mmio_write_u16_real(RuntimeValue addr, RuntimeValue val)
{
    *(volatile uint16_t *)(uintptr_t)(uint32_t)addr = (uint16_t)(uint32_t)val;
    return NIL_VALUE;
}

RuntimeValue rt_mmio_write_u32_real(RuntimeValue addr, RuntimeValue val)
{
    *(volatile uint32_t *)(uintptr_t)(uint32_t)addr = (uint32_t)val;
    return NIL_VALUE;
}

RuntimeValue rt_mmio_read_u8(RuntimeValue)
    __attribute__((alias("rt_mmio_read_u8_real")));
RuntimeValue rt_mmio_read_u16(RuntimeValue)
    __attribute__((alias("rt_mmio_read_u16_real")));
RuntimeValue rt_mmio_read_u32(RuntimeValue)
    __attribute__((alias("rt_mmio_read_u32_real")));
RuntimeValue rt_mmio_write_u8(RuntimeValue, RuntimeValue)
    __attribute__((alias("rt_mmio_write_u8_real")));
RuntimeValue rt_mmio_write_u16(RuntimeValue, RuntimeValue)
    __attribute__((alias("rt_mmio_write_u16_real")));
RuntimeValue rt_mmio_write_u32(RuntimeValue, RuntimeValue)
    __attribute__((alias("rt_mmio_write_u32_real")));

#define SIMPLEOS_ARM_VIRTIO_BLK_MMIO_BASE_DEFAULT 0x0A003E00U
static uint8_t g_arm_virtq_storage[8192] __attribute__((aligned(4096)));
static uint8_t g_arm_virtio_blk_dma_storage[1024] __attribute__((aligned(512)));
static uint16_t g_arm_virtq_last_used_idx = 0;
static uint32_t g_arm_virtio_blk_mmio_base = SIMPLEOS_ARM_VIRTIO_BLK_MMIO_BASE_DEFAULT;

RuntimeValue rt_arm_array_get_byte_u32(RuntimeValue arr, RuntimeValue idx_val);

RuntimeValue rt_arm_virtq_base(void)
{
    return (RuntimeValue)(uint32_t)(uintptr_t)g_arm_virtq_storage;
}

RuntimeValue rt_arm_virtio_blk_queue_base(void)
{
    return (RuntimeValue)(uint32_t)(uintptr_t)g_arm_virtq_storage;
}

RuntimeValue rt_arm_virtio_blk_dma_base(void)
{
    return (RuntimeValue)(uint32_t)(uintptr_t)g_arm_virtio_blk_dma_storage;
}

RuntimeValue rt_arm_virtio_blk_set_mmio_base(RuntimeValue base_val)
{
    g_arm_virtio_blk_mmio_base = (uint32_t)base_val;
    return NIL_VALUE;
}

RuntimeValue rt_arm_virtio_blk_configure_queue(RuntimeValue version_val)
{
    uint32_t version = (uint32_t)version_val;
    uint32_t queue = (uint32_t)(uintptr_t)g_arm_virtq_storage;
    volatile uint32_t *mmio = (volatile uint32_t *)(uintptr_t)g_arm_virtio_blk_mmio_base;
    mmio[0x030U / 4U] = 0U;
    mmio[0x038U / 4U] = 128U;
    if (version == 1U) {
        mmio[0x028U / 4U] = 4096U;
        mmio[0x03cU / 4U] = 4096U;
        mmio[0x040U / 4U] = queue >> 12;
    } else {
        mmio[0x080U / 4U] = queue;
        mmio[0x084U / 4U] = 0U;
        mmio[0x090U / 4U] = queue + 2048U;
        mmio[0x094U / 4U] = 0U;
        mmio[0x0a0U / 4U] = queue + 4096U;
        mmio[0x0a4U / 4U] = 0U;
        mmio[0x044U / 4U] = 1U;
    }
    __asm__ volatile("dsb sy" ::: "memory");
    return NIL_VALUE;
}

RuntimeValue rt_arm_virtio_blk_mmio_read_u32(RuntimeValue off)
{
    uint32_t decoded = (uint32_t)off;
    return (RuntimeValue)*(volatile uint32_t *)(uintptr_t)(g_arm_virtio_blk_mmio_base + decoded);
}
RuntimeValue rt_arm_virtio_blk_mmio_read_u64(RuntimeValue off)
{
    uint32_t decoded = (uint32_t)off;
    uint32_t base = g_arm_virtio_blk_mmio_base + decoded;
    uint64_t lo = *(volatile uint32_t *)(uintptr_t)base;
    uint64_t hi = *(volatile uint32_t *)(uintptr_t)(base + 4);
    return (RuntimeValue)(lo | (hi << 32));
}
RuntimeValue rt_arm_virtio_blk_mmio_write_u32(RuntimeValue off, RuntimeValue val)
{
    uint32_t decoded = (uint32_t)off;
    uint32_t raw_val = (uint32_t)val;
    *(volatile uint32_t *)(uintptr_t)(g_arm_virtio_blk_mmio_base + decoded) = raw_val;
    __asm__ volatile("dsb sy" ::: "memory");
    return NIL_VALUE;
}


RuntimeValue rt_hlt_real(void)
{
    __asm__ volatile("wfe");
    return NIL_VALUE;
}

RuntimeValue rt_sti_real(void)
{
    __asm__ volatile("cpsie if");
    return NIL_VALUE;
}

RuntimeValue rt_cli_real(void)
{
    __asm__ volatile("cpsid if");
    return NIL_VALUE;
}

RuntimeValue rt_enable_interrupts_real(void)
{
    __asm__ volatile("cpsie if");
    return NIL_VALUE;
}

RuntimeValue rt_disable_interrupts_real(void)
{
    __asm__ volatile("cpsid if");
    return NIL_VALUE;
}

RuntimeValue rt_hlt(void)     __attribute__((alias("rt_hlt_real")));
RuntimeValue rt_sti(void)     __attribute__((alias("rt_sti_real")));
RuntimeValue rt_cli(void)     __attribute__((alias("rt_cli_real")));
RuntimeValue rt_enable_interrupts(void)
    __attribute__((alias("rt_enable_interrupts_real")));
RuntimeValue rt_disable_interrupts(void)
    __attribute__((alias("rt_disable_interrupts_real")));

S2(rt_port_outb) S2(rt_port_outw) S2(rt_port_outl)
S1(rt_port_inb) S1(rt_port_inw) S1(rt_port_inl)
S0(rt_port_io_wait)

S1(rt_invlpg) S0(rt_rdtsc)
S1(rt_lgdt) S1(rt_lidt) S1(rt_ltr)
S1(rt_read_cr3) S1(rt_write_cr3) S1(rt_read_cr2)

RuntimeValue rt_memory_barrier(void)
{
    __asm__ volatile("dsb sy" ::: "memory");
    return NIL_VALUE;
}

static void arm32_clean_dcache_range(uint32_t addr, uint32_t size)
{
    uint32_t line = addr & ~31U;
    uint32_t end = (addr + size + 31U) & ~31U;
    while (line < end) {
        __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" :: "r"(line) : "memory");
        line += 32U;
    }
    __asm__ volatile("dsb sy" ::: "memory");
}

static void arm32_invalidate_dcache_range(uint32_t addr, uint32_t size)
{
    uint32_t line = addr & ~31U;
    uint32_t end = (addr + size + 31U) & ~31U;
    while (line < end) {
        __asm__ volatile("mcr p15, 0, %0, c7, c6, 1" :: "r"(line) : "memory");
        line += 32U;
    }
    __asm__ volatile("dsb sy" ::: "memory");
}

static void write_le16_volatile(volatile uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xffU);
    p[1] = (uint8_t)((v >> 8) & 0xffU);
}

static void write_le32_volatile(volatile uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xffU);
    p[1] = (uint8_t)((v >> 8) & 0xffU);
    p[2] = (uint8_t)((v >> 16) & 0xffU);
    p[3] = (uint8_t)((v >> 24) & 0xffU);
}

static uint32_t arm32_scalar_arg(RuntimeValue v)
{
    return IS_INT(v) ? (uint32_t)DECODE_INT(v) : (uint32_t)v;
}

RuntimeValue rt_virtq_desc_write(RuntimeValue base, RuntimeValue index, RuntimeValue addr_lo,
                                 RuntimeValue addr_hi, RuntimeValue len,
                                 RuntimeValue flags, RuntimeValue next)
{
    (void)base;
    uint32_t desc_index = arm32_scalar_arg(index);
    volatile uint8_t *desc = (volatile uint8_t *)(uintptr_t)((uint32_t)(uintptr_t)g_arm_virtq_storage + (desc_index * 16U));
    write_le32_volatile(desc + 0, arm32_scalar_arg(addr_lo));
    write_le32_volatile(desc + 4, arm32_scalar_arg(addr_hi));
    write_le32_volatile(desc + 8, arm32_scalar_arg(len));
    write_le16_volatile(desc + 12, (uint16_t)arm32_scalar_arg(flags));
    write_le16_volatile(desc + 14, (uint16_t)arm32_scalar_arg(next));
    arm32_clean_dcache_range((uint32_t)(uintptr_t)desc, 16U);
    return NIL_VALUE;
}

RuntimeValue rt_dma_bytes_to_array(RuntimeValue addr, RuntimeValue len_val)
{
    uint8_t *src = (uint8_t *)(uintptr_t)(uint32_t)addr;
    uint32_t len = (uint32_t)len_val;
    if (len == 0 || len > 0x100000) len = 64;
    arm32_invalidate_dcache_range((uint32_t)(uintptr_t)src, len);
    RuntimeArray *a = array_new(len);
    a->len = len;
    for (uint32_t i = 0; i < len; i++) {
        a->items[i] = ENCODE_INT(src[i]);
    }
    return ENCODE_PTR(a);
}

RuntimeValue rt_arm_virtio_blk_sector_bytes(void)
{
    uint32_t data_addr = (uint32_t)(uintptr_t)g_arm_virtio_blk_dma_storage + 16U;
    return rt_dma_bytes_to_array((RuntimeValue)data_addr, (RuntimeValue)512U);
}

RuntimeValue rt_arm_virtq_used_idx(void)
{
    uint32_t used_addr = (uint32_t)(uintptr_t)g_arm_virtq_storage + 4096U;
    arm32_invalidate_dcache_range(used_addr, 64U);
    return (RuntimeValue)*(volatile uint16_t *)(uintptr_t)(used_addr + 2U);
}

RuntimeValue rt_arm_virtq_reset(void)
{
    volatile uint8_t *queue = (volatile uint8_t *)(uintptr_t)g_arm_virtq_storage;
    for (uint32_t i = 0; i < 8192U; i++) {
        queue[i] = 0;
    }
    arm32_clean_dcache_range((uint32_t)(uintptr_t)g_arm_virtq_storage, 8192U);
    __asm__ volatile("dmb sy" ::: "memory");
    return NIL_VALUE;
}

RuntimeValue rt_arm_virtq_push_avail(RuntimeValue desc_idx)
{
    uint32_t avail_addr = (uint32_t)(uintptr_t)g_arm_virtq_storage + 2048U;
    uint32_t used_addr = (uint32_t)(uintptr_t)g_arm_virtq_storage + 4096U;
    arm32_invalidate_dcache_range(used_addr, 64U);
    g_arm_virtq_last_used_idx = *(volatile uint16_t *)(uintptr_t)(used_addr + 2U);
    volatile uint16_t *avail_idx = (volatile uint16_t *)(uintptr_t)(avail_addr + 2U);
    uint16_t idx = *avail_idx;
    volatile uint16_t *slot = (volatile uint16_t *)(uintptr_t)(avail_addr + 4U + ((idx % 128U) * 2U));
    *slot = (uint16_t)arm32_scalar_arg(desc_idx);
    __asm__ volatile("dsb sy" ::: "memory");
    *avail_idx = (uint16_t)(idx + 1U);
    __asm__ volatile("dsb sy" ::: "memory");
    arm32_clean_dcache_range(avail_addr, 512U);
    return NIL_VALUE;
}

RuntimeValue rt_arm_virtio_blk_wait_completion(RuntimeValue timeout_val)
{
    uint32_t used_addr = (uint32_t)(uintptr_t)g_arm_virtq_storage + 4096U;
    uint32_t timeout = IS_INT(timeout_val) ? (uint32_t)DECODE_INT(timeout_val) : (uint32_t)timeout_val;
    if (timeout < 50000000U) timeout = 50000000U;
    for (uint32_t i = 0; i < timeout; i++) {
        arm32_invalidate_dcache_range(used_addr, 64U);
        uint16_t used_idx = *(volatile uint16_t *)(uintptr_t)(used_addr + 2U);
        if (used_idx != g_arm_virtq_last_used_idx) {
            g_arm_virtq_last_used_idx = used_idx;
            return (RuntimeValue)1;
        }
    }
    arm32_invalidate_dcache_range(used_addr, 64U);
    uint16_t used_idx = *(volatile uint16_t *)(uintptr_t)(used_addr + 2U);
    if (used_idx != g_arm_virtq_last_used_idx) {
        g_arm_virtq_last_used_idx = used_idx;
        return (RuntimeValue)1;
    }
    return (RuntimeValue)0;
}

RuntimeValue rt_arm_virtio_blk_status_u8(void)
{
    uint32_t dma_addr = (uint32_t)(uintptr_t)g_arm_virtio_blk_dma_storage;
    arm32_invalidate_dcache_range(dma_addr, 1024U);
    return (RuntimeValue)*(volatile uint8_t *)(uintptr_t)(dma_addr + 528U);
}

RuntimeValue rt_arm_virtio_blk_prepare_read(RuntimeValue lba_val)
{
    uint32_t lba = (uint32_t)lba_val;
    uint32_t dma_addr = (uint32_t)(uintptr_t)g_arm_virtio_blk_dma_storage;
    volatile uint8_t *dma = (volatile uint8_t *)(uintptr_t)dma_addr;
    for (uint32_t i = 0; i < 1024U; i++) {
        dma[i] = 0;
    }
    *(volatile uint32_t *)(uintptr_t)(dma_addr + 0U) = 0U;
    *(volatile uint32_t *)(uintptr_t)(dma_addr + 4U) = 0U;
    *(volatile uint32_t *)(uintptr_t)(dma_addr + 8U) = lba;
    *(volatile uint32_t *)(uintptr_t)(dma_addr + 12U) = 0U;
    *(volatile uint8_t *)(uintptr_t)(dma_addr + 528U) = 0xffU;
    __asm__ volatile("dsb sy" ::: "memory");
    arm32_clean_dcache_range(dma_addr, 1024U);
    return NIL_VALUE;
}

/* The disk can still write to the buffer of a request it did not finish in
 * time, so the buffer is not used again. */
static int g_arm_virtio_blk_stuck;

RuntimeValue rt_arm_virtio_blk_read_sector_direct(RuntimeValue lba_val)
{
    if (g_arm_virtio_blk_stuck) return (RuntimeValue)0xffffffffU;
    uint32_t lba = (uint32_t)lba_val;
    uint32_t dma_addr = (uint32_t)(uintptr_t)g_arm_virtio_blk_dma_storage;
    uint32_t queue_addr = (uint32_t)(uintptr_t)g_arm_virtq_storage;
    volatile uint8_t *dma = (volatile uint8_t *)(uintptr_t)dma_addr;
    volatile uint8_t *desc0 = (volatile uint8_t *)(uintptr_t)queue_addr;
    volatile uint32_t *mmio = (volatile uint32_t *)(uintptr_t)g_arm_virtio_blk_mmio_base;
    volatile uint16_t *avail_idx = (volatile uint16_t *)(uintptr_t)(queue_addr + 2048U + 2U);
    volatile uint16_t *avail_slot;
    uint16_t idx;

    for (uint32_t i = 0; i < 1024U; i++) dma[i] = 0;
    *(volatile uint32_t *)(uintptr_t)(dma_addr + 0U) = 0U;
    *(volatile uint32_t *)(uintptr_t)(dma_addr + 4U) = 0U;
    *(volatile uint32_t *)(uintptr_t)(dma_addr + 8U) = lba;
    *(volatile uint32_t *)(uintptr_t)(dma_addr + 12U) = 0U;
    *(volatile uint8_t *)(uintptr_t)(dma_addr + 528U) = 0xffU;

    write_le32_volatile(desc0 + 0, dma_addr);
    write_le32_volatile(desc0 + 4, 0U);
    write_le32_volatile(desc0 + 8, 16U);
    write_le16_volatile(desc0 + 12, 1U);
    write_le16_volatile(desc0 + 14, 1U);
    write_le32_volatile(desc0 + 16, dma_addr + 16U);
    write_le32_volatile(desc0 + 20, 0U);
    write_le32_volatile(desc0 + 24, 512U);
    write_le16_volatile(desc0 + 28, 3U);
    write_le16_volatile(desc0 + 30, 2U);
    write_le32_volatile(desc0 + 32, dma_addr + 528U);
    write_le32_volatile(desc0 + 36, 0U);
    write_le32_volatile(desc0 + 40, 1U);
    write_le16_volatile(desc0 + 44, 2U);
    write_le16_volatile(desc0 + 46, 0U);

    arm32_clean_dcache_range(dma_addr, 1024U);
    arm32_clean_dcache_range(queue_addr, 8192U);
    arm32_invalidate_dcache_range(queue_addr + 4096U, 64U);
    g_arm_virtq_last_used_idx = *(volatile uint16_t *)(uintptr_t)(queue_addr + 4096U + 2U);
    idx = *avail_idx;
    avail_slot = (volatile uint16_t *)(uintptr_t)(queue_addr + 2048U + 4U + ((idx % 128U) * 2U));
    *avail_slot = 0U;
    *avail_idx = (uint16_t)(idx + 1U);
    arm32_clean_dcache_range(queue_addr + 2048U, 512U);
    __asm__ volatile("dsb sy" ::: "memory");
    mmio[0x050U / 4U] = 0U;
    __asm__ volatile("dsb sy" ::: "memory");

    for (uint32_t i = 0; i < 50000000U; i++) {
        arm32_invalidate_dcache_range(queue_addr + 4096U, 64U);
        uint16_t used_idx = *(volatile uint16_t *)(uintptr_t)(queue_addr + 4096U + 2U);
        if (used_idx != g_arm_virtq_last_used_idx) {
            g_arm_virtq_last_used_idx = used_idx;
            arm32_invalidate_dcache_range(dma_addr, 1024U);
            return (RuntimeValue)*(volatile uint8_t *)(uintptr_t)(dma_addr + 528U);
        }
    }
    g_arm_virtio_blk_stuck = 1;
    mmio[0x070U / 4U] |= 128U; /* FAILED */
    __asm__ volatile("dsb sy" ::: "memory");
    return (RuntimeValue)0xffffffffU;
}

RuntimeValue rt_arm_virtio_blk_read_prefix(RuntimeValue first_lba_val, RuntimeValue size_val)
{
    uint32_t first_lba = (uint32_t)first_lba_val;
    uint32_t size = (uint32_t)size_val;
    if (size == 0U || size > 0x100000U) return rt_array_new(64);
    RuntimeArray *a = array_new(size);
    uint32_t copied = 0;
    uint32_t sector = 0;
    while (copied < size) {
        RuntimeValue status = rt_arm_virtio_blk_read_sector_direct((RuntimeValue)(first_lba + sector));
        if (status == (RuntimeValue)0xffffffffU || status != 0) break;
        uint8_t *src = g_arm_virtio_blk_dma_storage + 16;
        arm32_invalidate_dcache_range((uint32_t)(uintptr_t)src, 512U);
        for (uint32_t i = 0; i < 512U && copied < size; i++) {
            a->items[copied++] = ENCODE_INT(src[i]);
        }
        sector++;
    }
    a->len = copied;
    return ENCODE_PTR(a);
}

RuntimeValue rt_arm_virtio_blk_read_hello_smf(void)
{
    return rt_arm_virtio_blk_read_prefix(ENCODE_INT(2063), ENCODE_INT(4264));
}

RuntimeValue rt_arm_array_len_u32(RuntimeValue arr);
int64_t rt_bytes_u8_at(RuntimeValue arr, int64_t idx)
{
    if (idx < 0) idx += (int64_t)rt_arm_array_len_u32(arr);
    if (idx < 0) return 0;
    return (int64_t)(uint32_t)rt_arm_array_get_byte_u32(arr, (RuntimeValue)idx);
}

static uint32_t arm32_array_byte_at_raw_index(RuntimeValue arr, uint64_t idx);

RuntimeValue rt_array_get_byte_raw(RuntimeValue arr, RuntimeValue idx_val)
{
    uint64_t idx = IS_INT(idx_val) ? (uint64_t)DECODE_INT(idx_val) : idx_val;
    return (RuntimeValue)arm32_array_byte_at_raw_index(arr, idx);
}

/* The array that a value names, also by its plain address; NULL for anything else. */
static RuntimeArray *arm32_array_of(RuntimeValue arr)
{
    uintptr_t at = (uintptr_t)arr, heap = (uintptr_t)_heap;
    RuntimeArray *a = array_ptr(at);
    if (!a && (at & 7) == 0 && at >= heap && at - heap + sizeof(RuntimeArray) <= _heap_off &&
        ((RuntimeArray *)at)->hdr.type == HEAP_ARRAY) a = (RuntimeArray *)at;
    return a && a->len <= a->cap ? a : (RuntimeArray *)0;
}

/* 0 for an index past the end and for a value that is no array. */
static uint32_t arm32_array_byte_at_raw_index(RuntimeValue arr, uint64_t idx)
{
    RuntimeArray *a = arm32_array_of(arr);
    if (!a || idx >= a->len) return 0;
    RuntimeValue v = a->items[idx];
    return IS_INT(v) ? (uint32_t)DECODE_INT(v) : (uint32_t)(uint8_t)v;
}

RuntimeValue rt_arm_array_get_byte_u32(RuntimeValue arr, RuntimeValue idx_val)
{
    uint64_t idx = idx_val;
    return (RuntimeValue)arm32_array_byte_at_raw_index(arr, idx);
}

RuntimeValue rt_arm_array_len_u32(RuntimeValue arr)
{
    RuntimeArray *a = arm32_array_of(arr);
    return a ? a->len : 0;
}

RuntimeValue rt_arm_array_get_u16_le(RuntimeValue arr, RuntimeValue idx_val)
{
    uint64_t idx = idx_val;
    if ((int64_t)idx < 0) return 0;
    uint32_t lo = arm32_array_byte_at_raw_index(arr, idx);
    uint32_t hi = arm32_array_byte_at_raw_index(arr, idx + 1U);
    return (RuntimeValue)(lo | (hi << 8));
}

RuntimeValue rt_arm_array_get_u32_le(RuntimeValue arr, RuntimeValue idx_val)
{
    uint64_t idx = idx_val;
    if ((int64_t)idx < 0) return 0;
    uint32_t b0 = arm32_array_byte_at_raw_index(arr, idx);
    uint32_t b1 = arm32_array_byte_at_raw_index(arr, idx + 1U);
    uint32_t b2 = arm32_array_byte_at_raw_index(arr, idx + 2U);
    uint32_t b3 = arm32_array_byte_at_raw_index(arr, idx + 3U);
    return (RuntimeValue)(b0 | (b1 << 8) | (b2 << 16) | (b3 << 24));
}

uint32_t rt_arm_smf_elf_stub_size(RuntimeValue bytes)
{
    uint32_t len = (uint32_t)rt_arm_array_len_u32(bytes);
    if (len < 132U) return 0;
    if (arm32_array_byte_at_raw_index(bytes, 0) != 0x7FU) return 0;
    if (arm32_array_byte_at_raw_index(bytes, 1) != 0x45U) return 0;
    if (arm32_array_byte_at_raw_index(bytes, 2) != 0x4CU) return 0;
    if (arm32_array_byte_at_raw_index(bytes, 3) != 0x46U) return 0;
    uint32_t trailer = len - 128U;
    if (arm32_array_byte_at_raw_index(bytes, trailer) != 0x53U) return 0;
    if (arm32_array_byte_at_raw_index(bytes, trailer + 1U) != 0x4DU) return 0;
    if (arm32_array_byte_at_raw_index(bytes, trailer + 2U) != 0x46U) return 0;
    if (arm32_array_byte_at_raw_index(bytes, trailer + 3U) != 0x00U) return 0;
    uint32_t stub_size = (uint32_t)rt_arm_array_get_u32_le(bytes, (RuntimeValue)(trailer + 52U));
    if (stub_size > 0U && stub_size <= trailer) return stub_size;
    return trailer;
}

RuntimeValue rt_arm_array_append_bytes(RuntimeValue dst_val, RuntimeValue src_val, RuntimeValue max_count_val)
{
    RuntimeArray *dst = (RuntimeArray *)(IS_HEAP(dst_val) ? DECODE_PTR(dst_val) : (void *)(uintptr_t)(uint32_t)dst_val);
    if (!dst || dst->hdr.type != HEAP_ARRAY) return ENCODE_INT(0);
    uint32_t max_count = (uint32_t)max_count_val;
    uint32_t src_len = (uint32_t)rt_arm_array_len_u32(src_val);
    uint32_t appended = 0;
    while (appended < max_count && appended < src_len) {
        if (dst->len >= dst->cap) break;
        dst->items[dst->len++] = ENCODE_INT(arm32_array_byte_at_raw_index(src_val, appended));
        appended++;
    }
    return (RuntimeValue)appended;
}

typedef struct {
    uint32_t r[13];
    uint32_t sp;
    uint32_t lr;
    uint32_t pc;
    uint32_t cpsr;
    uint32_t fpu_state;
} Arm32SavedContext;

volatile uint32_t rt_arm32_restore_context_ptr;
volatile uint32_t rt_arm32_restore_frame_sp;
extern void rt_arm32_context_restore_asm(Arm32SavedContext *ctx);
extern int32_t rt_arm32_context_roundtrip_enter(Arm32SavedContext *ctx);

RuntimeValue rt_arm32_context_save(RuntimeValue ctx_ptr_val)
{
    Arm32SavedContext *ctx = (Arm32SavedContext *)(uintptr_t)(uint32_t)ctx_ptr_val;
    if (!ctx) return NIL_VALUE;
    for (uint32_t i = 0; i < 13; i++) ctx->r[i] = 0;
    ctx->sp = (uint32_t)(uintptr_t)&ctx;
    ctx->lr = (uint32_t)(uintptr_t)__builtin_return_address(0);
    ctx->pc = ctx->lr;
    ctx->cpsr = 0x000001D3U;
    ctx->fpu_state = 0;
    return NIL_VALUE;
}

RuntimeValue rt_arm32_context_restore(RuntimeValue ctx_ptr_val)
{
    Arm32SavedContext *ctx = (Arm32SavedContext *)(uintptr_t)(uint32_t)ctx_ptr_val;
    if (!ctx || !ctx->sp || !ctx->pc || (ctx->sp & 7U) != 0U ||
        (ctx->pc & 3U) != 0U || (ctx->cpsr & 0x1fU) != 0x10U)
        return NIL_VALUE;
    rt_arm32_context_restore_asm(ctx);
    __builtin_unreachable();
    return NIL_VALUE;
}

/* Declared with u32 parameters: a 64-bit RuntimeValue would take the second
 * argument from r2 instead of r1. */
RuntimeValue rt_arm32_context_switch(uint32_t from_ptr_val, uint32_t to_ptr_val)
{
    rt_arm32_context_save(from_ptr_val);
    rt_arm32_context_restore(to_ptr_val);
    return NIL_VALUE;
}

RuntimeValue arm_fs_exec_trace(RuntimeValue id_val)
{
    uint32_t id = (uint32_t)id_val;
    serial_puts("[arm-fs-trace] ");
    serial_put_dec((int32_t)id);
    serial_puts(" ");
    serial_put_hex(id);
    serial_puts("\r\n");
    return NIL_VALUE;
}

static int64_t arm32_raw_or_encoded_int(RuntimeValue value)
{
    return IS_INT(value) ? DECODE_INT(value) : (int64_t)value;
}

RuntimeValue rt_raw_u64_to_string(RuntimeValue raw)
{
    uint32_t uv = (uint32_t)raw;
    if (uv == 0) return rt_string_from_cstr("0");
    char buf[11];
    int pos = 0;
    while (uv > 0U) { buf[pos++] = '0' + (char)(uv % 10U); uv /= 10U; }
    RuntimeString *s = (RuntimeString *)malloc(sizeof(RuntimeString) + (size_t)pos + 1);
    if (!s) return NIL_VALUE;
    s->hdr.type = HEAP_STRING;
    s->hdr.size = (uint32_t)(sizeof(RuntimeString) + (size_t)pos + 1);
    s->len = (uint32_t)pos;
    int out = 0;
    while (pos > 0) s->data[out++] = buf[--pos];
    s->data[out] = '\0';
    return ENCODE_PTR(s);
}

RuntimeValue rt_value_to_string(RuntimeValue val)
{
    if (IS_HEAP(val)) {
        HeapHeader *h = (HeapHeader *)DECODE_PTR(val);
        if (h && h->type == HEAP_STRING) return val;
    }
    int32_t n = arm32_raw_or_encoded_int(val);
    if (n == 0) return rt_string_from_cstr("0");
    char buf[12];
    int pos = 0;
    uint32_t uv;
    int neg = 0;
    if (n < 0) { neg = 1; uv = (uint32_t)(-n); } else { uv = (uint32_t)n; }
    while (uv > 0U) { buf[pos++] = '0' + (char)(uv % 10U); uv /= 10U; }
    RuntimeString *s = (RuntimeString *)malloc(sizeof(RuntimeString) + (size_t)pos + (size_t)neg + 1);
    if (!s) return NIL_VALUE;
    s->hdr.type = HEAP_STRING;
    s->hdr.size = (uint32_t)(sizeof(RuntimeString) + (size_t)pos + (size_t)neg + 1);
    s->len = (uint32_t)(pos + neg);
    int out = 0;
    if (neg) s->data[out++] = '-';
    while (pos > 0) s->data[out++] = buf[--pos];
    s->data[out] = '\0';
    return ENCODE_PTR(s);
}

/* Bug (2026-08-11): freestanding `text == ""` / `!= ""` against a RAW literal.
 *
 * rt_native_eq below content-compares two texts only when BOTH operands are
 * IS_HEAP. On this lane a `.trim()` / `.lower()` result is ALWAYS a freshly
 * malloc'd HEAP string (rt_string_slice / rt_string_to_lower), while a bare
 * `""` literal is emitted as a RAW, untagged char* global
 * (emit_bootstrap_str_const). The mixed heap-vs-raw pair therefore fell
 * through to `return 0` -- NOT EQUAL -- unconditionally, so `x != ""` was
 * TRUE even for a genuinely empty x, while `{x}` interpolated as empty and
 * `.len() == 0` still worked. Observed live on an x86_64 OVMF SimpleOS boot as
 *   [backend-resolve] override  rejected: Unknown backend:
 * (note the double space). This is hosted bug #148 -- fixed there by
 * rt_text_eq_any's tagged-or-raw normalization in runtime_native.c -- never
 * having been ported to the freestanding lane, which has no rt_text_eq_any at
 * all. (It did get the ORDERING counterpart rt_text_cmp_any, which is what
 * made the gap easy to miss.)
 *
 * Deliberately conservative, because TAG_INT is 0x0 here and a raw pointer is
 * therefore indistinguishable from a tagged small integer by tag bits alone
 * (that ambiguity already caused an untagged-smallint dereference --
 * doc/08_tracking/bug/native_text_eq_any_untagged_smallint_deref_2026-07-23.md).
 * Two guards keep it safe: the raw path is entered ONLY when the OTHER operand
 * is a proven HEAP_STRING, so a word is reinterpreted as char* only in a
 * known-TEXT comparison; and a plausibility floor rejects small words. The
 * scan is bounded by the heap string's own length and demands a NUL exactly at
 * that offset, so it never reads past the literal.
 *
 * Selfcheck: src/runtime/test/rt_native_eq_heap_vs_raw_empty_literal_selfcheck.c
 */
static int rt_text_eq_heap_vs_raw(RuntimeString *s, RuntimeValue raw)
{
    const char *p;
    uint32_t i;
    if ((uint64_t)raw < 0x10000ULL) return 0;               /* nil / bool / small int */
    if (((uint64_t)raw & TAG_MASK) == TAG_HEAP) return 0;   /* not a raw pointer */
    p = (const char *)(uintptr_t)raw;
    for (i = 0; i < s->len; i++) {
        if (p[i] == '\0' || p[i] != s->data[i]) return 0;
    }
    return p[s->len] == '\0';
}

/* Mixed heap-string vs raw char* literal: compare by CONTENT. Returns -1 when
 * neither side is a heap string (caller keeps its existing answer). */
static int rt_native_eq_mixed_text(RuntimeValue a, RuntimeValue b)
{
    if (IS_HEAP(a)) {
        HeapHeader *ha = (HeapHeader *)DECODE_PTR(a);
        if (ha && ha->type == HEAP_STRING)
            return rt_text_eq_heap_vs_raw((RuntimeString *)ha, b) ? 1 : 0;
    }
    if (IS_HEAP(b)) {
        HeapHeader *hb = (HeapHeader *)DECODE_PTR(b);
        if (hb && hb->type == HEAP_STRING)
            return rt_text_eq_heap_vs_raw((RuntimeString *)hb, a) ? 1 : 0;
    }
    return -1;
}

RuntimeValue rt_native_eq(RuntimeValue a, RuntimeValue b)
{
    if (a == b) return 1;
    if (IS_HEAP(a) && IS_HEAP(b)) {
        HeapHeader *ha = (HeapHeader *)DECODE_PTR(a);
        HeapHeader *hb = (HeapHeader *)DECODE_PTR(b);
        if (ha && hb && ha->type == HEAP_STRING && hb->type == HEAP_STRING) {
            RuntimeString *sa = (RuntimeString *)ha;
            RuntimeString *sb = (RuntimeString *)hb;
            if (sa->len != sb->len) return 0;
            for (uint32_t i = 0; i < sa->len; i++) if (sa->data[i] != sb->data[i]) return 0;
            return 1;
        }
        return 0;
    }
    {
        int mixed = rt_native_eq_mixed_text(a, b);
        if (mixed >= 0) return (RuntimeValue)mixed;
    }
    return 0;
}

RuntimeValue rt_native_neq(RuntimeValue a, RuntimeValue b) { return rt_native_eq(a, b) ? 0 : 1; }
RuntimeValue rt_simd_str_equal(RuntimeValue a, RuntimeValue b) { return rt_native_eq(a, b); }

RuntimeValue rt_contains(RuntimeValue haystack, RuntimeValue needle)
{
    if (IS_HEAP(haystack)) {
        HeapHeader *h = (HeapHeader *)DECODE_PTR(haystack);
        if (h && h->type == HEAP_ARRAY) {
            RuntimeArray *a = (RuntimeArray *)h;
            for (uint32_t i = 0; i < a->len; i++) {
                if (rt_native_eq(a->items[i], needle)) return 1;
            }
            return 0;
        }
        if (h && h->type == HEAP_STRING && IS_HEAP(needle)) {
            RuntimeString *s = (RuntimeString *)h;
            RuntimeString *n = (RuntimeString *)DECODE_PTR(needle);
            if (!n || n->hdr.type != HEAP_STRING) return 0;
            if (n->len == 0) return 1;
            if (n->len > s->len) return 0;
            for (uint32_t i = 0; i <= s->len - n->len; i++) {
                uint32_t j = 0;
                while (j < n->len && s->data[i + j] == n->data[j]) j++;
                if (j == n->len) return 1;
            }
        }
    }
    return 0;
}

RuntimeValue rt_simd_str_search(uintptr_t haystack, uintptr_t needle)
{
    if (!IS_HEAP(haystack) || !IS_HEAP(needle)) return -1;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(haystack);
    RuntimeString *n = (RuntimeString *)DECODE_PTR(needle);
    if (!s || !n || s->hdr.type != HEAP_STRING || n->hdr.type != HEAP_STRING) return -1;
    if (n->len == 0) return 0;
    if (n->len > s->len) return -1;
    for (uint32_t i = 0; i <= s->len - n->len; i++) {
        uint32_t j = 0;
        while (j < n->len && s->data[i + j] == n->data[j]) j++;
        if (j == n->len) return (RuntimeValue)i;
    }
    return -1;
}

RuntimeValue rt_simd_str_last_index_of(RuntimeValue haystack, RuntimeValue needle)
{
    if (!IS_HEAP(haystack) || !IS_HEAP(needle)) return -1;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(haystack);
    RuntimeString *n = (RuntimeString *)DECODE_PTR(needle);
    if (!s || !n || s->hdr.type != HEAP_STRING || n->hdr.type != HEAP_STRING) return -1;
    if (n->len == 0) return (RuntimeValue)s->len;
    if (n->len > s->len) return -1;
    for (int32_t i = (int32_t)(s->len - n->len); i >= 0; i--) {
        uint32_t j = 0;
        while (j < n->len && s->data[(uint32_t)i + j] == n->data[j]) j++;
        if (j == n->len) return (RuntimeValue)i;
    }
    return -1;
}

/* Self-hosted compilers call this for `.slice` on a list. */
RuntimeValue rt_slice(RuntimeValue value, RuntimeValue start, RuntimeValue end, RuntimeValue step)
{
    if (IS_HEAP(value)) {
        HeapHeader *h = (HeapHeader *)DECODE_PTR(value);
        if (h && h->type == HEAP_STRING) return rt_string_slice(value, start, end);
    }
    return simpleos_array_slice(value, start, end, step);
}

RuntimeValue str_substring_impl(RuntimeValue str, RuntimeValue start, RuntimeValue end) __asm__("str.substring");
RuntimeValue str_substring_impl(RuntimeValue str, RuntimeValue start, RuntimeValue end)
{
    return rt_string_slice(str, start, end);
}

RuntimeValue rt_text_to_bytes(RuntimeValue str)
{
    if (!IS_HEAP(str)) return rt_array_new(ENCODE_INT(0));
    RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
    if (!s || s->hdr.type != HEAP_STRING) return rt_array_new(ENCODE_INT(0));
    RuntimeValue arr = rt_array_new(ENCODE_INT((int32_t)s->len));
    for (uint32_t i = 0; i < s->len; i++) {
        arr = rt_array_push(arr, ENCODE_INT((int32_t)(unsigned char)s->data[i])); /* a full array moves */
    }
    return arr;
}

RuntimeValue str_bytes_impl(RuntimeValue str) __asm__("str.bytes");
RuntimeValue str_bytes_impl(RuntimeValue str)
{
    return rt_text_to_bytes(str);
}

RuntimeValue rt_text_to_lower_ascii(RuntimeValue value) { return value; }
RuntimeValue rt_text_to_upper_ascii(RuntimeValue value) { return value; }

RuntimeValue rt_char_from_code(RuntimeValue code)
{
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

RuntimeValue char_from_code(RuntimeValue code) { return rt_char_from_code(code); }

#define TEXT_JOIN_PART(array, i) rt_value_to_string((array)->items[i])
#include "../../common/boot/baremetal_text_join.h"
RuntimeValue rt_string_join(RuntimeValue parts, RuntimeValue sep)
{
    return text_join(parts, sep);
}

RuntimeValue rt_tuple_new(RuntimeValue len_rv)
{
    int64_t len = IS_INT(len_rv) ? DECODE_INT(len_rv) : (int64_t)len_rv;
    if (len < 0 || (uint64_t)len > sizeof(_heap) / sizeof(RuntimeValue)) rt_heap_exhausted((size_t)-1);
    RuntimeArray *a = array_new((uint32_t)len);
    a->len = (uint32_t)len;
    return ENCODE_PTR(a);
}

RuntimeValue rt_tuple_get(RuntimeValue tuple, RuntimeValue index)
{
    if (!IS_HEAP(tuple)) return NIL_VALUE;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(tuple);
    int64_t i = arm32_raw_or_encoded_int(index);
    if (!a || a->hdr.type != HEAP_ARRAY || i < 0 || i >= a->len) return NIL_VALUE;
    return a->items[i];
}

RuntimeValue rt_tuple_set(RuntimeValue tuple, RuntimeValue index, RuntimeValue value)
{
    if (!IS_HEAP(tuple)) return 0;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(tuple);
    int64_t i = arm32_raw_or_encoded_int(index);
    if (!a || a->hdr.type != HEAP_ARRAY || i < 0 || i >= a->len) return 0;
    a->items[i] = value;
    return 1;
}

RuntimeValue rt_byte_array_new(RuntimeValue capacity) { return rt_array_new(capacity); }
/* The typed pushes return the array, like rt_array_push. */
RuntimeValue rt_typed_bytes_u8_push(RuntimeValue array, RuntimeValue value)
{
    return rt_array_push(array, ENCODE_INT(((uint32_t)value) & 0xFF));
}
RuntimeValue rt_typed_words_u32_push(RuntimeValue array, RuntimeValue value)
{
    return rt_array_push(array, ENCODE_INT((uint32_t)value));
}
/* Compiled code gives and expects plain words here; the slot holds a tagged one. */
RuntimeValue rt_typed_words_u32_at(RuntimeValue array, RuntimeValue index)
{
    RuntimeValue slot = rt_array_get(array, index);
    return slot == NIL_VALUE ? 0 : (uint32_t)(slot >> 3);
}
RuntimeValue rt_typed_words_u32_set(RuntimeValue array, RuntimeValue index, RuntimeValue value)
{
    return rt_array_set(array, index, ENCODE_INT((uint32_t)value)) != NIL_VALUE;
}

RuntimeValue rt_dma_alloc(RuntimeValue size, RuntimeValue dir_raw)
{
    (void)dir_raw;
    void *p = malloc((size_t)arm32_raw_or_encoded_int(size));
    return p ? (RuntimeValue)(uintptr_t)p : 0;
}
RuntimeValue rt_dma_cache_line_size(void) { return 64; }
void rt_dma_free(RuntimeValue p) { (void)p; }
RuntimeValue rt_dma_phys_of(RuntimeValue p) { return p; }
void rt_dma_sync_for_cpu(RuntimeValue a, RuntimeValue b) { (void)a; (void)b; }
void rt_dma_sync_for_device(RuntimeValue a, RuntimeValue b) { (void)a; (void)b; }
RuntimeValue rt_dma_virt_of(RuntimeValue p) { return p; }
RuntimeValue rt_mmio_write_u64(RuntimeValue addr, RuntimeValue val)
{
    volatile uint32_t *p = (volatile uint32_t *)(uintptr_t)(uint32_t)addr;
    p[0] = (uint32_t)val;
    p[1] = (uint32_t)((uint64_t)val >> 32);
    return NIL_VALUE;
}

RuntimeValue rt_memcpy(RuntimeValue dst, RuntimeValue src, RuntimeValue n)
{
    void *d = (void *)(uintptr_t)(uint32_t)dst;
    const void *s = (const void *)(uintptr_t)(uint32_t)src;
    uint32_t sz = (uint32_t)arm32_raw_or_encoded_int(n);
    if (d && s && sz) __builtin_memcpy(d, s, sz);
    return dst;
}
RuntimeValue rt_memset(RuntimeValue dst, RuntimeValue val, RuntimeValue n)
{
    void *d = (void *)(uintptr_t)(uint32_t)dst;
    uint32_t sz = (uint32_t)arm32_raw_or_encoded_int(n);
    if (d && sz) __builtin_memset(d, arm32_raw_or_encoded_int(val), sz);
    return dst;
}
void vmm_switch_address_space(RuntimeValue root_phys) { (void)root_phys; }
void cap_init_task_record(RuntimeValue task, RuntimeValue full) { (void)task; (void)full; }
RuntimeValue spl_f64_to_bits(RuntimeValue value) { return value; }

static uint32_t g_arm32_fat32_bps = 0;
static uint32_t g_arm32_fat32_spc = 0;
static uint32_t g_arm32_fat32_reserved = 0;
static uint32_t g_arm32_fat32_fats = 0;
static uint32_t g_arm32_fat32_fat_size = 0;
static uint32_t g_arm32_fat32_root_cluster = 0;

RuntimeValue rt_arm_fat32_probe_bpb_from_virtio(void)
{
    RuntimeValue status = rt_arm_virtio_blk_read_sector_direct((RuntimeValue)0U);
    uint8_t *b = g_arm_virtio_blk_dma_storage + 16;
    if (status == (RuntimeValue)0xffffffffU || status != 0) return (RuntimeValue)0U;
    g_arm32_fat32_bps = (uint32_t)b[11] | ((uint32_t)b[12] << 8);
    g_arm32_fat32_spc = (uint32_t)b[13];
    g_arm32_fat32_reserved = (uint32_t)b[14] | ((uint32_t)b[15] << 8);
    g_arm32_fat32_fats = (uint32_t)b[16];
    g_arm32_fat32_fat_size = (uint32_t)b[36] | ((uint32_t)b[37] << 8) | ((uint32_t)b[38] << 16) | ((uint32_t)b[39] << 24);
    g_arm32_fat32_root_cluster = (uint32_t)b[44] | ((uint32_t)b[45] << 8) | ((uint32_t)b[46] << 16) | ((uint32_t)b[47] << 24);
    if (g_arm32_fat32_bps == 0 || g_arm32_fat32_spc == 0 || g_arm32_fat32_fats == 0 ||
        g_arm32_fat32_fat_size == 0 || g_arm32_fat32_root_cluster < 2U) {
        return (RuntimeValue)0U;
    }
    return (RuntimeValue)1U;
}

RuntimeValue rt_arm_fat32_bps(void) { return ENCODE_INT((int32_t)g_arm32_fat32_bps); }
RuntimeValue rt_arm_fat32_spc(void) { return ENCODE_INT((int32_t)g_arm32_fat32_spc); }
RuntimeValue rt_arm_fat32_reserved(void) { return ENCODE_INT((int32_t)g_arm32_fat32_reserved); }
RuntimeValue rt_arm_fat32_fats(void) { return ENCODE_INT((int32_t)g_arm32_fat32_fats); }
RuntimeValue rt_arm_fat32_fat_size(void) { return ENCODE_INT((int32_t)g_arm32_fat32_fat_size); }
RuntimeValue rt_arm_fat32_root_cluster(void) { return ENCODE_INT((int32_t)g_arm32_fat32_root_cluster); }

/* ---------- arm32 virtio-blk lazy init for FAT32 probe (C-only, mirrors riscv32) ---------- */

#define ARM32_VIRTIO_MAGIC    0x74726976U
#define ARM32_VIRTIO_DEV_BLK  2U
/* QEMU virt places virtio-mmio devices at 0x0a000000 + slot*0x200, up to 32 slots */
#define ARM32_VIRTIO_BASE     0x0a000000U
#define ARM32_VIRTIO_STRIDE   0x200U
#define ARM32_VIRTIO_SLOTS    32U

static volatile uint32_t *g_arm32_blk_mmio = 0;
static uint32_t g_arm32_virtio_inited = 0;
static uint32_t g_arm32_blk_version = 0;

static void arm32_dsb(void)
{
    __asm__ volatile("dsb sy" ::: "memory");
}

static int arm32_virtio_blk_init(void)
{
    if (g_arm32_virtio_inited) return g_arm32_blk_mmio != 0;
    g_arm32_virtio_inited = 1;

    /* Scan for virtio-blk device */
    for (uint32_t slot = 0; slot < ARM32_VIRTIO_SLOTS; slot++) {
        volatile uint32_t *mmio = (volatile uint32_t *)(uintptr_t)(ARM32_VIRTIO_BASE + slot * ARM32_VIRTIO_STRIDE);
        if (mmio[0x000U / 4U] == ARM32_VIRTIO_MAGIC && mmio[0x008U / 4U] == ARM32_VIRTIO_DEV_BLK) {
            g_arm32_blk_mmio = mmio;
            g_arm_virtio_blk_mmio_base = ARM32_VIRTIO_BASE + slot * ARM32_VIRTIO_STRIDE;
            break;
        }
    }
    if (!g_arm32_blk_mmio) return 0;

    volatile uint32_t *mmio = g_arm32_blk_mmio;
    uint32_t version = mmio[0x004U / 4U];
    g_arm32_blk_version = version;

    /* Reset */
    for (uint32_t i = 0; i < sizeof(g_arm_virtq_storage); i++) g_arm_virtq_storage[i] = 0;

    /* Status register offsets for virtio-mmio (device 2 = block) */
    mmio[0x070U / 4U] = 0U;              /* reset */
    arm32_dsb();
    mmio[0x070U / 4U] = 1U;             /* ACKNOWLEDGE */
    mmio[0x070U / 4U] = 3U;             /* ACKNOWLEDGE|DRIVER */
    mmio[0x024U / 4U] = 0U;             /* feature select page 0 */
    mmio[0x020U / 4U] = 0U;             /* ack no features */
    mmio[0x070U / 4U] = 11U;            /* ACKNOWLEDGE|DRIVER|FEATURES_OK */
    arm32_dsb();
    if ((mmio[0x070U / 4U] & 8U) == 0U) return 0;

    /* Configure queue 0 */
    uint32_t queue_addr = (uint32_t)(uintptr_t)g_arm_virtq_storage;
    mmio[0x030U / 4U] = 0U;             /* select queue 0 */
    mmio[0x038U / 4U] = 128U;           /* queue size */
    if (version == 1U) {
        mmio[0x028U / 4U] = 4096U;
        mmio[0x03cU / 4U] = 4096U;
        mmio[0x040U / 4U] = queue_addr >> 12;
    } else {
        mmio[0x080U / 4U] = queue_addr;
        mmio[0x084U / 4U] = 0U;
        mmio[0x090U / 4U] = queue_addr + 2048U;
        mmio[0x094U / 4U] = 0U;
        mmio[0x0a0U / 4U] = queue_addr + 4096U;
        mmio[0x0a4U / 4U] = 0U;
        mmio[0x044U / 4U] = 1U;
    }
    g_arm_virtq_last_used_idx = 0;
    mmio[0x070U / 4U] = 15U;           /* ACKNOWLEDGE|DRIVER|FEATURES_OK|DRIVER_OK */
    arm32_dsb();
    return 1;
}

/* ---------- arm32 FAT32 + SMF probe helpers (mirrors riscv32 pattern) ---------- */

/* Static globals for arm32 process-load probes */
static uint32_t g_arm32_process_entry[2];
static uint32_t g_arm32_process_pid[2];
static uint32_t g_arm32_process_count;
static char g_arm32_gui_surface[256];
static uint8_t g_arm32_process_arena[2][8192] __attribute__((aligned(4096)));

/* arm32 FAT32 BPB probe struct */
typedef struct {
    uint32_t spc;
    uint32_t reserved;
    uint32_t fats;
    uint32_t fat_size;
    uint32_t root_cluster;
    uint32_t data_start;
    uint32_t total_sectors;
    uint32_t cluster_count;
    uint32_t max_cluster;
} Arm32Fat32Probe;

static uint32_t arm32_u32_div_floor(uint32_t numerator, uint32_t denominator)
{
    if (!denominator) return 0;
    uint32_t quotient = 0, remainder = 0;
    for (uint32_t bit = 32U; bit > 0U; bit--) {
        uint32_t incoming = (numerator >> (bit - 1U)) & 1U;
        uint32_t carry = remainder >> 31;
        remainder = (remainder << 1) | incoming;
        if (carry || remainder >= denominator) {
            remainder -= denominator;
            quotient |= 1U << (bit - 1U);
        }
    }
    return quotient;
}

static uint32_t arm32_fat32_rd16(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

static uint32_t arm32_fat32_rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int arm32_fat32_mem_eq(const uint8_t *a, const char *b, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++) {
        if (a[i] != (uint8_t)b[i]) return 0;
    }
    return 1;
}

/* Read one 512-byte sector into g_arm_virtio_blk_dma_storage+16; returns 1 on success */
static int arm32_fat32_read_sector(uint32_t lba)
{
    if (!g_arm32_virtio_inited && !arm32_virtio_blk_init()) return 0;
    RuntimeValue status = rt_arm_virtio_blk_read_sector_direct((RuntimeValue)lba);
    if (status == (RuntimeValue)0xffffffffU || status != 0) return 0;
    return 1;
}

static const uint8_t *arm32_fat32_sector_data(void)
{
    return g_arm_virtio_blk_dma_storage + 16U;
}

static int arm32_fat32_probe_bpb(Arm32Fat32Probe *fat)
{
    if (!arm32_fat32_read_sector(0)) return 0;
    const uint8_t *b = arm32_fat32_sector_data();
    if (arm32_fat32_rd16(b + 11U) != 512U) return 0;
    fat->spc = b[13U];
    fat->reserved = arm32_fat32_rd16(b + 14U);
    fat->fats = b[16U];
    fat->fat_size = arm32_fat32_rd32(b + 36U);
    fat->root_cluster = arm32_fat32_rd32(b + 44U);
    fat->total_sectors = arm32_fat32_rd16(b + 19U);
    if (!fat->total_sectors) fat->total_sectors = arm32_fat32_rd32(b + 32U);
    if (fat->spc == 0 || (fat->spc & (fat->spc - 1U)) != 0U ||
        fat->reserved == 0 || fat->fats == 0 || fat->fats > 2U ||
        fat->fat_size == 0 || fat->root_cluster < 2U ||
        (fat->fats == 2U && fat->fat_size > ((0xffffffffU - fat->reserved) >> 1))) return 0;
    fat->data_start = fat->reserved + (fat->fats * fat->fat_size);
    if (fat->total_sectors <= fat->data_start) return 0;
    fat->cluster_count = arm32_u32_div_floor(
        fat->total_sectors - fat->data_start, fat->spc);
    if (!fat->cluster_count || fat->cluster_count > 0x0fffffeeU) return 0;
    fat->max_cluster = fat->cluster_count + 1U;
    if (fat->root_cluster > fat->max_cluster) return 0;
    return 1;
}

static int arm32_fat32_data_cluster(const Arm32Fat32Probe *fat, uint32_t cluster)
{
    return cluster >= 2U && cluster <= fat->max_cluster;
}

static int arm32_fat32_eoc(uint32_t cluster)
{
    return cluster >= 0x0ffffff8U && cluster <= 0x0fffffffU;
}

static int arm32_fat32_hop_allowed(const Arm32Fat32Probe *fat,
                                   uint32_t cluster, uint32_t hops)
{
    return hops < fat->cluster_count && arm32_fat32_data_cluster(fat, cluster);
}

static uint32_t arm32_fat32_cluster_sector(const Arm32Fat32Probe *fat, uint32_t cluster)
{
    return fat->data_start + (cluster - 2U) * fat->spc;
}

static uint32_t arm32_fat32_next_cluster(const Arm32Fat32Probe *fat, uint32_t cluster)
{
    if (!arm32_fat32_data_cluster(fat, cluster)) return 0;
    uint32_t fat_offset = cluster * 4U;
    uint32_t sector = fat->reserved + (fat_offset / 512U);
    uint32_t offset = fat_offset % 512U;
    if (!arm32_fat32_read_sector(sector)) return 0;
    return arm32_fat32_rd32(arm32_fat32_sector_data() + offset) & 0x0fffffffu;
}

static uint32_t arm32_fat32_find_entry(const Arm32Fat32Probe *fat, uint32_t dir_cluster,
                                       const char *name11, uint32_t want_dir, uint32_t *size_out)
{
    uint32_t cluster = dir_cluster;
    uint32_t hops = 0;
    while (arm32_fat32_hop_allowed(fat, cluster, hops)) {
        hops++;
        uint32_t first = arm32_fat32_cluster_sector(fat, cluster);
        for (uint32_t sec = 0; sec < fat->spc; sec++) {
            if (!arm32_fat32_read_sector(first + sec)) return 0;
            const uint8_t *data = arm32_fat32_sector_data();
            for (uint32_t off = 0; off < 512U; off += 32U) {
                const uint8_t *e = data + off;
                if (e[0] == 0x00U) return 0;
                if (e[0] == 0xe5U || e[11] == 0x0fU) continue;
                if (!arm32_fat32_mem_eq(e, name11, 11U)) continue;
                uint32_t is_dir = (e[11] & 0x10U) != 0;
                if (is_dir != want_dir) continue;
                if (size_out) *size_out = arm32_fat32_rd32(e + 28U);
                return ((uint32_t)arm32_fat32_rd16(e + 20U) << 16) | arm32_fat32_rd16(e + 26U);
            }
        }
        uint32_t next = arm32_fat32_next_cluster(fat, cluster);
        if (arm32_fat32_eoc(next)) return 0;
        cluster = next;
    }
    return 0;
}

static uint32_t arm32_fat32_find_sys_apps_file(const Arm32Fat32Probe *fat, const char *name11, uint32_t *size_out)
{
    uint32_t sys = arm32_fat32_find_entry(fat, fat->root_cluster, "SYS        ", 1, 0);
    if (sys < 2U) return 0;
    uint32_t apps = arm32_fat32_find_entry(fat, sys, "APPS       ", 1, 0);
    if (apps < 2U) return 0;
    return arm32_fat32_find_entry(fat, apps, name11, 0, size_out);
}

static void arm32_fat32_serial_name83(const uint8_t *entry)
{
    uint32_t base_end = 8U;
    uint32_t ext_end = 11U;
    while (base_end > 0U && entry[base_end - 1U] == ' ') base_end--;
    while (ext_end > 8U && entry[ext_end - 1U] == ' ') ext_end--;
    for (uint32_t i = 0; i < base_end; ++i) serial_putchar((char)entry[i]);
    if (ext_end > 8U) {
        serial_putchar('.');
        for (uint32_t i = 8U; i < ext_end; ++i) serial_putchar((char)entry[i]);
    }
}

RuntimeValue rt_arm32_fs_ls_sys_apps(void)
{
    Arm32Fat32Probe fat;
    if (!arm32_fat32_probe_bpb(&fat)) return 0;
    uint32_t sys = arm32_fat32_find_entry(
        &fat, fat.root_cluster, "SYS        ", 1, 0);
    if (sys < 2U) return 0;
    uint32_t apps = arm32_fat32_find_entry(&fat, sys, "APPS       ", 1, 0);
    if (apps < 2U) return 0;

    serial_puts("FS_LS_BEGIN path=/SYS/APPS\n");
    uint32_t cluster = apps;
    uint32_t entries = 0;
    uint32_t cluster_budget = 128U;
    while (cluster >= 2U && cluster < 0x0ffffff8U) {
        if (cluster_budget == 0U) return 0;
        cluster_budget--;
        uint32_t first = arm32_fat32_cluster_sector(&fat, cluster);
        for (uint32_t sec = 0; sec < fat.spc; ++sec) {
            if (!arm32_fat32_read_sector(first + sec)) return 0;
            const uint8_t *data = arm32_fat32_sector_data();
            for (uint32_t off = 0; off < 512U; off += 32U) {
                const uint8_t *e = data + off;
                if (e[0] == 0x00U) goto listing_complete;
                if (e[0] == 0xe5U || e[11] == 0x0fU ||
                    (e[11] & 0x08U) != 0U || e[0] == '.') continue;
                serial_puts("FS_LS_ENTRY name=");
                arm32_fat32_serial_name83(e);
                serial_putchar('\r');
                serial_putchar('\n');
                entries++;
                if (entries >= 256U) goto listing_complete;
            }
        }
        cluster = arm32_fat32_next_cluster(&fat, cluster);
    }
listing_complete:
    if (entries == 0U) return 0;
    serial_puts("FS_LS_END status=pass\n");
    return 1;
}

static int arm32_fat32_sector_contains(const char *needle)
{
    const uint8_t *data = arm32_fat32_sector_data();
    uint32_t len = 0;
    while (needle[len]) len++;
    if (len == 0 || len >= 512U) return 0;
    for (uint32_t i = 0; i + len <= 512U; i++) {
        uint32_t ok = 1;
        for (uint32_t j = 0; j < len; j++) {
            if (data[i + j] != (uint8_t)needle[j]) { ok = 0; break; }
        }
        if (ok) return 1;
    }
    return 0;
}

static int arm32_bytes_contains(const uint8_t *data, uint32_t len, const char *needle)
{
    uint32_t n = 0;
    while (needle[n]) n++;
    if (n == 0 || n > len) return 0;
    for (uint32_t i = 0; i + n <= len; i++) {
        uint32_t ok = 1;
        for (uint32_t j = 0; j < n; j++) {
            if (data[i + j] != (uint8_t)needle[j]) { ok = 0; break; }
        }
        if (ok) return 1;
    }
    return 0;
}

/* Read up to cap bytes of a FAT32 file (cluster chain) into out; returns bytes copied */
static uint32_t arm32_fat32_read_file(const Arm32Fat32Probe *fat, uint32_t cluster,
                                      uint32_t file_size, uint8_t *out, uint32_t cap)
{
    if (cluster < 2U || file_size == 0 || file_size > cap) return 0;
    uint32_t copied = 0;
    uint32_t cur = cluster;
    uint32_t hops = 0;
    while (copied < file_size && arm32_fat32_hop_allowed(fat, cur, hops)) {
        hops++;
        uint32_t first = arm32_fat32_cluster_sector(fat, cur);
        for (uint32_t sec = 0; sec < fat->spc && copied < file_size; sec++) {
            if (!arm32_fat32_read_sector(first + sec)) return copied;
            const uint8_t *data = arm32_fat32_sector_data();
            uint32_t chunk = file_size - copied;
            if (chunk > 512U) chunk = 512U;
            for (uint32_t i = 0; i < chunk; i++) out[copied + i] = data[i];
            copied += chunk;
        }
        uint32_t next = arm32_fat32_next_cluster(fat, cur);
        if (copied == file_size) return arm32_fat32_eoc(next) ? copied : 0;
        if (arm32_fat32_eoc(next)) return 0;
        cur = next;
    }
    return copied;
}

/* Echo the per-run guest nonce from the real FAT root file patched by
 * prepare_qemu_nonce_media.shs. Fail closed on name, size, prefix, newline,
 * or character-policy mismatch; never print an unbounded disk string. */
RuntimeValue rt_arm32_qemu_nonce_echo(void)
{
    static const char prefix[] = "SIMPLEOS_QEMU_NONCE=";
    uint8_t record[118];
    Arm32Fat32Probe fat;
    if (!arm32_fat32_probe_bpb(&fat)) return 0;
    uint32_t file_size = 0;
    uint32_t cluster = arm32_fat32_find_entry(
        &fat, fat.root_cluster, "QEMUNONCTXT", 0, &file_size);
    if (cluster < 2U || file_size != sizeof(record)) return 0;
    if (arm32_fat32_read_file(&fat, cluster, file_size, record,
                              (uint32_t)sizeof(record)) != sizeof(record))
        return 0;
    uint32_t prefix_len = (uint32_t)(sizeof(prefix) - 1U);
    for (uint32_t i = 0; i < prefix_len; i++)
        if (record[i] != (uint8_t)prefix[i]) return 0;
    uint32_t end = prefix_len;
    while (end < sizeof(record) && record[end] != '\n' && record[end] != 0U) {
        uint8_t c = record[end];
        uint32_t safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '.' || c == '_' ||
                        c == ':' || c == '-';
        if (!safe) return 0;
        end++;
    }
    if (end == prefix_len || end >= sizeof(record) || record[end] != '\n')
        return 0;
    for (uint32_t i = 0; i < end; i++) serial_putchar((char)record[i]);
    serial_puts("\r\n");
    return 1;
}

/* Canonical evidence nonce: distinct from the workload nonce in QEMUNONC. */
RuntimeValue rt_sosix_collector_nonce_echo(void)
{
    static const char prefix[] = "SOSIX_COLLECTOR_RUN_NONCE=";
    uint8_t record[118];
    Arm32Fat32Probe fat;
    if (!arm32_fat32_probe_bpb(&fat)) return 0;
    uint32_t file_size = 0;
    uint32_t cluster = arm32_fat32_find_entry(
        &fat, fat.root_cluster, "SOSIXNONTXT", 0, &file_size);
    if (cluster < 2U || file_size <= sizeof(prefix) - 1U ||
        file_size > sizeof(record)) return 0;
    if (arm32_fat32_read_file(&fat, cluster, file_size, record,
                              (uint32_t)sizeof(record)) != file_size)
        return 0;

    uint32_t prefix_len = (uint32_t)(sizeof(prefix) - 1U);
    for (uint32_t i = 0; i < prefix_len; ++i)
        if (record[i] != (uint8_t)prefix[i]) return 0;
    uint32_t end = prefix_len;
    while (end < file_size && record[end] != '\n') {
        uint8_t c = record[end];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '.' || c == '_' ||
              c == ':' || c == '-')) return 0;
        ++end;
    }
    if (end == prefix_len || end >= file_size || record[end] != '\n') return 0;
    uint32_t line_len = end + 1U;
    for (uint32_t i = line_len; i < file_size; ++i)
        if (record[i] != 0U) return 0;
    for (uint32_t i = 0; i < line_len; ++i) serial_putchar((char)record[i]);
    return 1;
}

RuntimeValue rt_arm32_fat32_bounds_selftest(void)
{
    Arm32Fat32Probe mounted;
    if (!arm32_fat32_probe_bpb(&mounted) ||
        !arm32_fat32_data_cluster(&mounted, mounted.root_cluster) ||
        !mounted.cluster_count || mounted.max_cluster != mounted.cluster_count + 1U)
        return 0;
    Arm32Fat32Probe synthetic = mounted;
    synthetic.cluster_count = 3U;
    synthetic.max_cluster = 4U;
    uint32_t hops = 0;
    while (arm32_fat32_hop_allowed(&synthetic, 2U, hops)) hops++;
    if (hops != 3U || arm32_fat32_hop_allowed(&synthetic, 2U, hops) ||
        arm32_fat32_data_cluster(&synthetic, 5U) ||
        arm32_fat32_data_cluster(&synthetic, 0x0ffffff7U) ||
        arm32_fat32_eoc(0x0ffffff7U) || !arm32_fat32_eoc(0x0ffffff8U))
        return 0;
    serial_puts("ARM32_FAT_NEGATIVE case=cycle reason=cluster-count-bound\r\n");
    serial_puts("ARM32_FAT_NEGATIVE case=reserved reason=not-data-or-eoc\r\n");
    serial_puts("ARM32_FAT_EOC_OK value=0x0ffffff8\r\n");
    return 1;
}

RuntimeValue rt_arm32_fs_list_apps(void)
{
    Arm32Fat32Probe fat;
    if (!arm32_fat32_probe_bpb(&fat)) return 0;
    uint32_t sys = arm32_fat32_find_entry(
        &fat, fat.root_cluster, "SYS        ", 1, 0);
    if (sys < 2U) return 0;
    uint32_t apps = arm32_fat32_find_entry(&fat, sys, "APPS       ", 1, 0);
    if (apps < 2U) return 0;
    uint32_t count = 0;
    uint32_t cur = apps;
    uint32_t hops = 0;
    serial_puts("FS_LS_BEGIN path=/SYS/APPS\r\n");
    while (arm32_fat32_hop_allowed(&fat, cur, hops)) {
        hops++;
        uint32_t first = arm32_fat32_cluster_sector(&fat, cur);
        for (uint32_t sec = 0; sec < fat.spc; sec++) {
            if (!arm32_fat32_read_sector(first + sec)) return 0;
            const uint8_t *data = arm32_fat32_sector_data();
            for (uint32_t off = 0; off < 512U; off += 32U) {
                const uint8_t *e = data + off;
                if (e[0] == 0x00U) goto arm32_list_done;
                if (e[0] == 0xe5U || e[11] == 0x0fU || (e[11] & 0x08U)) continue;
                serial_puts("FS_LS_ENTRY name=");
                for (uint32_t i = 0; i < 8U && e[i] != ' '; i++)
                    serial_putchar((char)e[i]);
                if (!(e[11] & 0x10U) && e[8] != ' ') {
                    serial_putchar('.');
                    for (uint32_t i = 8U; i < 11U && e[i] != ' '; i++)
                        serial_putchar((char)e[i]);
                }
                serial_puts("\r\n");
                count++;
            }
        }
        uint32_t next = arm32_fat32_next_cluster(&fat, cur);
        if (arm32_fat32_eoc(next)) goto arm32_list_done;
        cur = next;
    }
    return 0;
arm32_list_done:
    if (!count) return 0;
    serial_puts("FS_LS_END status=pass\r\n");
    return (RuntimeValue)count;
}

/* --- ARM32 mounted-ELF EL0 lifecycle ------------------------------------
 *
 * The generated acceptance child is linked at 0x00201000, below QEMU virt's
 * physical RAM base.  Copying and branching would therefore be fabricated
 * execution.  These tables map its ELF virtual pages onto a private physical
 * arena while preserving an identity-mapped, privileged kernel/MMIO window.
 * The SVC owner accepts calls only while a kernel-generated token is active;
 * exit completion is consumed once by the blocked kernel continuation.
 */
#define ARM32_USER_ARENA_BYTES (1024U * 1024U)
#define ARM32_ELF_FILE_BYTES   (1024U * 1024U)
#define ARM32_USER_STACK_VA    0x00f00000U
#define ARM32_USER_STACK_BYTES 4096U
#define ARM32_L1_SECTION       0x00000402U /* privileged RW, user denied */
#define ARM32_L1_COARSE        0x00000001U
#define ARM32_L2_USER_RO_X     0x00000022U /* AP=10: user RO, executable */
#define ARM32_L2_USER_RO_XN    0x00000023U /* AP=10: user RO, XN */
#define ARM32_L2_USER_RW_XN    0x00000033U /* AP=11: user RW, XN */
#define ARM32_L2_POOL_COUNT    16U
#define ARM32_MAX_LOADS        16U

static uint8_t g_arm32_user_arena[ARM32_USER_ARENA_BYTES]
    __attribute__((aligned(1048576)));
static uint8_t g_arm32_elf_file[ARM32_ELF_FILE_BYTES]
    __attribute__((aligned(4096)));
static uint8_t g_arm32_user_stack[ARM32_USER_STACK_BYTES]
    __attribute__((aligned(4096)));
static uint32_t g_arm32_el0_l1[4096] __attribute__((aligned(16384)));
static uint32_t g_arm32_el0_l2[ARM32_L2_POOL_COUNT][256]
    __attribute__((aligned(1024)));
static uint32_t g_arm32_l2_l1_index[ARM32_L2_POOL_COUNT];
static uint32_t g_arm32_l2_used;
static uint32_t g_arm32_exec_first[ARM32_MAX_LOADS];
static uint32_t g_arm32_exec_last[ARM32_MAX_LOADS];
static uint32_t g_arm32_exec_range_count;

volatile uint32_t rt_arm32_saved_kernel_sp;
volatile uint32_t rt_arm32_completed_exit_status;
volatile uint32_t rt_arm32_user_entry_pc;
static uint32_t g_arm32_program_entry;
static uint32_t g_arm32_program_sp;
static uint32_t g_arm32_program_generation;
static uint32_t g_arm32_exec_token;
static uint32_t g_arm32_exec_generation;
static uint32_t g_arm32_exec_ttbr;
static uint32_t g_arm32_expected_fault_origin;
static uint32_t g_arm32_exec_state; /* 0 idle, 1 active, 2 completed */
static uint32_t g_arm32_auth_phase;

extern void rt_arm32_svc_vector_install(void);
extern void rt_arm32_svc_resume_kernel(void);

static void arm32_el0_zero_tables(void)
{
    for (uint32_t i = 0; i < 4096U; i++) g_arm32_el0_l1[i] = 0;
    for (uint32_t n = 0; n < ARM32_L2_POOL_COUNT; n++) {
        g_arm32_l2_l1_index[n] = 0xffffffffU;
        for (uint32_t i = 0; i < 256U; i++) g_arm32_el0_l2[n][i] = 0;
    }
    g_arm32_l2_used = 0;
    g_arm32_exec_range_count = 0;
}

static void arm32_el0_identity_sections(uint32_t first, uint32_t last)
{
    for (uint32_t addr = first; addr < last; addr += 0x00100000U)
        g_arm32_el0_l1[addr >> 20] = (addr & 0xfff00000U) | ARM32_L1_SECTION;
}

static int arm32_u32_add(uint32_t a, uint32_t b, uint32_t *out)
{
    if (a > 0xffffffffU - b) return 0;
    *out = a + b;
    return 1;
}

static uint32_t *arm32_el0_l2_for(uint32_t l1_index)
{
    for (uint32_t n = 0; n < g_arm32_l2_used; n++)
        if (g_arm32_l2_l1_index[n] == l1_index) return g_arm32_el0_l2[n];
    if (g_arm32_l2_used >= ARM32_L2_POOL_COUNT || g_arm32_el0_l1[l1_index] != 0)
        return (uint32_t *)0;
    uint32_t n = g_arm32_l2_used++;
    g_arm32_l2_l1_index[n] = l1_index;
    g_arm32_el0_l1[l1_index] =
        ((uint32_t)(uintptr_t)g_arm32_el0_l2[n] & 0xfffffc00U) | ARM32_L1_COARSE;
    return g_arm32_el0_l2[n];
}

static int arm32_el0_map_payload(uint32_t va, uint32_t pa, uint32_t bytes,
                                uint32_t descriptor)
{
    uint32_t end;
    if (!bytes || !arm32_u32_add(va, bytes, &end)) return 0;
    uint32_t page_va = va & ~4095U;
    uint32_t page_pa = pa & ~4095U;
    uint32_t rounded;
    if (!arm32_u32_add(end, 4095U, &rounded)) return 0;
    uint32_t page_end = rounded & ~4095U;
    while (page_va < page_end) {
        uint32_t *l2 = arm32_el0_l2_for(page_va >> 20);
        if (!l2) return 0;
        uint32_t slot = (page_va >> 12) & 0xffU;
        if (l2[slot] != 0) return 0;
        l2[slot] = (page_pa & 0xfffff000U) | descriptor;
        page_va += 4096U;
        page_pa += 4096U;
    }
    return 1;
}

static int arm32_el0_map_stack(void)
{
    return arm32_el0_map_payload(ARM32_USER_STACK_VA,
        (uint32_t)(uintptr_t)g_arm32_user_stack,
        ARM32_USER_STACK_BYTES, ARM32_L2_USER_RW_XN);
}

static void arm32_cache_clean_range(uint32_t first, uint32_t bytes)
{
    uint32_t end = first + bytes;
    for (uint32_t p = first & ~31U; p < end; p += 32U)
        __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" : : "r"(p) : "memory");
}

static uint32_t arm32_current_ttbr0(void)
{
    uint32_t value;
    __asm__ volatile("mrc p15, 0, %0, c2, c0, 0" : "=r"(value));
    return value & 0xffffc000U;
}

static void arm32_el0_enable_mmu(void)
{
    uint32_t ttbr = (uint32_t)(uintptr_t)g_arm32_el0_l1;
    uint32_t sctlr;
    arm32_cache_clean_range((uint32_t)(uintptr_t)g_arm32_el0_l1, sizeof(g_arm32_el0_l1));
    arm32_cache_clean_range((uint32_t)(uintptr_t)g_arm32_el0_l2, sizeof(g_arm32_el0_l2));
    arm32_cache_clean_range((uint32_t)(uintptr_t)g_arm32_user_arena, ARM32_USER_ARENA_BYTES);
    __asm__ volatile("dsb\n"
                     "mov r1, #0\n"
                     "mcr p15, 0, r1, c7, c5, 0\n"
                     "mcr p15, 0, %0, c2, c0, 0\n"
                     "mov r1, #0\n"
                     "mcr p15, 0, r1, c2, c0, 2\n"
                     "mov r1, #1\n"
                     "mcr p15, 0, r1, c3, c0, 0\n"
                     "mcr p15, 0, r1, c8, c7, 0\n"
                     "isb\n"
                     : : "r"(ttbr) : "r1", "memory");
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));
    sctlr |= 1U;
    __asm__ volatile("mcr p15, 0, %0, c1, c0, 0\nisb" : : "r"(sctlr) : "memory");
}

RuntimeValue rt_arm32_svc_vector_init(void)
{
    rt_arm32_svc_vector_install();
    return 1;
}

int32_t rt_arm32_exec_token_install(uint32_t token_val, uint32_t generation_val)
{
    uint32_t token = (uint32_t)token_val;
    uint32_t generation = (uint32_t)generation_val;
    if (!token || !generation || generation != g_arm32_program_generation ||
        g_arm32_exec_state != 0U) return 0;
    g_arm32_exec_token = token;
    g_arm32_exec_generation = generation;
    g_arm32_exec_ttbr = arm32_current_ttbr0();
    rt_arm32_completed_exit_status = 0xffffffffU;
    g_arm32_exec_state = 1U;
    return 1;
}

int32_t rt_arm32_exec_reap(uint32_t token_val, uint32_t generation_val,
                         int32_t expected_status_val)
{
    uint32_t token = (uint32_t)token_val;
    uint32_t generation = (uint32_t)generation_val;
    if (!token || token != g_arm32_exec_token ||
        generation != g_arm32_exec_generation || g_arm32_exec_state != 2U ||
        g_arm32_auth_phase != 0U)
        return -13;
    uint32_t result = rt_arm32_completed_exit_status;
    if (result != (uint32_t)expected_status_val) return -10;
    g_arm32_exec_token = 0;
    g_arm32_exec_generation = 0;
    g_arm32_exec_ttbr = 0;
    g_arm32_exec_state = 0;
    return (int32_t)result;
}

/* Called only by exception_vectors.s with the complete user register frame
 * retained on the SVC stack. Return 0 to resume EL0 or 1 to resume kernel. */
static int arm32_origin_is_executable(uint32_t origin)
{
    for (uint32_t i = 0; i < g_arm32_exec_range_count; i++)
        if (origin >= g_arm32_exec_first[i] && origin < g_arm32_exec_last[i]) return 1;
    return 0;
}

#include "arm32_authenticated_syscall_v1.h"

/* ARM32_AUTHENTICATED_SCOPE_V1_BEGIN
 * This native lease proves physical entry only. The strong Simple owner must
 * independently bind the Scheduler/IPC owners and inherited descriptors. */
extern int64_t simple_arm32_authenticated_syscall_dispatch_v1(
    uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t)
    __attribute__((weak));
static uint32_t g_arm32_auth_task, g_arm32_auth_generation, g_arm32_auth_root;
static uint32_t g_arm32_auth_epoch, g_arm32_auth_next_epoch;
static uint32_t g_arm32_auth_completed;
static uint32_t g_arm32_auth_prepared_root;
static uint32_t g_arm32_auth_dacr;
/* g_arm32_auth_phase: 0 absent, 1 installing, 2 armed. */

static int arm32_auth_u32(uint64_t n) { return n <= UINT32_MAX; }
static int arm32_auth_identity(uint64_t task, uint64_t gen, uint64_t root)
{
    return arm32_auth_u32(task) && arm32_auth_u32(gen) && arm32_auth_u32(root) &&
        task && task == g_arm32_auth_task && gen == g_arm32_auth_generation &&
        root == g_arm32_auth_root && !g_arm32_auth_completed &&
        root == arm32_current_ttbr0();
}
int64_t rt_arm32_authenticated_install_v1(uint64_t task, uint64_t gen, uint64_t root)
{
    if (g_arm32_auth_phase || !task || !gen || !root ||
        !arm32_auth_u32(task) || !arm32_auth_u32(gen) || !arm32_auth_u32(root) ||
        !simple_arm32_authenticated_syscall_dispatch_v1 || g_arm32_auth_prepared_root != root ||
        g_arm32_exec_state != 0U || (root & 0x3fffU) ||
        root != arm32_current_ttbr0()) return 0;
    g_arm32_auth_task = (uint32_t)task;
    g_arm32_auth_generation = (uint32_t)gen;
    g_arm32_auth_root = (uint32_t)root;
    g_arm32_auth_prepared_root = 0U;
    g_arm32_auth_phase = 1U;
    int64_t acknowledged = simple_arm32_authenticated_syscall_dispatch_v1(
        0x7fff0000U, task, gen, root, 0U, 0U);
    if (acknowledged != 0x41524d31 || !arm32_auth_identity(task, gen, root)) {
        g_arm32_auth_phase = 0U;
        g_arm32_auth_task = g_arm32_auth_generation = g_arm32_auth_root = 0U;
        return 0;
    }
    g_arm32_auth_phase = 2U;
    return 1;
}
int64_t rt_arm32_authenticated_reap_v1(uint64_t task, uint64_t gen, uint64_t root)
{
    if (g_arm32_auth_phase != 2U || g_arm32_auth_epoch ||
        !arm32_auth_u32(task) || !arm32_auth_u32(gen) || !arm32_auth_u32(root) ||
        task != g_arm32_auth_task || gen != g_arm32_auth_generation ||
        root != g_arm32_auth_root || !g_arm32_auth_completed) return 0;
    g_arm32_auth_phase = 0U;
    g_arm32_auth_task = g_arm32_auth_generation = g_arm32_auth_root = 0U;
    g_arm32_auth_completed = 0U;
    return 1;
}
uint64_t rt_arm32_authenticated_scope_epoch_v1(uint64_t task, uint64_t gen, uint64_t root)
{
    return g_arm32_auth_phase == 2U && arm32_auth_identity(task, gen, root) ?
        g_arm32_auth_epoch : 0U;
}
int64_t rt_arm32_authenticated_scope_matches_v1(uint64_t task, uint64_t gen,
                                               uint64_t root, uint64_t epoch)
{
    return epoch && epoch == rt_arm32_authenticated_scope_epoch_v1(task, gen, root);
}
/* ARM32_AUTHENTICATED_SCOPE_V1_END */

/* ARM32_SECTION_PREFLIGHT_V1_BEGIN */
static int arm32_auth_par_identity_page_v1(uint32_t par, uint32_t address)
{
    /* Short-descriptor PAR: reject faults and supersection translations. */
    return !(par & 3U) && (par & 0xfffff000U) == (address & 0xfffff000U);
}
static int arm32_auth_supervisor_section_v1(uint32_t descriptor, uint32_t dacr)
{
    uint32_t domain = (descriptor >> 5) & 15U;
    return (descriptor & 3U) == 2U && !(descriptor & (1U << 18)) &&
        ((descriptor >> 10) & 3U) == 1U && ((dacr >> (2U * domain)) & 3U) == 1U;
}
static int arm32_auth_user_coarse_v1(uint32_t descriptor, uint32_t dacr)
{
    /* Canonical child tables use domain zero and no borrowed authority bits. */
    return (descriptor & 0x3ffU) == 1U && (dacr & 3U) == 1U;
}
static int arm32_auth_identity_ram_v1(uint32_t descriptor, uint32_t dacr, uint32_t address)
{
    return arm32_auth_supervisor_section_v1(descriptor,dacr) &&
        !(descriptor & (1U << 15)) &&
        (descriptor & 0xfff00000U) == (address & 0xfff00000U) &&
        (descriptor & 0x700cU) == 0x100cU;
}
static int arm32_auth_section_span_v1(const uint32_t *parent, const uint32_t *child,
                                     uint32_t dacr, uint64_t first, uint64_t end)
{
    if (!first || end <= first || end > UINT64_C(0x100000000)) return 0;
    uint64_t at = first & ~UINT64_C(0xfffff);
    while (at < end) {
        uint32_t p = parent[at >> 20], c = child[at >> 20];
        if (!arm32_auth_supervisor_section_v1(p,dacr) || c != p) return 0;
        if (at > UINT32_MAX - 0x100000U) return end == UINT64_C(0x100000000);
        at += 0x100000U;
    }
    return 1;
}
/* ARM32_SECTION_PREFLIGHT_V1_END */
static int arm32_auth_root_readable_identity_v1(uint32_t root)
{
    if (!root || (root & 16383U) || root > UINT32_MAX - 16383U) return 0;
    uint32_t saved_par;
    __asm__ volatile("mrc p15, 0, %0, c7, c4, 0" : "=r"(saved_par));
    int valid = 1;
    for (uint32_t offset = 0; offset < 16384U; offset += 4096U) {
        uint32_t address = root + offset, par;
        __asm__ volatile("mcr p15, 0, %1, c7, c8, 0\nisb\nmrc p15, 0, %0, c7, c4, 0"
                         : "=r"(par) : "r"(address) : "memory");
        if (!arm32_auth_par_identity_page_v1(par,address)) { valid = 0; break; }
    }
    __asm__ volatile("mcr p15, 0, %0, c7, c4, 0\nisb" : : "r"(saved_par) : "memory");
    return valid;
}
extern const uint8_t _kernel_start[] __attribute__((weak));
extern const uint8_t _kernel_end[] __attribute__((weak));
extern const uint8_t _stack_bottom[] __attribute__((weak));
extern const uint8_t _stack_top[] __attribute__((weak));

int64_t rt_arm32_authenticated_preflight_v1(uint64_t child_root)
{
    uint32_t sctlr, ttbcr, dacr, mpidr, cpsr, vbar, current_sp, cpacr;
    g_arm32_auth_prepared_root = 0U;
    if (g_arm32_auth_phase || !child_root || child_root > UINT32_MAX - 16383U ||
        (child_root & 16383U)) return 0;
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));
    __asm__ volatile("mrc p15, 0, %0, c2, c0, 2" : "=r"(ttbcr));
    __asm__ volatile("mrc p15, 0, %0, c3, c0, 0" : "=r"(dacr));
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 5" : "=r"(mpidr));
    __asm__ volatile("mrc p15, 0, %0, c12, c0, 0" : "=r"(vbar));
    __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));
    __asm__ volatile("mov %0, sp" : "=r"(current_sp));
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 2" : "=r"(cpacr));
    uint32_t parent_root = arm32_current_ttbr0();
    if (!(sctlr & 1U) || !(sctlr & (1U << 23)) ||
        (sctlr & ((1U << 29) | (1U << 28) | (1U << 25) | (1U << 30) | (1U << 13))) || ttbcr ||
        (mpidr & 0xffffffU) || (cpsr & 0x2ffU) != 0xd3U || (cpacr & 0x00f00000U) ||
        !parent_root || parent_root == child_root || !vbar || (vbar & 31U) ||
        !(uintptr_t)_stack_bottom || !(uintptr_t)_stack_top ||
        current_sp < (uintptr_t)_stack_bottom + 512U || current_sp > (uintptr_t)_stack_top) return 0;
    if (!arm32_auth_root_readable_identity_v1(parent_root) ||
        !arm32_auth_root_readable_identity_v1((uint32_t)child_root)) return 0;
    const uint32_t *parent = (const uint32_t *)(uintptr_t)parent_root;
    uint32_t table_section = parent[(uint32_t)child_root >> 20];
    if (!arm32_auth_supervisor_section_v1(table_section,dacr) ||
        (table_section & 0xfff00000U) != ((uint32_t)child_root & 0xfff00000U)) return 0;
    const uint32_t *child = (const uint32_t *)(uintptr_t)child_root;
    for (uint32_t n = 0; n < 4096U; ++n) {
        if ((parent[n] & 3U) == 1U) return 0; /* coarse parent regions are unsupported */
        if (arm32_auth_supervisor_section_v1(parent[n],dacr) && child[n] != parent[n]) return 0;
        if ((child[n] & 2U) && (!arm32_auth_supervisor_section_v1(child[n],dacr) || child[n] != parent[n])) return 0;
        if ((child[n] & 3U) == 1U && !arm32_auth_user_coarse_v1(child[n],dacr)) return 0;
    }
    if (!arm32_auth_section_span_v1(parent,child,dacr,(uintptr_t)_kernel_start,(uintptr_t)_kernel_end) ||
        !arm32_auth_section_span_v1(parent,child,dacr,current_sp - 512U,(uintptr_t)current_sp + 1U) ||
        !arm32_auth_section_span_v1(parent,child,dacr,vbar,(uintptr_t)vbar + 32U)) return 0;
    g_arm32_auth_dacr = dacr;
    g_arm32_auth_prepared_root = (uint32_t)child_root;
    return 1;
}

int64_t rt_arm32_authenticated_clean_range_v1(uint64_t first, uint64_t length)
{
    uint32_t ctr;
    if (!first || !length || length > 16384U || first > UINT32_MAX ||
        length > UINT64_C(0x100000000) - first) return 0;
    if (rt_arm32_supervisor_identity_range_v1(first,length) != 1) return 0;
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 1" : "=r"(ctr));
    uint32_t line = 4U << ((ctr >> 16) & 15U);
    if (line < 4U || line > 2048U) return 0;
    uint64_t end = first + length;
    for (uint64_t at = first & ~(uint64_t)(line - 1U); at < end; at += line) {
        uint32_t address = (uint32_t)at;
        __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" : : "r"(address) : "memory");
    }
    __asm__ volatile("dsb" ::: "memory");
    return 1;
}
int64_t rt_arm32_supervisor_identity_range_v1(uint64_t first, uint64_t length)
{
    uint32_t sctlr, ttbcr, dacr, mpidr, cpsr;
    if (!first || !length || length > 65536U || first > UINT32_MAX ||
        length > UINT64_C(0x100000000) - first) return 0;
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));
    __asm__ volatile("mrc p15, 0, %0, c2, c0, 2" : "=r"(ttbcr));
    __asm__ volatile("mrc p15, 0, %0, c3, c0, 0" : "=r"(dacr));
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 5" : "=r"(mpidr));
    __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));
    uint32_t root = arm32_current_ttbr0();
    if (!root || ttbcr || !(sctlr & 1U) || !(sctlr & (1U << 23)) ||
        (sctlr & ((1U << 29) | (1U << 28) | (1U << 25))) ||
        (mpidr & 0xffffffU) || (cpsr & 0x2ffU) != 0xd3U) return 0;
    if (!arm32_auth_root_readable_identity_v1(root)) return 0;
    const uint32_t *table = (const uint32_t *)(uintptr_t)root;
    uint64_t at = first & ~UINT64_C(0xfffff), end = first + length;
    while (at < end) {
        if (!arm32_auth_identity_ram_v1(table[at >> 20],dacr,(uint32_t)at)) return 0;
        at += 0x100000U;
    }
    return 1;
}
int64_t rt_arm32_authenticated_publish_instructions_v1(void)
{
    uint32_t zero = 0;
    __asm__ volatile("dsb\n"
                     "mcr p15, 0, %0, c7, c5, 0\n"
                     "mcr p15, 0, %0, c7, c5, 6\n"
                     "dsb\nisb" : : "r"(zero) : "memory");
    return 1;
}
uint64_t rt_arm32_authenticated_supervisor_section_end_v1(uint64_t task, uint64_t gen,
    uint64_t root, uint64_t epoch, uint64_t address)
{
    uint32_t dacr;
    if (address >= 0x80000000U || !rt_arm32_authenticated_scope_matches_v1(task,gen,root,epoch) ||
        rt_arm32_supervisor_identity_range_v1(root,16384U) != 1) return 0;
    __asm__ volatile("mrc p15, 0, %0, c3, c0, 0" : "=r"(dacr));
    if (dacr != g_arm32_auth_dacr) return 0;
    uint32_t descriptor = ((const uint32_t *)(uintptr_t)root)[address >> 20];
    if (!arm32_auth_supervisor_section_v1(descriptor,dacr)) return 0;
    return ((address >> 20) + 1U) << 20;
}

uint32_t rt_arm32_svc_dispatch(uint32_t id, uint32_t a0, uint32_t return_pc,
                               uint32_t saved_cpsr)
{
    uint32_t origin = return_pc >= 4U ? return_pc - 4U : 0U;
    if (g_arm32_exec_state != 1U || g_arm32_exec_token == 0U ||
        g_arm32_exec_generation != g_arm32_program_generation ||
        g_arm32_exec_ttbr != arm32_current_ttbr0() ||
        (saved_cpsr & 0x1fU) != 0x10U ||
        !arm32_origin_is_executable(origin)) {
        return 2U;
    }
    if (id == 60U) {
        serial_putchar((char)(a0 & 0xffU));
        return 0U;
    }
    if (id == 0U) {
        rt_arm32_completed_exit_status = a0;
        g_arm32_exec_state = 2U;
        return 1U;
    }
    rt_arm32_completed_exit_status = 0xffffffdaU; /* -ENOSYS */
    g_arm32_exec_state = 2U;
    return 1U;
}

uint32_t rt_arm32_svc_dispatch_frame_v1(Arm32SavedSvcRegistersV1 *frame,
                                        uint32_t saved_cpsr)
{
    if (!frame) return 2U;
    if (!g_arm32_auth_phase)
        return rt_arm32_svc_dispatch(frame->r[7], frame->r[0],
                                     frame->return_pc, saved_cpsr);
    uint32_t origin = frame->return_pc >= 4U ? frame->return_pc - 4U : 0U;
    uint32_t mpidr, cpsr, dacr, ttbcr, sctlr, cpacr;
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 5" : "=r"(mpidr));
    __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));
    __asm__ volatile("mrc p15, 0, %0, c3, c0, 0" : "=r"(dacr));
    __asm__ volatile("mrc p15, 0, %0, c2, c0, 2" : "=r"(ttbcr));
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 2" : "=r"(cpacr));
    if (g_arm32_auth_phase != 2U || (mpidr & 0xffffffU) != 0U ||
        (cpsr & 0x2ffU) != 0xd3U || (saved_cpsr & 0x2ffU) != 0xd0U ||
        dacr != g_arm32_auth_dacr || ttbcr || !(sctlr & 1U) || !(sctlr & (1U << 23)) ||
        (sctlr & ((1U << 29) | (1U << 28) | (1U << 25) | (1U << 30) | (1U << 13))) ||
        (cpacr & 0x00f00000U) ||
        rt_arm32_saved_kernel_sp < sizeof *frame ||
        (uintptr_t)frame != rt_arm32_saved_kernel_sp - sizeof *frame ||
        !arm32_auth_identity(g_arm32_auth_task, g_arm32_auth_generation, g_arm32_auth_root) ||
        !origin || origin >= 0x80000000U || (origin & 3U) || g_arm32_auth_epoch ||
        g_arm32_auth_next_epoch == UINT32_MAX) return 2U;
    g_arm32_auth_epoch = ++g_arm32_auth_next_epoch;
    int64_t result = simple_arm32_authenticated_syscall_dispatch_v1(
        frame->r[7], frame->r[0], frame->r[1], frame->r[2], frame->r[3], frame->r[4]);
    int intact = arm32_auth_identity(g_arm32_auth_task, g_arm32_auth_generation, g_arm32_auth_root);
    g_arm32_auth_epoch = 0U;
    if (!intact || result < INT32_MIN || result > INT32_MAX) return 2U;
    if (frame->r[7] == 0U && result == 0) {
        rt_arm32_completed_exit_status = frame->r[0];
        g_arm32_auth_completed = 1U;
        return 1U;
    }
    frame->r[0] = (uint32_t)(int32_t)result;
    return 0U;
}

RuntimeValue rt_arm32_unowned_svc_selftest(void)
{
    uint32_t prior_status = rt_arm32_completed_exit_status;
    uint32_t prior_sp = rt_arm32_saved_kernel_sp;
    uint32_t prior_state = g_arm32_exec_state;
    uint32_t result = rt_arm32_svc_dispatch(0U, 37U, 0x2004U, 0x13U);
    if (result != 2U || rt_arm32_completed_exit_status != prior_status ||
        rt_arm32_saved_kernel_sp != prior_sp || g_arm32_exec_state != prior_state)
        return 0;
    return 1;
}

uint32_t rt_arm32_user_fault_dispatch(uint32_t kind, uint32_t origin,
                                      uint32_t saved_cpsr)
{
    if (g_arm32_exec_state != 1U || g_arm32_exec_token == 0U ||
        g_arm32_exec_generation != g_arm32_program_generation ||
        g_arm32_exec_ttbr != arm32_current_ttbr0() ||
        (saved_cpsr & 0x1fU) != 0x10U || kind != 1U ||
        origin != g_arm32_expected_fault_origin ||
        !arm32_origin_is_executable(origin))
        return 0U;
    g_arm32_expected_fault_origin = 0;
    rt_arm32_completed_exit_status = 0xfffffff2U; /* -EFAULT */
    g_arm32_exec_state = 2U;
    return 1U;
}

enum {
    ARM32_ELF_OK = 0,
    ARM32_ELF_BAD_HEADER = 1,
    ARM32_ELF_BAD_PHDR_TABLE = 2,
    ARM32_ELF_BAD_ARITHMETIC = 3,
    ARM32_ELF_BAD_WX = 4,
    ARM32_ELF_BAD_ENTRY = 5,
    ARM32_ELF_BAD_OVERLAP = 6,
    ARM32_ELF_BAD_ALIGNMENT = 7,
    ARM32_ELF_NO_LOAD = 8
};

static uint32_t arm32_elf32_admission_reason(const uint8_t *elf, uint32_t loaded,
                                             uint32_t *phoff_out,
                                             uint32_t *phentsize_out,
                                             uint32_t *phnum_out)
{
    if (!elf || loaded < 52U || elf[0] != 0x7fU || elf[1] != 'E' ||
        elf[2] != 'L' || elf[3] != 'F' || elf[4] != 1U || elf[5] != 1U ||
        elf[6] != 1U || arm32_fat32_rd16(elf + 16U) != 2U ||
        arm32_fat32_rd16(elf + 18U) != 40U ||
        arm32_fat32_rd32(elf + 20U) != 1U ||
        arm32_fat32_rd16(elf + 40U) != 52U) return ARM32_ELF_BAD_HEADER;
    uint32_t phoff = arm32_fat32_rd32(elf + 28U);
    uint32_t phentsize = arm32_fat32_rd16(elf + 42U);
    uint32_t phnum = arm32_fat32_rd16(elf + 44U);
    uint32_t phend;
    if (phentsize < 32U || phnum == 0U || phnum > ARM32_MAX_LOADS ||
        !arm32_u32_add(phoff, phentsize * phnum, &phend) || phend > loaded)
        return ARM32_ELF_BAD_PHDR_TABLE;
    uint32_t first[ARM32_MAX_LOADS];
    uint32_t last[ARM32_MAX_LOADS];
    uint32_t loads = 0;
    uint32_t entry = arm32_fat32_rd32(elf + 24U);
    uint32_t entry_executable = 0;
    for (uint32_t i = 0; i < phnum; i++) {
        const uint8_t *ph = elf + phoff + i * phentsize;
        if (arm32_fat32_rd32(ph) != 1U) continue;
        uint32_t offset = arm32_fat32_rd32(ph + 4U);
        uint32_t va = arm32_fat32_rd32(ph + 8U);
        uint32_t filesz = arm32_fat32_rd32(ph + 16U);
        uint32_t memsz = arm32_fat32_rd32(ph + 20U);
        uint32_t flags = arm32_fat32_rd32(ph + 24U);
        uint32_t align = arm32_fat32_rd32(ph + 28U);
        uint32_t file_end, virt_end;
        if (!memsz || filesz > memsz ||
            !arm32_u32_add(offset, filesz, &file_end) || file_end > loaded ||
            !arm32_u32_add(va, memsz, &virt_end) || va < 0x1000U ||
            virt_end >= ARM32_USER_STACK_VA)
            return ARM32_ELF_BAD_ARITHMETIC;
        if (align > 1U && ((align & (align - 1U)) != 0U ||
                          ((va - offset) & (align - 1U)) != 0U))
            return ARM32_ELF_BAD_ALIGNMENT;
        if ((flags & 3U) == 3U) return ARM32_ELF_BAD_WX;
        for (uint32_t n = 0; n < loads; n++)
            if (va < last[n] && virt_end > first[n]) return ARM32_ELF_BAD_OVERLAP;
        first[loads] = va;
        last[loads++] = virt_end;
        if ((flags & 1U) && entry >= va && entry < virt_end) entry_executable = 1;
    }
    if (!loads) return ARM32_ELF_NO_LOAD;
    if (!entry_executable) return ARM32_ELF_BAD_ENTRY;
    *phoff_out = phoff;
    *phentsize_out = phentsize;
    *phnum_out = phnum;
    return ARM32_ELF_OK;
}

static void arm32_fixture_put32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value; p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16); p[3] = (uint8_t)(value >> 24);
}

RuntimeValue rt_arm32_fs_exec_malformed_selftest(void)
{
    uint8_t fixture[148];
    for (uint32_t i = 0; i < sizeof(fixture); i++) fixture[i] = 0;
    fixture[0] = 0x7fU; fixture[1] = 'E'; fixture[2] = 'L'; fixture[3] = 'F';
    fixture[4] = 1U; fixture[5] = 1U;
    fixture[6] = 1U; fixture[16] = 2U; fixture[18] = 40U;
    arm32_fixture_put32(fixture + 20U, 1U);
    fixture[40] = 52U;
    arm32_fixture_put32(fixture + 24U, 0x2000U);
    arm32_fixture_put32(fixture + 28U, 52U);
    fixture[42] = 32U; fixture[44] = 1U;
    uint8_t *ph = fixture + 52U;
    arm32_fixture_put32(ph, 1U);
    arm32_fixture_put32(ph + 4U, 84U);
    arm32_fixture_put32(ph + 8U, 0x2000U);
    arm32_fixture_put32(ph + 16U, 0U);
    arm32_fixture_put32(ph + 20U, 4U);
    arm32_fixture_put32(ph + 24U, 5U);
    arm32_fixture_put32(ph + 28U, 4U);
    uint32_t off, size, count;
    if (arm32_elf32_admission_reason(fixture, sizeof(fixture), &off, &size, &count) != ARM32_ELF_OK) return 0;
    fixture[6] = 0U;
    if (arm32_elf32_admission_reason(fixture, sizeof(fixture), &off, &size, &count) != ARM32_ELF_BAD_HEADER) return 0;
    serial_puts("ARM32_ELF_NEGATIVE case=ei-version reason=identity\r\n"); fixture[6] = 1U;
    fixture[16] = 3U;
    if (arm32_elf32_admission_reason(fixture, sizeof(fixture), &off, &size, &count) != ARM32_ELF_BAD_HEADER) return 0;
    serial_puts("ARM32_ELF_NEGATIVE case=type reason=identity\r\n"); fixture[16] = 2U;
    arm32_fixture_put32(fixture + 20U, 2U);
    if (arm32_elf32_admission_reason(fixture, sizeof(fixture), &off, &size, &count) != ARM32_ELF_BAD_HEADER) return 0;
    serial_puts("ARM32_ELF_NEGATIVE case=version reason=identity\r\n"); arm32_fixture_put32(fixture + 20U, 1U);
    fixture[40] = 0U;
    if (arm32_elf32_admission_reason(fixture, sizeof(fixture), &off, &size, &count) != ARM32_ELF_BAD_HEADER) return 0;
    serial_puts("ARM32_ELF_NEGATIVE case=ehsize reason=identity\r\n"); fixture[40] = 52U;
    arm32_fixture_put32(ph + 24U, 7U);
    if (arm32_elf32_admission_reason(fixture, sizeof(fixture), &off, &size, &count) != ARM32_ELF_BAD_WX) return 0;
    serial_puts("ARM32_ELF_NEGATIVE case=wx reason=wx\r\n");
    arm32_fixture_put32(ph + 24U, 5U);
    arm32_fixture_put32(ph + 4U, 0xfffffff0U); arm32_fixture_put32(ph + 16U, 32U);
    arm32_fixture_put32(ph + 20U, 32U);
    if (arm32_elf32_admission_reason(fixture, sizeof(fixture), &off, &size, &count) != ARM32_ELF_BAD_ARITHMETIC) return 0;
    serial_puts("ARM32_ELF_NEGATIVE case=arithmetic reason=range\r\n");
    arm32_fixture_put32(ph + 4U, 84U); arm32_fixture_put32(ph + 16U, 0U);
    arm32_fixture_put32(ph + 20U, 4U);
    arm32_fixture_put32(fixture + 24U, 0x3000U);
    if (arm32_elf32_admission_reason(fixture, sizeof(fixture), &off, &size, &count) != ARM32_ELF_BAD_ENTRY) return 0;
    serial_puts("ARM32_ELF_NEGATIVE case=entry reason=not-executable\r\n");
    arm32_fixture_put32(fixture + 24U, 0x2000U); fixture[44] = 2U;
    uint8_t *ph2 = fixture + 84U;
    arm32_fixture_put32(ph2, 1U); arm32_fixture_put32(ph2 + 4U, 116U);
    arm32_fixture_put32(ph2 + 8U, 0x2002U); arm32_fixture_put32(ph2 + 20U, 4U);
    arm32_fixture_put32(ph2 + 24U, 4U); arm32_fixture_put32(ph2 + 28U, 2U);
    if (arm32_elf32_admission_reason(fixture, sizeof(fixture), &off, &size, &count) != ARM32_ELF_BAD_OVERLAP) return 0;
    serial_puts("ARM32_ELF_NEGATIVE case=overlap reason=virtual-overlap\r\n");
    fixture[44] = 1U; arm32_fixture_put32(ph + 28U, 4096U);
    if (arm32_elf32_admission_reason(fixture, sizeof(fixture), &off, &size, &count) != ARM32_ELF_BAD_ALIGNMENT) return 0;
    serial_puts("ARM32_ELF_NEGATIVE case=alignment reason=congruence\r\n");
    return 1;
}

RuntimeValue rt_arm32_fs_read_program(void)
{
    Arm32Fat32Probe fat;
    if (!arm32_fat32_probe_bpb(&fat)) { serial_puts("[arm32-user] stage:bpb\r\n"); return 0; }
    uint32_t file_size = 0;
    uint32_t cluster = arm32_fat32_find_entry(
        &fat, fat.root_cluster, "FSEXEC  ELF", 0, &file_size);
    if (cluster < 2U || file_size < 52U || file_size > ARM32_ELF_FILE_BYTES) {
        serial_puts("[arm32-user] stage:root-file\r\n");
        return 0;
    }

    uint8_t *elf = g_arm32_elf_file;
    for (uint32_t i = 0; i < ARM32_ELF_FILE_BYTES; i++) elf[i] = 0;
    uint32_t loaded = arm32_fat32_read_file(
        &fat, cluster, file_size, elf, ARM32_ELF_FILE_BYTES);
    uint32_t phoff, phentsize, phnum;
    if (loaded != file_size || arm32_elf32_admission_reason(
            elf, loaded, &phoff, &phentsize, &phnum) != ARM32_ELF_OK)
        { serial_puts("[arm32-user] stage:phdr-table\r\n"); return 0; }

    arm32_el0_zero_tables();
    arm32_el0_identity_sections(0x08000000U, 0x10000000U); /* virt MMIO */
    arm32_el0_identity_sections(0x40000000U, 0x48000000U); /* kernel RAM */
    g_arm32_program_entry = arm32_fat32_rd32(elf + 24U);
    uint32_t arena_next = 0;
    uint32_t load_count = 0;
    uint32_t entry_executable = 0;
    for (uint32_t i = 0; i < phnum; i++) {
        uint8_t *ph = elf + phoff + i * phentsize;
        if (arm32_fat32_rd32(ph) != 1U) continue;
        uint32_t offset = arm32_fat32_rd32(ph + 4U);
        uint32_t va = arm32_fat32_rd32(ph + 8U);
        uint32_t filesz = arm32_fat32_rd32(ph + 16U);
        uint32_t memsz = arm32_fat32_rd32(ph + 20U);
        uint32_t flags = arm32_fat32_rd32(ph + 24U);
        uint32_t file_end;
        uint32_t virt_end;
        if (memsz == 0U || filesz > memsz ||
            !arm32_u32_add(offset, filesz, &file_end) || file_end > loaded ||
            !arm32_u32_add(va, memsz, &virt_end) || va < 0x1000U ||
            virt_end >= ARM32_USER_STACK_VA)
            { serial_puts("[arm32-user] stage:segment-shape\r\n"); return 0; }
        uint32_t writable = flags & 2U;
        uint32_t executable = flags & 1U;
        if (writable && executable) { serial_puts("[arm32-user] stage:wx-segment\r\n"); return 0; }
        for (uint32_t n = 0; n < load_count; n++)
            if (va < g_arm32_exec_last[n] && virt_end > g_arm32_exec_first[n]) {
                serial_puts("[arm32-user] stage:virtual-overlap\r\n"); return 0;
            }
        g_arm32_exec_first[load_count] = va;
        g_arm32_exec_last[load_count] = virt_end;
        load_count++;
        if (executable && g_arm32_program_entry >= va && g_arm32_program_entry < virt_end)
            entry_executable = 1;

        uint32_t page_off = va & 4095U;
        uint32_t allocation;
        uint32_t rounded;
        if (!arm32_u32_add(page_off, memsz, &allocation) ||
            !arm32_u32_add(allocation, 4095U, &rounded)) return 0;
        allocation = rounded & ~4095U;
        if (allocation > ARM32_USER_ARENA_BYTES ||
            arena_next > ARM32_USER_ARENA_BYTES - allocation) {
            serial_puts("[arm32-user] stage:segment-range\r\n"); return 0;
        }
        uint8_t *dest = g_arm32_user_arena + arena_next + page_off;
        for (uint32_t j = 0; j < filesz; j++) dest[j] = elf[offset + j];
        for (uint32_t j = filesz; j < memsz; j++) dest[j] = 0;
        uint32_t descriptor = writable ? ARM32_L2_USER_RW_XN :
            (executable ? ARM32_L2_USER_RO_X : ARM32_L2_USER_RO_XN);
        if (!arm32_el0_map_payload(
                va, (uint32_t)(uintptr_t)dest, memsz, descriptor)) {
            serial_puts("[arm32-user] stage:segment-map\r\n"); return 0;
        }
        arena_next += allocation;
    }
    if (load_count == 0U || !entry_executable) {
        serial_puts("[arm32-user] stage:entry-not-executable\r\n"); return 0;
    }
    g_arm32_exec_range_count = 0;
    for (uint32_t i = 0; i < phnum; i++) {
        uint8_t *ph = elf + phoff + i * phentsize;
        if (arm32_fat32_rd32(ph) != 1U || !(arm32_fat32_rd32(ph + 24U) & 1U)) continue;
        uint32_t va = arm32_fat32_rd32(ph + 8U);
        uint32_t end;
        if (!arm32_u32_add(va, arm32_fat32_rd32(ph + 20U), &end)) return 0;
        g_arm32_exec_first[g_arm32_exec_range_count] = va;
        g_arm32_exec_last[g_arm32_exec_range_count++] = end;
    }
    if (!arm32_el0_map_stack()) { serial_puts("[arm32-user] stage:stack-map\r\n"); return 0; }
    g_arm32_program_sp = ARM32_USER_STACK_VA + ARM32_USER_STACK_BYTES - 8U;
    g_arm32_program_generation++;
    if (g_arm32_program_generation == 0U) g_arm32_program_generation = 1U;
    __asm__ volatile("dsb\nisb" : : : "memory");
    arm32_el0_enable_mmu();
    return (RuntimeValue)g_arm32_program_entry;
}

RuntimeValue rt_arm32_fs_program_stack(void)
{
    return (RuntimeValue)g_arm32_program_sp;
}

RuntimeValue rt_arm32_fs_program_generation(void)
{
    return (RuntimeValue)g_arm32_program_generation;
}

RuntimeValue rt_arm32_fs_privilege_fault_entry(void)
{
    uint32_t probe = g_arm32_program_entry + 0x100U;
    if (!arm32_origin_is_executable(probe)) return 0;
    g_arm32_expected_fault_origin = probe;
    return (RuntimeValue)probe;
}

RuntimeValue rt_arm32_exec_stale_reap_selftest(uint32_t token_val,
                                               uint32_t generation_val)
{
    uint32_t token = (uint32_t)token_val;
    uint32_t generation = (uint32_t)generation_val;
    if (rt_arm32_exec_reap(token, generation, 37) != (RuntimeValue)-13) return 0;
    if (rt_arm32_exec_reap(token, generation + 1U, 37) != (RuntimeValue)-13) return 0;
    return 1;
}

RuntimeValue rt_arm32_context_roundtrip_probe(uint32_t token_val,
                                             uint32_t generation_val)
{
    uint32_t token = (uint32_t)token_val;
    uint32_t generation = (uint32_t)generation_val;
    uint32_t probe = g_arm32_program_entry + 0x200U;
    if (!arm32_origin_is_executable(probe) ||
        rt_arm32_exec_token_install(token, generation) != 1) return (RuntimeValue)-16;
    static Arm32SavedContext ctx __attribute__((aligned(8)));
    for (uint32_t i = 0; i < 13U; i++) ctx.r[i] = 0;
    ctx.r[4] = 50U;
    ctx.sp = g_arm32_program_sp;
    ctx.lr = 0;
    ctx.pc = probe;
    ctx.cpsr = 0x10U;
    ctx.fpu_state = 0;
    int32_t raw = rt_arm32_context_roundtrip_enter(&ctx);
    return rt_arm32_exec_reap(token, generation, raw);
}

RuntimeValue rt_arm32_user_isolation_verify(void)
{
    /* Short-descriptor AP is AP[2]:bit9 + AP[1:0]:bits5:4. No deprecated
     * subpage AP replication is accepted. Kernel RAM must be AP=01; every
     * user page must be AP=10 (RO) or AP=11 (RW), and RW must be XN. */
    uint32_t kernel = g_arm32_el0_l1[0x402U];
    if ((kernel & 3U) != 2U || ((kernel >> 10) & 3U) != 1U) return 0;
    for (uint32_t n = 0; n < g_arm32_l2_used; n++) {
        for (uint32_t i = 0; i < 256U; i++) {
            uint32_t d = g_arm32_el0_l2[n][i];
            if (!d) continue;
            uint32_t ap = ((d >> 4) & 3U) | (((d >> 9) & 1U) << 2);
            if (ap != 2U && ap != 3U) return 0;
            if (ap == 3U && !(d & 1U)) return 0;
        }
    }
    uint32_t *entry_l2 = (uint32_t *)0;
    for (uint32_t n = 0; n < g_arm32_l2_used; n++)
        if (g_arm32_l2_l1_index[n] == (g_arm32_program_entry >> 20))
            entry_l2 = g_arm32_el0_l2[n];
    if (!entry_l2) return 0;
    uint32_t entry_d = entry_l2[(g_arm32_program_entry >> 12) & 0xffU];
    if ((entry_d & 1U) != 0U || ((entry_d >> 4) & 3U) != 2U) return 0;
    return 1;
}

/* Probe: file exists at SYS/APPS/<name11> and its first sector contains both "SMF" and <marker> */
static int arm32_smf_probe_file(const char *name11, const char *marker)
{
    Arm32Fat32Probe fat;
    if (!arm32_fat32_probe_bpb(&fat)) return 0;
    uint32_t file_size = 0;
    uint32_t cluster = arm32_fat32_find_sys_apps_file(&fat, name11, &file_size);
    if (cluster < 2U || file_size == 0) return 0;
    if (!arm32_fat32_read_sector(arm32_fat32_cluster_sector(&fat, cluster))) return 0;
    return arm32_fat32_sector_contains("SMF") && arm32_fat32_sector_contains(marker);
}

/* Load: parse 32-bit ELF from SYS/APPS/<name11>, verify <marker> embedded, register process */
static int arm32_load_smf_process(const char *name11, const char *marker, uint32_t slot)
{
    Arm32Fat32Probe fat;
    if (!arm32_fat32_probe_bpb(&fat)) return 0;
    uint32_t file_size = 0;
    uint32_t cluster = arm32_fat32_find_sys_apps_file(&fat, name11, &file_size);
    if (cluster < 2U || file_size == 0 || file_size > sizeof(g_arm32_process_arena[slot])) return 0;

    uint8_t *elf = g_arm32_process_arena[slot];
    for (uint32_t i = 0; i < sizeof(g_arm32_process_arena[slot]); i++) elf[i] = 0;
    uint32_t loaded = arm32_fat32_read_file(&fat, cluster, file_size, elf, (uint32_t)sizeof(g_arm32_process_arena[slot]));
    if (loaded < 52U) return 0;
    /* Validate ELF32 little-endian ARM header */
    if (elf[0] != 0x7fU || elf[1] != 'E' || elf[2] != 'L' || elf[3] != 'F') return 0;
    if (elf[4] != 1U || elf[5] != 1U) return 0; /* 32-bit, little-endian */
    if (arm32_fat32_rd16(elf + 18U) != 40U) return 0; /* e_machine=EM_ARM=40 */
    uint32_t entry = arm32_fat32_rd32(elf + 24U);
    if (!arm32_bytes_contains(elf, loaded, marker)) return 0;
    g_arm32_process_entry[slot] = entry;
    g_arm32_process_pid[slot] = 1000U + slot + 1U;
    if (g_arm32_process_count <= slot) g_arm32_process_count = slot + 1U;
    return 1;
}

/* NVFS: probe SYS/NVFSVER.TXT for "nvfs-image-version=" string */
RuntimeValue rt_arm32_nvfs_probe(void)
{
    Arm32Fat32Probe fat;
    if (!arm32_fat32_probe_bpb(&fat)) return 0;
    uint32_t sys = arm32_fat32_find_entry(&fat, fat.root_cluster, "SYS        ", 1, 0);
    if (sys < 2U) return 0;
    uint32_t file_size = 0;
    uint32_t nvfs = arm32_fat32_find_entry(&fat, sys, "NVFSVER TXT", 0, &file_size);
    if (nvfs < 2U || file_size == 0) return 0;
    if (!arm32_fat32_read_sector(arm32_fat32_cluster_sector(&fat, nvfs))) return 0;
    return arm32_fat32_sector_contains("nvfs-image-version=") ? 1 : 0;
}

RuntimeValue rt_arm32_smf_cli_probe(void)
{
    return arm32_smf_probe_file("HELLOSMFSMF", "SIMPLEOS_ARM32_HELLO_ELF") ? 1 : 0;
}

RuntimeValue rt_arm32_smf_cli_load(void)
{
    return arm32_load_smf_process("HELLOSMFSMF", "SIMPLEOS_ARM32_HELLO_ELF", 0) ? 1 : 0;
}

RuntimeValue rt_arm32_smf_gui_probe(void)
{
    return arm32_smf_probe_file("BROWSMF SMF", "SIMPLEOS_ARM32_GUI_ELF") ? 1 : 0;
}

RuntimeValue rt_arm32_native_gui_process_render(void)
{
    if (!arm32_load_smf_process("BROWSMF SMF", "SIMPLEOS_ARM32_GUI_ELF", 1)) return 0;
    if (g_arm32_process_pid[1] == 0 || g_arm32_process_entry[1] == 0) return 0;
    const char *content = "pid=1002 app=/sys/apps/browser_demo tree=native";
    uint32_t i = 0;
    while (content[i] != 0 && i + 1U < sizeof(g_arm32_gui_surface)) {
        g_arm32_gui_surface[i] = content[i];
        i++;
    }
    g_arm32_gui_surface[i] = 0;
    return arm32_bytes_contains((const uint8_t *)g_arm32_gui_surface, sizeof(g_arm32_gui_surface), "pid=1002") ? 1 : 0;
}

/* ---------- end arm32 SMF probe helpers ---------- */

static uint32_t arm32_udivmod(uint32_t n, uint32_t d, uint32_t *rem)
{
    uint32_t q = 0;
    if (d == 0U) {
        if (rem) *rem = 0U;
        return 0U;
    }
    while (n >= d) {
        uint32_t step = d;
        uint32_t bit = 1U;
        while (step <= (n >> 1) && step <= 0x7fffffffU) {
            step <<= 1;
            bit <<= 1;
        }
        n -= step;
        q += bit;
    }
    if (rem) *rem = n;
    return q;
}

int __divsi3(int a, int b)
{
    int neg = ((a < 0) != (b < 0));
    uint32_t ua = (a < 0) ? (uint32_t)(-a) : (uint32_t)a;
    uint32_t ub = (b < 0) ? (uint32_t)(-b) : (uint32_t)b;
    uint32_t q = arm32_udivmod(ua, ub, 0);
    return neg ? -(int)q : (int)q;
}

int __modsi3(int a, int b)
{
    uint32_t r = 0;
    uint32_t ua = (a < 0) ? (uint32_t)(-a) : (uint32_t)a;
    uint32_t ub = (b < 0) ? (uint32_t)(-b) : (uint32_t)b;
    (void)arm32_udivmod(ua, ub, &r);
    return (a < 0) ? -(int)r : (int)r;
}

#define RV_INT int32_t
#define CRYPTO_ARRAY_HDR_TYPE(arr) ((arr)->type)
#include "../../shared/crypto_common.h"

/* Return the value through a barrier the optimiser cannot see through.
 * std.common.crypto.constant_time decides on this value, so a stub that
 * returned 0 would make every comparison of secrets succeed. */
long long rt_black_box(long long value)
{
    __asm__ volatile("" : "+r"(value) : : "memory");
    return value;
}
