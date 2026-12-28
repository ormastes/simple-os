#include <stdint.h>
#include <stddef.h>

typedef intptr_t RuntimeValue;

#define UART_BASE 0x10000000UL
#define SIMPLEOS_RV64_FDT_CONSOLE 1
#include "../../common/baremetal_16550_serial.h"
#define SIFIVE_TEST_BASE 0x100000UL
#define VIRTIO_MMIO_BASE 0x10001000UL
#define VIRTIO_MMIO_STRIDE 0x1000UL
#define VIRTIO_MMIO_SLOTS 8U
#define VIRTIO_MAGIC 0x74726976U
#define VIRTIO_DEV_NET 1U
#define VIRTIO_DEV_BLK 2U
#define VIRTQ_DESC_F_NEXT 1U
#define VIRTQ_DESC_F_WRITE 2U
#define VIRTIO_STATUS_ACKNOWLEDGE 1U
#define VIRTIO_STATUS_DRIVER 2U
#define VIRTIO_STATUS_DRIVER_OK 4U
#define VIRTIO_STATUS_FEATURES_OK 8U

#define TAG_MASK    ((uintptr_t)0x7)
#define TAG_INT     ((uintptr_t)0x0)
#define TAG_HEAP    ((uintptr_t)0x1)
#define TAG_FLOAT   ((uintptr_t)0x2)
#define TAG_SPECIAL ((uintptr_t)0x3)
#define NIL_VALUE   ((RuntimeValue)TAG_SPECIAL)
/* Codegen tags (src/compiler_rust/compiler/src/codegen/llvm/instructions.rs
 * `tagged_bool_const`): true = 11, false = 19. Spelled out because this file
 * is #included into a TU that does not see arch/common/baremetal_runtime.h
 * (same reason the literals are spelled out in rt_value_unbox_int below). */
#define TRUE_VALUE  ((RuntimeValue)11)
#define FALSE_VALUE ((RuntimeValue)19)
_Static_assert(TRUE_VALUE == 11, "TRUE_VALUE must match codegen tagged true (11)");
_Static_assert(FALSE_VALUE == 19, "FALSE_VALUE must match codegen tagged false (19)");

#define ENCODE_INT(v) ((RuntimeValue)(((uint64_t)(int64_t)(v) << 3) | TAG_INT))
#define DECODE_INT(v) ((int64_t)(v) >> 3)
#define ENCODE_PTR(p) ((RuntimeValue)((uintptr_t)(p) | TAG_HEAP))
#define DECODE_PTR(v) ((void *)((uintptr_t)(v) & ~TAG_MASK))
#define IS_INT(v)     (((uintptr_t)(v) & TAG_MASK) == TAG_INT)
#define IS_HEAP(v)    (((uintptr_t)(v) & TAG_MASK) == TAG_HEAP)

#define HEAP_STRING 1U
#define HEAP_ARRAY  2U
#define HEAP_ENUM   7U
/* Distinct from HEAP_STRING so a string-builder handle can never be read back
 * as a RuntimeString by rt_string_len / rt_string_data — the two structs have
 * different layouts and a shared tag would silently return garbage. */
#define HEAP_STRING_BUILDER 8U
/* Closure objects. Distinct tag so rt_closure_func_ptr can refuse a handle
 * that is not actually a closure instead of reading a foreign field. */
#define HEAP_CLOSURE 9U
/* Declared with the other heap kinds rather than beside the dict
 * implementation further down, because rt_len / rt_index_get / rt_index_set
 * above it must all recognise a dict receiver. */
#define HEAP_DICT 11U

/* Defined with the dict implementation further down this TU. */
uint64_t     simpleos_dict_count(RuntimeValue dict);
RuntimeValue simpleos_dict_lookup(RuntimeValue dict, RuntimeValue key);
int8_t       simpleos_dict_store(RuntimeValue dict, RuntimeValue key, RuntimeValue item);

typedef struct {
    uint32_t type;
    uint32_t size;
} HeapHeader;

typedef struct {
    HeapHeader hdr;
    uint64_t len;   /* MUST be uint64_t: codegen inlines .len() as an i64 load at offset 8 and places data at offset 16 (see doc/08_tracking/bug/x64_rt_extras_runtime_string_layout_mismatch.md) */
    char data[];
} RuntimeString;
#include "../../common/boot/baremetal_text_letters.h"
_Static_assert(offsetof(RuntimeString, len) == 8, "RuntimeString.len must sit at offset 8: codegen inlines .len() as an i64 load there");
_Static_assert(offsetof(RuntimeString, data) == 16, "RuntimeString.data must sit at offset 16 to match compiler-emitted string objects");

typedef struct {
    HeapHeader hdr;
    uint64_t len;
    uint64_t cap;
    RuntimeValue *items;
} RuntimeArray;

typedef struct {
    HeapHeader hdr;
    uint32_t enum_id;
    uint32_t discriminant;
    RuntimeValue payload;
} RuntimeEnum;

/* Pure-Simple driver/service receipts and PCM staging outgrow the historical
 * 64 KiB bootstrap heap. Keep a fixed, linker-accounted 1 MiB arena. */
/* The bump arena is the region the LINKER SCRIPT already reserves for it:
 * arch/common/linker_riscv_common.ld carves a 64 MB `.heap` between
 * __heap_start and __heap_end and documents it as "for bump allocator", but
 * nothing ever read those symbols -- the arena was a 1 MiB static array and the
 * 64 MB stayed dead address space. 1 MiB cannot hold the in-guest Simple
 * frontend: the riscv64 build-and-run row exhausted it inside make_core_lexer,
 * rv_alloc returned NULL, and the unchecked store faulted with tval=0. `.heap`
 * is NOLOAD, so using it costs the kernel Image no bytes. g_heap_off stays in
 * .bss (zeroed by crt0); rv_alloc does not require a zeroed arena, and
 * rv_calloc zeroes what it hands out. */
extern unsigned char __heap_start[];
extern unsigned char __heap_end[];
/* The HIGH half of the linker-reserved `.heap`. See the matching comment in
 * baremetal_stubs.c: the two riscv64 runtime TUs each keep a private bump
 * cursor, so they must own disjoint halves of the region. */
/* Second of three disjoint thirds of the linker-reserved .heap (baremetal_stubs.c
 * owns the first, ghdl_boot_info_runtime.c the third) -- see the matching
 * comment in baremetal_stubs.c. */
#define RV_HEAP_BASE (__heap_start + ((size_t)(__heap_end - __heap_start) / 3U))
#define RV_HEAP_SIZE ((size_t)(__heap_end - __heap_start) / 3U)
static uintptr_t g_heap_off = 0;
static unsigned char g_virtq[8192] __attribute__((aligned(4096)));
static unsigned char g_dma[1024] __attribute__((aligned(512)));
static unsigned char g_riscv_file_buf[8192] __attribute__((aligned(16)));
static unsigned char g_riscv_process_arena[2][8192] __attribute__((aligned(4096)));
static uint64_t g_riscv_process_entry[2];
static uint64_t g_riscv_process_pid[2];
static uint32_t g_riscv_process_count;
uint64_t g_fb_addr = 0;
uint64_t g_fb_w = 0;
static char g_riscv_gui_surface[256];
static volatile uint32_t *g_blk_mmio = 0;
static uint16_t g_last_used_idx = 0;

extern RuntimeValue spl_start(void);
extern char _stack_top[];

static void serial_puts(const char *s);
/* The one place where this kernel ends for want of memory; never NULL. Weak:
 * the runtimes of one kernel each have a heap and all bring this function. */
__attribute__((weak, noreturn)) void rt_heap_exhausted(size_t bytes)
{
    (void)bytes;
    serial_puts("[PANIC] heap exhausted\r\n");
    for (;;) __asm__ volatile("wfi");
}
#define RV_HEAP_EXHAUSTED_REPORT() rt_heap_exhausted(size)
#define BAREMETAL_ENABLE_ALIGNED_ALLOC 1
/* Kernel-stack guard at the allocation funnel (see boot_entry.c). Defined in
 * boot_entry.c, the one riscv64 boot TU with no duplicate twin, so this hook
 * cannot be shadowed by the OTHER definition the way rt_index_set was. */
void rv64_stack_guard_check(void);
#define RV_ALLOC_GUARD_CHECK() rv64_stack_guard_check()
#include "../../common/baremetal_bump_heap.h"

/* Width-independent helpers shared with riscv32 (rv_memzero, rv_fence, le/rd
 * helpers, virtio-blk driver, FAT32 driver, SMF/ELF loaders, serial_println,
 * rt_qemu_exit_success, rt_native_eq/neq, rt_riscv_nvfs_probe). */
#include "../../common/riscv_common.h"

RuntimeValue rt_qemu_exit_failure(void)
{
    *(volatile uint32_t *)SIFIVE_TEST_BASE = 0x3333U;
    return NIL_VALUE;
}

static RuntimeValue *runtime_array_inline_items(RuntimeArray *a)
{
    return (RuntimeValue *)((unsigned char *)a + sizeof(RuntimeArray));
}

static RuntimeValue *runtime_array_items(RuntimeArray *a)
{
    if (!a) return 0;
    return a->items ? a->items : runtime_array_inline_items(a);
}

static uint64_t simpleos_raw_or_encoded_int(RuntimeValue v)
{
    return IS_INT(v) ? (uint64_t)DECODE_INT(v) : (uint64_t)v;
}

void *malloc(size_t size)
{
    return rv_alloc(size);
}

void free(void *ptr)
{
    (void)ptr;
}

void *calloc(size_t n, size_t size)
{
    size_t total = 0;
    if (!rv_size_mul(n, size, &total)) rt_heap_exhausted((size_t)-1);
    void *ptr = rv_alloc(total);
    if (ptr) {
        unsigned char *bytes = (unsigned char *)ptr;
        for (size_t i = 0; i < total; i++) bytes[i] = 0;
    }
    return ptr;
}

void *memcpy(void *dst, const void *src, size_t n)
{
    volatile unsigned char *d = (volatile unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    if (n >= 8U && (((uintptr_t)d ^ (uintptr_t)s) & 7U) == 0U) {
        while (((uintptr_t)d & 7U) != 0U) {
            *d++ = *s++;
            n--;
        }
        while (n >= 32U) {
            const uint64_t *ws = (const uint64_t *)s;
            volatile uint64_t *wd = (volatile uint64_t *)d;
            wd[0] = ws[0];
            wd[1] = ws[1];
            wd[2] = ws[2];
            wd[3] = ws[3];
            d += 32;
            s += 32;
            n -= 32U;
        }
        while (n >= 8U) {
            *(volatile uint64_t *)d = *(const uint64_t *)s;
            d += 8;
            s += 8;
            n -= 8U;
        }
    }
    while (n > 0U) {
        *d++ = *s++;
        n--;
    }
    return dst;
}

void *realloc(void *ptr, size_t size)
{
    void *next = rv_alloc(size);
    if (!ptr) return next;
    /* The old size is not recorded, but the old block ends before the new one. */
    size_t old = (size_t)((unsigned char *)next - (unsigned char *)ptr);
    return memcpy(next, ptr, old < size ? old : size);
}

int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *pa = (const unsigned char *)a;
    const unsigned char *pb = (const unsigned char *)b;
    for (size_t i = 0; i < n; i++) {
        if (pa[i] != pb[i]) return (int)pa[i] - (int)pb[i];
    }
    return 0;
}

RuntimeValue rt_alloc(RuntimeValue sz)
{
    size_t bytes = (size_t)sz;
    void *ptr = calloc(1, bytes);
    return ptr ? (RuntimeValue)(uintptr_t)ptr : 0;
}

/* Port #45 of the freestanding riscv64 runtime surface.
 *
 * Reached only once module-global initializers actually RUN in-guest: a
 * struct-literal module global lowers to `rt_struct_alloc`. Before
 * boot_entry.c called `__simple_call_module_inits`, every `__module_init_*`
 * was garbage-collected out of the link, so this symbol was never referenced
 * and its absence was invisible.
 *
 * Deliberately NOT a port of the hosted implementation
 * (src/runtime/runtime_memory.c:455), which registers each allocation in an
 * rwlock-guarded tracking table read back by `rt_struct_receiver_valid`.
 * Neither that table nor that validator exists in this freestanding runtime
 * (grep of this boot directory: zero hits for both), so replicating the
 * bookkeeping would add a structure nothing reads. The load-bearing contract
 * is the one the hosted version shares with `rt_alloc`: RAW byte count in
 * (not an encoded RuntimeValue), RAW zeroed pointer out (not encoded), NULL
 * on a non-positive size or on allocation failure. */
uint8_t *rt_struct_alloc(int64_t size)
{
    if (size <= 0) return (uint8_t *)0;
    return (uint8_t *)calloc(1, (size_t)size);
}

RuntimeValue f64_to_bits(RuntimeValue val)
{
    uint64_t fbits = (uint64_t)val >> 3;
    return ENCODE_INT((int64_t)fbits);
}

RuntimeValue spl_f64_to_bits(RuntimeValue val)
{
    return f64_to_bits(val);
}

__attribute__((weak)) RuntimeValue rt_dma_alloc(RuntimeValue size, RuntimeValue align)
{
    size_t bytes = (size_t)simpleos_raw_or_encoded_int(size);
    size_t alignment = (size_t)simpleos_raw_or_encoded_int(align);
    void *ptr = rv_alloc_aligned(bytes, alignment);
    return ptr ? (RuntimeValue)(uintptr_t)ptr : 0;
}

static void serial_puts(const char *s)
{
    uart_puts(s);
}

static void serial_putchar(char c)
{
    uart_putc(c);
}

void log_raw_println(RuntimeValue msg)
{
    if (IS_HEAP(msg)) {
        RuntimeString *s = (RuntimeString *)DECODE_PTR(msg);
        if (s && s->hdr.type == HEAP_STRING && s->len < 4096U) {
            for (uint32_t i = 0; i < s->len; i++) uart_putc(s->data[i]);
        }
    }
    uart_putc('\r');
    uart_putc('\n');
}

static void serial_put_dec(int64_t value)
{
    char buf[32];
    uint32_t pos = 0;
    uint64_t raw = (uint64_t)(value < 0 ? -value : value);
    if (value == 0) {
        uart_putc('0');
        return;
    }
    while (raw > 0 && pos < sizeof(buf)) {
        buf[pos++] = (char)('0' + (raw % 10U));
        raw /= 10U;
    }
    if (value < 0 && pos < sizeof(buf)) buf[pos++] = '-';
    while (pos > 0) uart_putc(buf[--pos]);
}

static void serial_put_hex(uint32_t value)
{
    static const char hex[] = "0123456789abcdef";
    for (int shift = 28; shift >= 0; shift -= 4) {
        uart_putc(hex[(value >> shift) & 0xFU]);
    }
}

RuntimeValue rt_string_new(RuntimeValue data, RuntimeValue len_val)
{
    uintptr_t len = (uintptr_t)len_val;
    if ((int64_t)len_val < 0) rt_heap_exhausted((size_t)-1);
    if (len > 4096U) return NIL_VALUE;
    if (len == 1 && data) return text_letter((const void *)(uintptr_t)data);
    RuntimeString *s = (RuntimeString *)rv_alloc(sizeof(RuntimeString) + len + 1U);
    if (!s) return NIL_VALUE;
    s->hdr.type = HEAP_STRING;
    s->hdr.size = (uint32_t)(sizeof(RuntimeString) + len + 1U);
    s->len = (uint64_t)len;
    const char *src = (const char *)(uintptr_t)data;
    for (uintptr_t i = 0; i < len; i++) {
        s->data[i] = src ? src[i] : 0;
    }
    s->data[len] = 0;
    return ENCODE_PTR(s);
}

static RuntimeValue rt_string_from_cstr(const char *cstr)
{
    uintptr_t len = 0;
    while (cstr && cstr[len] != 0) len++;
    return rt_string_new((RuntimeValue)(uintptr_t)cstr, (RuntimeValue)len);
}

RuntimeValue rt_string_concat(RuntimeValue a, RuntimeValue b)
{
    RuntimeString *sa = IS_HEAP(a) ? (RuntimeString *)DECODE_PTR(a) : 0;
    RuntimeString *sb = IS_HEAP(b) ? (RuntimeString *)DECODE_PTR(b) : 0;
    /* Type-check both sides. Without this a builder or array handle is read
     * through the RuntimeString layout, taking `len` from a foreign field and
     * copying out of a foreign region — the same class of silent corruption as
     * the rt_string_builder_push signature defect above. */
    if (sa && sa->hdr.type != HEAP_STRING) sa = 0;
    if (sb && sb->hdr.type != HEAP_STRING) sb = 0;
    uintptr_t la = sa ? sa->len : 0;
    uintptr_t lb = sb ? sb->len : 0;
    RuntimeString *out = (RuntimeString *)rv_alloc(sizeof(RuntimeString) + la + lb + 1U);
    if (!out) return NIL_VALUE;
    out->hdr.type = HEAP_STRING;
    out->hdr.size = (uint32_t)(sizeof(RuntimeString) + la + lb + 1U);
    out->len = (uint64_t)(la + lb);
    for (uintptr_t i = 0; i < la; i++) out->data[i] = sa->data[i];
    for (uintptr_t i = 0; i < lb; i++) out->data[la + i] = sb->data[i];
    out->data[la + lb] = 0;
    return ENCODE_PTR(out);
}

RuntimeValue rt_value_to_string(RuntimeValue value)
{
    if (IS_HEAP(value)) {
        HeapHeader *hdr = (HeapHeader *)DECODE_PTR(value);
        if (hdr && hdr->type == HEAP_STRING) return value;
        if (hdr && hdr->type == HEAP_ARRAY) return rt_string_from_cstr("<array>");
        return rt_string_from_cstr("<object>");
    }
    if (value == NIL_VALUE) return rt_string_from_cstr("nil");

    int64_t n = IS_INT(value) ? DECODE_INT(value) : (int64_t)value;
    char buf[32];
    uintptr_t pos = 0;
    uint64_t raw = (uint64_t)(n < 0 ? -n : n);
    if (n == 0) buf[pos++] = '0';
    while (raw > 0 && pos < sizeof(buf)) {
        buf[pos++] = (char)('0' + (raw % 10U));
        raw /= 10U;
    }
    if (n < 0) buf[pos++] = '-';
    RuntimeString *out = (RuntimeString *)rv_alloc(sizeof(RuntimeString) + pos + 1U);
    if (!out) return NIL_VALUE;
    out->hdr.type = HEAP_STRING;
    out->hdr.size = (uint32_t)(sizeof(RuntimeString) + pos + 1U);
    out->len = (uint32_t)pos;
    for (uintptr_t i = 0; i < pos; i++) out->data[i] = buf[pos - 1U - i];
    out->data[pos] = 0;
    return ENCODE_PTR(out);
}

RuntimeValue rt_to_string(RuntimeValue value)
{
    return rt_value_to_string(value);
}

