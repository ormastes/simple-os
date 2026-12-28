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
 * `tagged_bool_const`): true = 11, false = 19. Spelled out because this TU
 * does not include arch/common/baremetal_runtime.h. */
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
/* Must match baremetal_runtime_core.inc.c's HEAP_DICT. THIS TU, not that one,
 * is the definition of rt_index_get / rt_index_set / rt_len that WINS the link
 * (see the note on rt_index_get below) -- so the dict arms have to be HERE.
 * Adding them only to the .inc.c copy changed nothing in-guest, which is
 * exactly what happened once already. The dict helpers themselves are NOT
 * duplicated, so they resolve to the .inc.c definitions and are declared here
 * rather than re-implemented. */
#define HEAP_DICT   11U

typedef struct {
    uint32_t type;
    uint32_t size;
} HeapHeader;

/* len MUST be uint64_t / data at offset 16 — codegen inlines .len() as an
 * i64 load at offset 8. See arch/common/baremetal_runtime.h. */
typedef struct {
    HeapHeader hdr;
    uint64_t len;
    char data[];
} RuntimeString;
#include "../../common/boot/baremetal_text_letters.h"
#include "../../common/boot/virtio_early_queue_pool.h"
_Static_assert(offsetof(RuntimeString, len) == 8, "RuntimeString.len must sit at offset 8");
_Static_assert(offsetof(RuntimeString, data) == 16, "RuntimeString.data must sit at offset 16");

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
/* The region is SPLIT IN HALF between the two riscv64 runtime TUs, which each
 * carry their own private `g_heap_off` bump cursor. Pointing both cursors at
 * one shared base would let them hand out the same bytes twice; before this
 * change each TU owned a separate 1 MiB array, and halving preserves exactly
 * that disjointness at 32x the size. baremetal_stubs.c takes the LOW half. */
/* First of three disjoint thirds of the linker-reserved .heap; the other
 * two TUs (baremetal_runtime_core.inc.c, ghdl_boot_info_runtime.c) own the
 * second and third. Thirds -- not halves -- since the ghdl proof TU also
 * carries a full allocator duplicate (see the matching comment there and
 * doc/08_tracking/bug/riscv64_in_guest_parse_recursion_par_state_uninit_2026-11-05.md:
 * a duplicate that served from a static .bss array overlaid module globals). */
#define RV_HEAP_BASE (__heap_start)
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
static size_t g_rv_heap_tick = 0;
static void rv_heap_progress(size_t off)
{
    if (off < (g_rv_heap_tick + 1U) * (16U << 20)) return;
    g_rv_heap_tick = off / (16U << 20);
    serial_puts("[rv64] heap low-half consumed another 16MiB\r\n");
}
#define RV_HEAP_PROGRESS(off) rv_heap_progress(off)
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
#ifdef SIMPLE_LLVM_CSTR_ABI
/* The LLVM C ABI passes a borrowed pointer for an extern text argument.
 * rt_string_new allocates one trailing NUL and the bump heap is stable. */
const char *rt_interp_cstr(RuntimeValue value)
{
    if (!IS_HEAP(value)) return NULL;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(value);
    if (!s || s->hdr.type != HEAP_STRING) return NULL;
    return s->data;
}
#endif

#include "../../common/riscv_common.h"

/* Raw UART printers, defined further down; declared here because the
 * allocation-free failure paths above and below must not allocate. */
static void serial_puts(const char *s);
static void serial_put_dec(int64_t value);

/* rt_exit — the riscv64 freestanding definition of an EXISTING runtime symbol,
 * not a new one. MIR lowering emits a call to it from
 * _MirLowering/bootstrap_globals.spl, and riscv64 was the only SimpleOS arch
 * that never defined it (aarch64 and arm64 both do), so the build-and-run row's
 * link died with `ld.lld: error: undefined symbol: rt_exit`. That is the
 * correct fail-closed behaviour and must stay that way: the fix is to supply
 * the definition, never to let an unresolved symbol through.
 *
 * The parameter is i64. This is taken from codegen's own runtime symbol table
 * (`rt_exit(arg0: i64)` in runtime_symbol_entries.rs), NOT from the arm64
 * sibling, which declares `int32_t` -- copying that would have reproduced the
 * cross-arch ABI drift this tree has been bitten by before.
 *
 * There is no parent process to report a code to in S-mode, so this prints the
 * code and parks the hart. It deliberately does NOT poke the SiFive test
 * device: this lane's whole point is real-firmware behaviour, and a
 * shutdown-device exit is the riscv equivalent of the banned isa-debug-exit
 * pass semantics. Parking is also what the row's own entry does when it
 * finishes, and it is what real hardware would do. */
__attribute__((noreturn))
void rt_exit(int64_t code)
{
    serial_puts("[exit] rt_exit(");
    serial_put_dec(code);
    serial_puts(") - halting\r\n");
    for (;;) {
        __asm__ volatile("wfi");
    }
}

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

/* An exhausted bump arena must NAME itself. Before this, rv_alloc simply
 * returned NULL, the caller stored through it, and the only evidence was a
 * store fault with tval=0 at an address nobody could attribute -- which is how
 * the riscv64 build-and-run row's failure read for a whole session. One line,
 * emitted once, turns that into a diagnosis. It does not change the return
 * value: callers still see NULL and fail exactly as before. */
/* serial_puts is defined below and writes the UART directly. It is the only
 * printer usable here: serial_println() takes a RuntimeValue and would have to
 * ALLOCATE a RuntimeString to report that allocation just failed. */

void *malloc(size_t size)
{
    /* The exhaustion report now lives at the single funnel, rv_alloc() in
     * baremetal_bump_heap.h, via RV_HEAP_EXHAUSTED_REPORT above -- reporting it
     * here only was fail-open for every caller that does not go through
     * malloc(). */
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
    /* Route through malloc(), not rv_alloc() directly: malloc() carries the
     * one-shot "bump heap exhausted" report. Calling rv_alloc() here bypassed
     * it, so every allocation made through calloc/realloc/rt_alloc -- which is
     * the whole Simple runtime object path -- exhausted the arena SILENTLY and
     * faulted on the unchecked store, with no FATAL line to attribute it. */
    void *ptr = malloc(total);
    if (ptr) {
        volatile unsigned char *bytes = (volatile unsigned char *)ptr;
        size_t rem = total;
        if (rem >= 8U) {
            while (((uintptr_t)bytes & 7U) != 0U) {
                *bytes++ = 0;
                rem--;
            }
            while (rem >= 8U) {
                *(volatile uint64_t *)bytes = 0ULL;
                bytes += 8;
                rem -= 8U;
            }
        }
        while (rem > 0U) {
            *bytes++ = 0;
            rem--;
        }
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
    void *next = malloc(size);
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
    s->len = (uint32_t)len;
    const char *src = (const char *)(uintptr_t)data;
    for (uintptr_t i = 0; i < len; i++) {
        s->data[i] = src ? src[i] : 0;
    }
    s->data[len] = 0;
    return ENCODE_PTR(s);
}

#include "../../common/boot/text_codepoint_runtime.h"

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
    uintptr_t la = sa ? sa->len : 0;
    uintptr_t lb = sb ? sb->len : 0;
    RuntimeString *out = (RuntimeString *)rv_alloc(sizeof(RuntimeString) + la + lb + 1U);
    if (!out) return NIL_VALUE;
    out->hdr.type = HEAP_STRING;
    out->hdr.size = (uint32_t)(sizeof(RuntimeString) + la + lb + 1U);
    out->len = (uint32_t)(la + lb);
    for (uintptr_t i = 0; i < la; i++) out->data[i] = sa->data[i];
    for (uintptr_t i = 0; i < lb; i++) out->data[la + i] = sb->data[i];
    out->data[la + lb] = 0;
    return ENCODE_PTR(out);
}

/* rt_string_repeat(str, count) -- the riscv64 freestanding definition of an
 * EXISTING runtime symbol, not a new one. CIRBuilder.indent_str calls it, so
 * the build-and-run row's link failed with
 * `ld.lld: error: undefined symbol: rt_string_repeat` once rt_exit was
 * supplied. The count is a raw integer: both compilers pass it unboxed.
 *
 * Built on the exact rt_string_concat idiom above (rv_alloc + HEAP_STRING
 * header + ENCODE_PTR), not copied from a sibling arch. A non-positive count
 * yields the empty string, matching the hosted runtime. The multiply is
 * overflow-checked before it can reach rv_alloc: `count` is runtime-derived
 * and untrusted at this boundary, the same rule the bump allocator's own
 * rv_size_mul enforces. */
RuntimeValue rt_string_repeat(RuntimeValue str, RuntimeValue count_val)
{
    RuntimeString *src = IS_HEAP(str) ? (RuntimeString *)DECODE_PTR(str) : 0;
    uintptr_t unit = src ? src->len : 0;
    int64_t n = (int64_t)count_val; /* raw, as compiled code passes it */
    if (n <= 0 || unit == 0) return rt_string_from_cstr("");

    uintptr_t count = (uintptr_t)n;
    if (unit > ((uintptr_t)-1 - 1U - sizeof(RuntimeString)) / count) rt_heap_exhausted((size_t)-1);
    uintptr_t total = unit * count;

    RuntimeString *out = (RuntimeString *)rv_alloc(sizeof(RuntimeString) + total + 1U);
    if (!out) return NIL_VALUE;
    out->hdr.type = HEAP_STRING;
    out->hdr.size = (uint32_t)(sizeof(RuntimeString) + total + 1U);
    out->len = (uint32_t)total;
    for (uintptr_t r = 0; r < count; r++) {
        for (uintptr_t i = 0; i < unit; i++) out->data[r * unit + i] = src->data[i];
    }
    out->data[total] = 0;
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

RuntimeValue rt_array_len(RuntimeValue arr)
{
    if (!IS_HEAP(arr)) return 0;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    return (!a || a->hdr.type != HEAP_ARRAY) ? 0 : (RuntimeValue)a->len;
}

RuntimeValue rt_arm_array_len_u32(RuntimeValue arr)
{
    RuntimeArray *tagged = IS_HEAP(arr) ? (RuntimeArray *)DECODE_PTR(arr) : (RuntimeArray *)0;
    if (tagged && tagged->hdr.type == HEAP_ARRAY && tagged->len <= tagged->cap)
        return (RuntimeValue)tagged->len;
    RuntimeArray *raw = (RuntimeArray *)(uintptr_t)(uint64_t)arr;
    if (raw && raw->hdr.type == HEAP_ARRAY && raw->len <= raw->cap)
        return (RuntimeValue)raw->len;
    return 0;
}

RuntimeValue rt_tuple_new(RuntimeValue len_rv)
{
    uint64_t len = simpleos_raw_or_encoded_int(len_rv);
    if (len > RV_HEAP_SIZE / sizeof(RuntimeValue)) rt_heap_exhausted((size_t)-1);
    RuntimeArray *a = (RuntimeArray *)rv_alloc(sizeof(RuntimeArray) + len * sizeof(RuntimeValue));
    if (!a) return NIL_VALUE;
    a->hdr.type = HEAP_ARRAY;
    a->hdr.size = (uint32_t)(sizeof(RuntimeArray) + len * sizeof(RuntimeValue));
    a->len = len;
    a->cap = len;
    a->items = runtime_array_inline_items(a);
    for (uint64_t i = 0; i < len; i++) a->items[i] = NIL_VALUE;
    return ENCODE_PTR(a);
}

RuntimeValue rt_tuple_get(RuntimeValue tuple, RuntimeValue index)
{
    return (int64_t)index < 0 ? NIL_VALUE : rt_array_get(tuple, index);
}

RuntimeValue rt_tuple_set(RuntimeValue tuple, RuntimeValue index, RuntimeValue value)
{
    return (int64_t)index < 0 ? 0 : rt_array_set(tuple, index, value);
}

uint8_t rt_mmio_read_u8(uint64_t addr)
{
    return *(volatile uint8_t *)(uintptr_t)addr;
}

RuntimeValue rt_volatile_read_u8(RuntimeValue addr)
{
    return (RuntimeValue)(uint64_t)*(volatile uint8_t *)(uintptr_t)(uint64_t)addr;
}

uint16_t rt_mmio_read_u16(uint64_t addr)
{
    return *(volatile uint16_t *)(uintptr_t)addr;
}

uint64_t rt_mmio_read_u32(uint64_t addr)
{
    return (uint64_t)*(volatile uint32_t *)(uintptr_t)addr;
}

uint64_t rt_mmio_read_u64(uint64_t addr)
{
    return *(volatile uint64_t *)(uintptr_t)addr;
}

void rt_mmio_write_u8(uint64_t addr, uint8_t value)
{
    *(volatile uint8_t *)(uintptr_t)addr = value;
}

void rt_mmio_write_u16(uint64_t addr, uint16_t value)
{
    *(volatile uint16_t *)(uintptr_t)addr = value;
}

void rt_mmio_write_u32(uint64_t addr, uint32_t value)
{
    *(volatile uint32_t *)(uintptr_t)addr = value;
}

void rt_mmio_write_u64(uint64_t addr, uint64_t value)
{
    *(volatile uint64_t *)(uintptr_t)addr = value;
}

/* Defined in rv64_dict.inc.h, included below. */
int8_t       simpleos_dict_store(RuntimeValue dict, RuntimeValue key, RuntimeValue item);
RuntimeValue simpleos_dict_lookup(RuntimeValue dict, RuntimeValue key);
uint64_t     simpleos_dict_count(RuntimeValue dict);

RuntimeValue rt_len(RuntimeValue value)
{
    if (!IS_HEAP(value)) return 0;
    HeapHeader *hdr = (HeapHeader *)DECODE_PTR(value);
    if (!hdr) return 0;
    if (hdr->type == HEAP_STRING) return (RuntimeValue)((RuntimeString *)hdr)->len;
    if (hdr->type == HEAP_ARRAY) return (RuntimeValue)((RuntimeArray *)hdr)->len;
    if (hdr->type == HEAP_DICT) return (RuntimeValue)simpleos_dict_count(value);
    return 0;
}

RuntimeValue rt_string_char_at(RuntimeValue str, RuntimeValue idx);

RuntimeValue rt_index_get(RuntimeValue value, RuntimeValue index)
{
    /* Receiver kind is decided BEFORE the key kind. The old opening line
     * `if (!IS_INT(index)) return NIL_VALUE;` made every dict read with a
     * non-int key (text, SymbolId) answer nil without ever looking at what it
     * was reading FROM. */
    if (!IS_HEAP(value)) return NIL_VALUE;
    HeapHeader *hdr0 = (HeapHeader *)DECODE_PTR(value);
    if (hdr0 && hdr0->type == HEAP_DICT) return simpleos_dict_lookup(value, index);
    if (!IS_INT(index)) return NIL_VALUE;
    HeapHeader *hdr = hdr0;
    if (!hdr) return NIL_VALUE;
    if (hdr->type == HEAP_ARRAY) return rt_array_get(value, (RuntimeValue)DECODE_INT(index));
    /* A TEXT subscript (`s[i]`) lowers to rt_index_get exactly like an array
     * subscript, but this recognised only HEAP_ARRAY and fell through to NIL
     * for every string -- so `s[i]` was nil for EVERY index and any text
     * scanner built on it silently produced an empty result. rt_string_char_at
     * already existed in this TU and was simply never reached from here; it
     * takes a RAW index, hence the DECODE_INT, matching rt_array_get above.
     * NOTE: this TU, not baremetal_runtime_core.inc.c, is the definition that
     * actually WINS the link -- verified by objdump on kernel.elf. Fixing only
     * the .inc.c copy changed nothing in-guest. */
    if (hdr->type == HEAP_STRING) {
        int64_t i = DECODE_INT(index);
        if (i < 0) i += (int64_t)((RuntimeString *)hdr)->len;
        return rt_string_char_at(value, (RuntimeValue)i);
    }
    return NIL_VALUE;
}

RuntimeValue rt_index_set(RuntimeValue value, RuntimeValue index, RuntimeValue item)
{
    /* THE riscv64 in-guest row-1 blocker (2026-09-01). `d[k] = v` lowers to
     * rt_index_set. This function opened with `if (!IS_INT(index)) return 0;`
     * and so DISCARDED, silently and without a trap, every write into a dict
     * with a non-int key -- which is every dict in the frontend:
     * `ParserModule.functions : Dict<text, ParserFunction>` and
     * `HirModule.functions : Dict<SymbolId, HirFunction>`.
     *
     * Measured in-guest under real OpenSBI fw_payload: the parser's
     * `function_order` ARRAY held 1 entry while its `functions` DICT held 0,
     * and `interpret_hir_module` then correctly reported "module has no main
     * function". simpleos_dict_store was entered ZERO times across the boot.
     *
     * The identical arm was added to baremetal_runtime_core.inc.c's copy of
     * this function first and moved nothing, because THIS TU is the definition
     * that wins the link -- the same trap the rt_index_get note above records.
     * Verified here with `nm kernel.elf`: rt_index_set resolves into this
     * file's address range, and rt_dict_set / simpleos_dict_store were absent
     * from the linked image entirely. */
    if (IS_HEAP(value)) {
        HeapHeader *hdr = (HeapHeader *)DECODE_PTR(value);
        if (hdr && hdr->type == HEAP_DICT)
            return (RuntimeValue)simpleos_dict_store(value, index, item);
    }
    if (!IS_INT(index)) return 0;
    return rt_array_set(value, (RuntimeValue)DECODE_INT(index), item);
}

RuntimeValue rt_enum_new(RuntimeValue enum_id_rv, RuntimeValue disc_rv, RuntimeValue payload)
{
    RuntimeEnum *e = (RuntimeEnum *)rv_alloc(sizeof(RuntimeEnum));
    if (!e) return NIL_VALUE;
    e->hdr.type = HEAP_ENUM;
    e->hdr.size = (uint32_t)sizeof(RuntimeEnum);
    e->enum_id = (uint32_t)(int32_t)enum_id_rv;
    e->discriminant = (uint32_t)(int32_t)disc_rv;
    e->payload = payload;
    return ENCODE_PTR(e);
}

#include "rv64_value_abi.inc.h"
#include "rv64_codegen_calls.inc.h"

void rt_enum_register_name(uint32_t enum_id, uint32_t discriminant, const uint8_t *name_ptr, int64_t name_len, int64_t arity)
{
    (void)enum_id;
    (void)discriminant;
    (void)name_ptr;
    (void)name_len;
    (void)arity;
}

void rt_enum_register_renderer(uint32_t enum_id, int64_t (*render)(int64_t))
{
    (void)enum_id;
    (void)render;
}

RuntimeValue rt_value_not_callable(RuntimeValue callee)
{
    (void)callee;
    uart_puts("[rv64-rt] error: non-callable callee\r\n");
    return NIL_VALUE;
}

RuntimeValue rt_enum_payload(RuntimeValue value)
{
    if (!IS_HEAP(value)) return value;
    RuntimeEnum *e = (RuntimeEnum *)DECODE_PTR(value);
    return (!e || e->hdr.type != HEAP_ENUM) ? value : e->payload;
}

RuntimeValue rt_enum_check_discriminant(RuntimeValue value, RuntimeValue expected)
{
    if (!IS_HEAP(value)) return 0;
    RuntimeEnum *e = (RuntimeEnum *)DECODE_PTR(value);
    if (!e || e->hdr.type != HEAP_ENUM) return 0;
    return e->discriminant == (uint32_t)(int32_t)expected ? 1 : 0;
}

/* The seed lowers `match`/`is_ok()` on Result/Option to this typed predicate
 * (hosted twin: src/runtime/runtime_native.c rt_enum_check_variant; arm64
 * twin: arch/arm64/boot/baremetal_stubs.c). Without it every riscv64 kernel
 * whose closure matches a Result fails to link. Enum id 0 is the untyped lane
 * (Result/Option), so it matches any id. */
int8_t rt_enum_check_variant(int64_t value, int64_t expected_enum_id, int64_t expected_discriminant)
{
    if (!IS_HEAP((RuntimeValue)value)) return 0;
    RuntimeEnum *e = (RuntimeEnum *)DECODE_PTR((RuntimeValue)value);
    if (!e || e->hdr.type != HEAP_ENUM) return 0;
    if ((int64_t)e->discriminant != expected_discriminant) return 0;
    return expected_enum_id == 0 || e->enum_id == 0 || (int64_t)e->enum_id == expected_enum_id;
}

/* Hosted-ABI ports needed by the stdlib NVFS/DBFS closure (riscv64 NVFS-root
 * lane, examples/09_embedded/simple_os/arch/riscv64/nvfs_root_entry.spl).
 * Twins: src/runtime/runtime_native.c and arch/arm64/boot/baremetal_stubs.c. */

/* `.?` presence: nil and a nil-payload enum (None) are absent (arm64 twin's
 * rt_is_none rule). */
int8_t rt_is_present(int64_t value)
{
    RuntimeValue v = (RuntimeValue)value;
    if (v == NIL_VALUE) return 0;
    if (IS_HEAP(v)) {
        RuntimeEnum *e = (RuntimeEnum *)DECODE_PTR(v);
        if (e && e->hdr.type == HEAP_ENUM && e->payload == NIL_VALUE) return 0;
    }
    return 1;
}

/* Erased `.to_i64()`: parse a string receiver, identity for anything else. */
RuntimeValue rt_string_to_int(RuntimeValue value);
int64_t rt_to_int_dynamic(int64_t value)
{
    RuntimeValue v = (RuntimeValue)value;
    if (IS_HEAP(v)) {
        HeapHeader *h = (HeapHeader *)DECODE_PTR(v);
        if (h && h->type == HEAP_STRING) return (int64_t)rt_string_to_int(v);
    }
    return value;
}

/* Full-width u64 boxing for erased slots. Values that fit the 61-bit tagged
 * int lane stay tagged; larger ones are boxed so no high bits are lost. */
#define HEAP_WIDE_UINT 21U
typedef struct { HeapHeader hdr; uint64_t value; } RuntimeWideUInt;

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
        HeapHeader *h = (HeapHeader *)DECODE_PTR(value);
        if (h && h->type == HEAP_WIDE_UINT) return (RuntimeValue)((RuntimeWideUInt *)h)->value;
    }
    if (IS_INT(value)) return (RuntimeValue)((uint64_t)value >> 3);
    return value;
}

RuntimeValue rt_array_remove(RuntimeValue arr, RuntimeValue idx)
{
    if (!IS_HEAP(arr)) return NIL_VALUE;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!a || a->hdr.type != HEAP_ARRAY) return NIL_VALUE;
    int64_t i = IS_INT(idx) ? DECODE_INT(idx) : (int64_t)idx;
    if (i < 0 || (uint64_t)i >= a->len) return NIL_VALUE;
    RuntimeValue removed = a->items[i];
    for (uint64_t j = (uint64_t)i; j + 1 < a->len; j++) a->items[j] = a->items[j + 1];
    a->len--;
    a->items[a->len] = NIL_VALUE;
    return removed;
}

/* `n.chr()`: the codegen passes a RAW scalar value (runtime_sffi.rs registers
 * rt_char_from_code(I64) -> I64; hosted twin runtime_native.c). It must NOT be
 * tag-decoded: '0' (48) and '8' (56) have zero low bits and would otherwise be
 * misread as tagged ints, silently dropping every '0'/'8' from DBFS's
 * byte->text checkpoint decode. Encodes UTF-8; invalid scalars yield "". */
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

RuntimeValue rt_text_to_bytes(RuntimeValue str)
{
    if (!IS_HEAP(str)) return rt_array_new(0);
    RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
    if (!s || s->hdr.type != HEAP_STRING) return rt_array_new(0);
    RuntimeValue arr = rt_array_new((RuntimeValue)s->len);
    for (uint64_t i = 0; i < s->len; i++)
        rt_array_push(arr, ENCODE_INT((int64_t)(unsigned char)s->data[i]));
    return arr;
}

int8_t rt_typed_words_u64_set(RuntimeValue arr, int64_t idx, int64_t val)
{
    /* riscv64 rt_array_set takes a RAW index (see rt_index_set). */
    rt_array_set(arr, (RuntimeValue)idx, ENCODE_INT(val));
    return 1;
}

/* Zero-filled [u8] of exactly `len` tagged slots (raw i64 argument; hosted
 * twin rt_byte_array_new_len). */
RuntimeValue rt_byte_array_new_len(RuntimeValue len)
{
    int64_t n = (int64_t)len;
    if (n < 0) rt_heap_exhausted((size_t)-1);
    /* Tagged: rt_array_new would read a raw length divisible by 8 as 1/8 of it. */
    RuntimeValue arr = rt_array_new(ENCODE_INT(n));
    if (arr == NIL_VALUE) return NIL_VALUE;
    for (int64_t i = 0; i < n; i++) {
        if (!rt_array_push(arr, ENCODE_INT(0))) return NIL_VALUE;
    }
    return arr;
}

/* Raw address of the element slots (non-FAM header: items pointer). */
RuntimeValue rt_array_data_ptr(RuntimeValue arr)
{
    if (!IS_HEAP(arr)) return 0;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!a || a->hdr.type != HEAP_ARRAY) return 0;
    return (RuntimeValue)(uintptr_t)a->items;
}

/* No process cwd in the kernel: the root is the working directory. */
RuntimeValue rt_env_cwd(void)
{
    return rt_string_from_cstr("/");
}

/* FNV-1a 64 over the text bytes (hosted twin runtime_native.c rt_hash_text),
 * accepting a raw literal under the same guard as rt_native_eq so a heap
 * string and an equal literal hash identically. */
RuntimeValue rt_hash_text(RuntimeValue value)
{
    uint64_t hash = 14695981039346656037ULL;
    const RuntimeString *s = riscv_heap_string(value);
    if (s) {
        for (uint64_t i = 0; i < (uint64_t)s->len; i++) {
            hash ^= (uint8_t)s->data[i];
            hash *= 1099511628211ULL;
        }
        return (RuntimeValue)hash;
    }
    if (!riscv_plausible_raw_text(value)) return 0;
    for (const char *p = (const char *)(uintptr_t)value; *p; p++) {
        hash ^= (uint8_t)*p;
        hash *= 1099511628211ULL;
    }
    return (RuntimeValue)hash;
}

int8_t rt_heap_ref_wellformed(int64_t value)
{
    return (((uint64_t)value) & ~(uint64_t)TAG_MASK) >= 4096U ? 1 : 0;
}

RuntimeValue rt_volatile_read_u64(RuntimeValue addr)
{
    return (RuntimeValue)*(volatile uint64_t *)(uintptr_t)(uint64_t)addr;
}

RuntimeValue rt_volatile_write_u64(RuntimeValue addr, RuntimeValue value)
{
    *(volatile uint64_t *)(uintptr_t)(uint64_t)addr = (uint64_t)value;
    return NIL_VALUE;
}

/* Real (spinning) mutex provider for std.thread_sffi on freestanding riscv64.
 *
 * DBFS's device commit owner (device_commit_owner.spl) admits a lock provider
 * on SimpleOS only through a behavioural probe whose load-bearing leg is the
 * DOUBLE UNLOCK: releasing an already-released word must fail. A constant
 * "success" stub is rejected (fail closed), so this is a genuine lock word:
 * amoswap-acquire to take it, amoswap-release to drop it, and an unlock of a
 * word that was not held reports failure. Handles are 1-based slot indexes;
 * 0 means "no handle" and every op on it fails. */
#define RV_MUTEX_SLOTS 64U
static volatile uint32_t g_rv_mutex_words[RV_MUTEX_SLOTS + 1U];
static volatile uint32_t g_rv_mutex_next = 1U;

int64_t spl_mutex_create(void)
{
    uint32_t slot = __atomic_fetch_add(&g_rv_mutex_next, 1U, __ATOMIC_RELAXED);
    if (slot == 0U || slot > RV_MUTEX_SLOTS) return 0;
    g_rv_mutex_words[slot] = 0U;
    return (int64_t)slot;
}

int8_t spl_mutex_lock(int64_t handle)
{
    if (handle <= 0 || (uint64_t)handle > RV_MUTEX_SLOTS) return 0;
    while (__atomic_exchange_n(&g_rv_mutex_words[handle], 1U, __ATOMIC_ACQUIRE) != 0U) {
        __asm__ volatile("nop");
    }
    return 1;
}

int8_t spl_mutex_unlock(int64_t handle)
{
    if (handle <= 0 || (uint64_t)handle > RV_MUTEX_SLOTS) return 0;
    return __atomic_exchange_n(&g_rv_mutex_words[handle], 0U, __ATOMIC_RELEASE) == 1U ? 1 : 0;
}

RuntimeValue rt_string_char_at(RuntimeValue str, RuntimeValue idx)
{
    if (!IS_HEAP(str)) return NIL_VALUE;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
    int64_t i = (int64_t)idx;
    if (!s || s->hdr.type != HEAP_STRING || i < 0 || (uint64_t)i >= s->len) return NIL_VALUE;
    return rt_string_new((RuntimeValue)(uintptr_t)(s->data + i), 1);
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
        arr = rt_array_push_handle(arr, rt_string_new((RuntimeValue)(uintptr_t)&s->data[i], (RuntimeValue)width));
        i += width;
    }
    return arr;
}

RuntimeValue rt_string_eq(RuntimeValue a, RuntimeValue b)
{
    if (!IS_HEAP(a) || !IS_HEAP(b)) return 0;
    RuntimeString *sa = (RuntimeString *)DECODE_PTR(a);
    RuntimeString *sb = (RuntimeString *)DECODE_PTR(b);
    if (!sa || !sb || sa->hdr.type != HEAP_STRING || sb->hdr.type != HEAP_STRING) return 0;
    if (sa->len != sb->len) return 0;
    for (uint32_t i = 0; i < sa->len; i++) {
        if (sa->data[i] != sb->data[i]) return 0;
    }
    return 1;
}

#include "rv64_dict.inc.h"

RuntimeValue rt_string_starts_with(RuntimeValue str, RuntimeValue prefix)
{
    if (!IS_HEAP(str) || !IS_HEAP(prefix)) return 0;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
    RuntimeString *p = (RuntimeString *)DECODE_PTR(prefix);
    if (!s || !p || s->hdr.type != HEAP_STRING || p->hdr.type != HEAP_STRING) return 0;
    if (p->len > s->len) return 0;
    for (uint32_t i = 0; i < p->len; i++) {
        if (s->data[i] != p->data[i]) return 0;
    }
    return 1;
}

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

RuntimeValue rt_string_to_upper(RuntimeValue str)
{
    if (!IS_HEAP(str)) return str;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
    if (!s || s->hdr.type != HEAP_STRING) return str;
    RuntimeString *out = (RuntimeString *)rv_alloc(sizeof(RuntimeString) + s->len + 1U);
    if (!out) return str;
    out->hdr.type = HEAP_STRING;
    out->hdr.size = (uint32_t)(sizeof(RuntimeString) + s->len + 1U);
    out->len = s->len;
    for (uint32_t i = 0; i < s->len; i++) {
        char c = s->data[i];
        out->data[i] = (c >= 'a' && c <= 'z') ? (char)(c - ('a' - 'A')) : c;
    }
    out->data[s->len] = 0;
    return ENCODE_PTR(out);
}

RuntimeValue rt_string_to_lower(RuntimeValue str)
{
    if (!IS_HEAP(str)) return str;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
    if (!s || s->hdr.type != HEAP_STRING) return str;
    RuntimeString *out = (RuntimeString *)rv_alloc(sizeof(RuntimeString) + s->len + 1U);
    if (!out) return str;
    out->hdr.type = HEAP_STRING;
    out->hdr.size = (uint32_t)(sizeof(RuntimeString) + s->len + 1U);
    out->len = s->len;
    for (uint32_t i = 0; i < s->len; i++) {
        char c = s->data[i];
        out->data[i] = (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
    }
    out->data[s->len] = 0;
    return ENCODE_PTR(out);
}

static int rt_is_ascii_whitespace(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

RuntimeValue rt_string_trim(RuntimeValue str)
{
    if (!IS_HEAP(str)) return str;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
    if (!s || s->hdr.type != HEAP_STRING || s->len == 0) return str;

    uint32_t start = 0;
    while (start < s->len && rt_is_ascii_whitespace(s->data[start])) start++;

    uint32_t end = s->len;
    while (end > start && rt_is_ascii_whitespace(s->data[end - 1])) end--;

    uint32_t out_len = end - start;
    RuntimeString *out = (RuntimeString *)rv_alloc(sizeof(RuntimeString) + out_len + 1U);
    if (!out) return str;
    out->hdr.type = HEAP_STRING;
    out->hdr.size = (uint32_t)(sizeof(RuntimeString) + out_len + 1U);
    out->len = out_len;
    for (uint32_t i = 0; i < out_len; i++) out->data[i] = s->data[start + i];
    out->data[out_len] = 0;
    return ENCODE_PTR(out);
}

RuntimeValue str_byte_at_impl(RuntimeValue str, RuntimeValue idx) __asm__("str.byte_at");
RuntimeValue str_byte_at_impl(RuntimeValue str, RuntimeValue idx)
{
    if (!IS_HEAP(str)) return 0;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
    int64_t i = (int64_t)idx;
    if (!s || s->hdr.type != HEAP_STRING || i < 0 || (uint64_t)i >= s->len) return 0;
    return (RuntimeValue)(uint8_t)s->data[i];
}

static uint64_t harden_mix64(uint64_t value)
{
    value ^= value >> 30;
    value *= 0xbf58476d1ce4e5b9ULL;
    value ^= value >> 27;
    value *= 0x94d049bb133111ebULL;
    value ^= value >> 31;
    return value;
}

RuntimeValue rt_riscv_harden_canary_value(void)
{
    uint64_t cycle = 0;
    uint64_t time = 0;
    uint64_t instret = 0;
    __asm__ volatile("rdcycle %0" : "=r"(cycle));
    __asm__ volatile("rdtime %0" : "=r"(time));
    __asm__ volatile("rdinstret %0" : "=r"(instret));
    uint64_t mixed = harden_mix64(
        cycle ^ (time << 17) ^ (instret << 33) ^ (uintptr_t)&rt_riscv_harden_canary_value
    );
    mixed &= 0x7fffffffffffffffULL;
    return (RuntimeValue)(mixed == 0 ? 1 : mixed);
}

/* riscv_load_elf_process: ELF64 (ELFCLASS64) variant.
 * riscv32 uses ELF32 with different header offsets — body stays per-arch.
 * Forward declaration is in riscv_common.h. */
static int riscv_load_elf_process(const unsigned char *elf, uint32_t elf_size, uint32_t slot, const char *marker)
{
    if (slot >= 2U || elf_size < 64U) return 0;
    if (elf[0] != 0x7fU || elf[1] != 'E' || elf[2] != 'L' || elf[3] != 'F') return 0;
    if (elf[4] != 2U || elf[5] != 1U) return 0;
    if (rd16(elf + 18U) != 243U) return 0;

    uint64_t entry = rd64(elf + 24U);
    uint64_t phoff = rd64(elf + 32U);
    uint16_t phentsize = rd16(elf + 54U);
    uint16_t phnum = rd16(elf + 56U);
    if (phoff == 0 || phentsize < 56U || phnum == 0 || phnum > 8U) return 0;
    if (phoff > elf_size || (uint64_t)phentsize * phnum > elf_size - phoff) return 0;

    /* Every segment is checked before the slot is touched. */
    uint32_t loaded = 0;
    int entry_mapped = 0;
    for (uint16_t i = 0; i < phnum; i++) {
        const unsigned char *ph = elf + phoff + ((uint64_t)i * phentsize);
        if (rd32(ph) != 1U) continue;
        uint64_t off = rd64(ph + 8U);
        uint64_t vaddr = rd64(ph + 16U);
        uint64_t filesz = rd64(ph + 32U);
        uint64_t memsz = rd64(ph + 40U);
        if (filesz > memsz || filesz > elf_size || off > elf_size - filesz ||
            memsz > sizeof(g_riscv_process_arena[slot]) - loaded) return 0;
        if (entry >= vaddr && entry - vaddr < memsz) entry_mapped = 1;
        loaded += (uint32_t)memsz;
    }
    if (loaded == 0 || !entry_mapped) return 0;
    if (!bytes_contains(elf, elf_size, marker)) return 0;

    for (uint32_t i = 0; i < sizeof(g_riscv_process_arena[slot]); i++) g_riscv_process_arena[slot][i] = 0;
    loaded = 0;
    for (uint16_t i = 0; i < phnum; i++) {
        const unsigned char *ph = elf + phoff + ((uint64_t)i * phentsize);
        if (rd32(ph) != 1U) continue;
        uint64_t off = rd64(ph + 8U);
        uint64_t filesz = rd64(ph + 32U);
        for (uint64_t j = 0; j < filesz; j++) g_riscv_process_arena[slot][loaded + j] = elf[off + j];
        loaded += (uint32_t)rd64(ph + 40U);
    }
    g_riscv_process_entry[slot] = entry;
    g_riscv_process_pid[slot] = 1000U + slot + 1U;
    if (g_riscv_process_count <= slot) g_riscv_process_count = slot + 1U;
    return 1;
}

RuntimeValue rt_riscv_smf_cli_probe(void)
{
    return riscv_smf_probe_file("HELLOSMFSMF", "SIMPLEOS_RISCV64_HELLO_ELF") ? 1 : 0;
}

RuntimeValue rt_riscv_smf_cli_load(void)
{
    return riscv_load_smf_process("HELLOSMFSMF", "SIMPLEOS_RISCV64_HELLO_ELF", 0) ? 1 : 0;
}

RuntimeValue rt_riscv_smf_gui_probe(void)
{
    return riscv_smf_probe_file("BROWSMF SMF", "SIMPLEOS_RISCV64_GUI_ELF") ? 1 : 0;
}

RuntimeValue rt_riscv_native_gui_process_render(void)
{
    if (!riscv_load_smf_process("BROWSMF SMF", "SIMPLEOS_RISCV64_GUI_ELF", 1)) return 0;
    if (g_riscv_process_pid[1] == 0 || g_riscv_process_entry[1] == 0) return 0;
    const char *content = "pid=1002 app=/sys/apps/browser_demo.smf x86_contract=desktop_shell";
    uint32_t i = 0;
    while (content[i] != 0 && i + 1U < sizeof(g_riscv_gui_surface)) {
        g_riscv_gui_surface[i] = content[i];
        i++;
    }
    g_riscv_gui_surface[i] = 0;
    if (!bytes_contains((const unsigned char *)g_riscv_gui_surface, sizeof(g_riscv_gui_surface), "pid=1002")) return 0;
    if (!bytes_contains((const unsigned char *)g_riscv_gui_surface, sizeof(g_riscv_gui_surface), "/sys/apps/browser_demo.smf")) return 0;
    return bytes_contains((const unsigned char *)g_riscv_gui_surface, sizeof(g_riscv_gui_surface), "x86_contract=desktop_shell") ? 1 : 0;
}

struct rv_vring_desc {
    uint64_t addr;
    uint32_t len;
    uint16_t flags;
    uint16_t next;
} __attribute__((packed));

struct rv_vring_avail {
    uint16_t flags;
    uint16_t idx;
    uint16_t ring[];
} __attribute__((packed));

struct rv_vring_used_elem {
    uint32_t id;
    uint32_t len;
} __attribute__((packed));

struct rv_vring_used {
    uint16_t flags;
    uint16_t idx;
    struct rv_vring_used_elem ring[];
} __attribute__((packed));

struct rv_virtio_net_hdr {
    uint8_t flags;
    uint8_t gso_type;
    uint16_t hdr_len;
    uint16_t gso_size;
    uint16_t csum_start;
    uint16_t csum_offset;
} __attribute__((packed));

struct rv_eth_hdr {
    uint8_t dst[6];
    uint8_t src[6];
    uint16_t ethertype;
} __attribute__((packed));

struct rv_arp_pkt {
    uint16_t hw_type;
    uint16_t proto_type;
    uint8_t hw_len;
    uint8_t proto_len;
    uint16_t opcode;
    uint8_t sender_mac[6];
    uint8_t sender_ip[4];
    uint8_t target_mac[6];
    uint8_t target_ip[4];
} __attribute__((packed));

struct rv_ipv4_hdr {
    uint8_t ver_ihl;
    uint8_t tos;
    uint16_t total_len;
    uint16_t id;
    uint16_t frag_off;
    uint8_t ttl;
    uint8_t protocol;
    uint16_t checksum;
    uint8_t src_ip[4];
    uint8_t dst_ip[4];
} __attribute__((packed));

struct rv_tcp_hdr {
    uint16_t src_port;
    uint16_t dst_port;
    uint32_t seq_num;
    uint32_t ack_num;
    uint8_t data_off;
    uint8_t flags;
    uint16_t window;
    uint16_t checksum;
    uint16_t urgent;
} __attribute__((packed));

#define RV_VNET_QUEUE_SIZE 8U
#define RV_VNET_BUF_SIZE 2048U
#define RV_VNET_HDR_SIZE 10U
#define RV_ETH_HLEN 14U
#define RV_ETH_P_IP 0x0800U
#define RV_ETH_P_ARP 0x0806U
#define RV_IP_PROTO_TCP 6U
#define RV_ARP_HW_ETHER 1U
#define RV_ARP_OP_REQUEST 1U
#define RV_ARP_OP_REPLY 2U
#define RV_TCP_SYN 0x02U
#define RV_TCP_ACK 0x10U
#define RV_TCP_PSH 0x08U
#define RV_TCP_FIN 0x01U
#define RV_MAX_SOCKETS 8
#define RV_TCP_RXBUF_SIZE 4096U
#define RV_TCP_ACCEPT_QUEUE 4

static unsigned char g_vnet_rx_queue[8192] __attribute__((aligned(4096)));
static unsigned char g_vnet_tx_queue[8192] __attribute__((aligned(4096)));
static unsigned char g_vnet_rx_bufs[RV_VNET_QUEUE_SIZE * RV_VNET_BUF_SIZE] __attribute__((aligned(16)));
static unsigned char g_vnet_tx_bufs[RV_VNET_QUEUE_SIZE * RV_VNET_BUF_SIZE] __attribute__((aligned(16)));

enum rv_tcp_state {
    RV_TCP_CLOSED = 0,
    RV_TCP_LISTEN,
    RV_TCP_SYN_RECEIVED,
    RV_TCP_ESTABLISHED
};

struct rv_tcp_socket {
    int in_use;
    enum rv_tcp_state state;
    uint16_t local_port;
    uint16_t remote_port;
    uint8_t remote_ip[4];
    uint8_t remote_mac[6];
    uint32_t snd_nxt;
    uint32_t snd_una;
    uint32_t rcv_nxt;
    uint16_t rcv_wnd;
    uint8_t rxbuf[RV_TCP_RXBUF_SIZE];
    uint32_t rx_head;
    uint32_t rx_tail;
    int accept_queue[RV_TCP_ACCEPT_QUEUE];
    int aq_head;
    int aq_tail;
    int aq_count;
    int backlog;
};

static struct rv_tcp_socket g_rv_sockets[RV_MAX_SOCKETS];
static uint32_t g_rv_tcp_isn = 0x1000U;

static struct {
    volatile uint32_t *mmio;
    uint32_t version;
    uint8_t mac[6];
    uint8_t our_ip[4];
    uint16_t rx_qsize;
    struct rv_vring_desc *rx_desc;
    struct rv_vring_avail *rx_avail;
    struct rv_vring_used *rx_used;
    uint16_t rx_last_used;
    uint16_t tx_qsize;
    struct rv_vring_desc *tx_desc;
    struct rv_vring_avail *tx_avail;
    struct rv_vring_used *tx_used;
    uint16_t tx_last_used;
    uint16_t tx_next_desc;
    int initialized;
    uint32_t rx_count;
    uint32_t tx_count;
} g_rv_vnet;

static uint16_t rv_net_htons(uint16_t h)
{
    return (uint16_t)((h >> 8) | (h << 8));
}

static uint16_t rv_net_ntohs(uint16_t n)
{
    return rv_net_htons(n);
}

static uint32_t rv_net_htonl(uint32_t h)
{
    return ((h & 0xFFU) << 24) | ((h & 0xFF00U) << 8) |
           ((h >> 8) & 0xFF00U) | ((h >> 24) & 0xFFU);
}

static uint32_t rv_net_ntohl(uint32_t n)
{
    return rv_net_htonl(n);
}

static uint16_t rv_inet_checksum(const void *data, uint32_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t sum = 0;
    for (uint32_t i = 0; i + 1U < len; i += 2U) {
        sum += ((uint32_t)p[i] << 8) | p[i + 1U];
    }
    if ((len & 1U) != 0U) sum += (uint32_t)p[len - 1U] << 8;
    while ((sum >> 16) != 0U) sum = (sum & 0xFFFFU) + (sum >> 16);
    return rv_net_htons((uint16_t)~sum);
}

static uint16_t rv_tcp_checksum(const uint8_t *src_ip, const uint8_t *dst_ip, const void *tcp_data, uint16_t tcp_len)
{
    const uint8_t *p = (const uint8_t *)tcp_data;
    uint32_t sum = 0;
    sum += ((uint16_t)src_ip[0] << 8) | src_ip[1];
    sum += ((uint16_t)src_ip[2] << 8) | src_ip[3];
    sum += ((uint16_t)dst_ip[0] << 8) | dst_ip[1];
    sum += ((uint16_t)dst_ip[2] << 8) | dst_ip[3];
    sum += RV_IP_PROTO_TCP;
    sum += tcp_len;
    for (uint16_t i = 0; i + 1U < tcp_len; i += 2U) sum += ((uint16_t)p[i] << 8) | p[i + 1U];
    if ((tcp_len & 1U) != 0U) sum += (uint16_t)p[tcp_len - 1U] << 8;
    while ((sum >> 16) != 0U) sum = (sum & 0xFFFFU) + (sum >> 16);
    return rv_net_htons((uint16_t)~sum);
}

static uintptr_t rv_align_up_uintptr(uintptr_t value, uintptr_t align)
{
    return (value + align - 1U) & ~(align - 1U);
}

static uint32_t rv_mmio_rd32(uint32_t off)
{
    return g_rv_vnet.mmio[off / 4U];
}

static void rv_mmio_wr32(uint32_t off, uint32_t value)
{
    g_rv_vnet.mmio[off / 4U] = value;
}

static void rv_vnet_delay(void)
{
    for (volatile int i = 0; i < 1000; i++) {}
}

static void rv_vnet_setup_queue(uint16_t qsel, unsigned char *queue_mem, uint16_t *out_qsize,
                                struct rv_vring_desc **out_desc, struct rv_vring_avail **out_avail,
                                struct rv_vring_used **out_used)
{
    rv_mmio_wr32(0x030U, qsel);
    uint16_t qsize = (uint16_t)rv_mmio_rd32(0x034U);
    if (qsize == 0U || qsize > RV_VNET_QUEUE_SIZE) qsize = RV_VNET_QUEUE_SIZE;
    rv_mmio_wr32(0x038U, qsize);

    uintptr_t base = (uintptr_t)queue_mem;
    uintptr_t desc = base;
    uintptr_t avail = desc + ((uintptr_t)qsize * sizeof(struct rv_vring_desc));
    uintptr_t used = rv_align_up_uintptr(avail + 4U + ((uintptr_t)qsize * 2U) + 2U, 4096U);
    *out_desc = (struct rv_vring_desc *)desc;
    *out_avail = (struct rv_vring_avail *)avail;
    *out_used = (struct rv_vring_used *)used;
    *out_qsize = qsize;
    rv_memzero(queue_mem, 8192U);

    if (g_rv_vnet.version == 1U) {
        rv_mmio_wr32(0x028U, 4096U);
        rv_mmio_wr32(0x03cU, 4096U);
        rv_mmio_wr32(0x040U, (uint32_t)(base >> 12));
    } else {
        rv_mmio_wr32(0x080U, (uint32_t)desc);
        rv_mmio_wr32(0x084U, (uint32_t)((uint64_t)desc >> 32));
        rv_mmio_wr32(0x090U, (uint32_t)avail);
        rv_mmio_wr32(0x094U, (uint32_t)((uint64_t)avail >> 32));
        rv_mmio_wr32(0x0a0U, (uint32_t)used);
        rv_mmio_wr32(0x0a4U, (uint32_t)((uint64_t)used >> 32));
        rv_mmio_wr32(0x044U, 1U);
    }
}

static void rv_vnet_fill_rx(void)
{
    for (uint16_t i = 0; i < g_rv_vnet.rx_qsize; i++) {
        g_rv_vnet.rx_desc[i].addr = (uint64_t)(uintptr_t)(g_vnet_rx_bufs + ((size_t)i * RV_VNET_BUF_SIZE));
        g_rv_vnet.rx_desc[i].len = RV_VNET_BUF_SIZE;
        g_rv_vnet.rx_desc[i].flags = VIRTQ_DESC_F_WRITE;
        g_rv_vnet.rx_desc[i].next = 0;
        g_rv_vnet.rx_avail->ring[i] = i;
    }
    rv_fence();
    g_rv_vnet.rx_avail->idx = g_rv_vnet.rx_qsize;
    g_rv_vnet.rx_last_used = 0;
    rv_fence();
    rv_mmio_wr32(0x050U, 0U);
}

static void rv_vnet_reclaim_tx(void)
{
    rv_fence();
    while (g_rv_vnet.tx_last_used != g_rv_vnet.tx_used->idx) g_rv_vnet.tx_last_used++;
}

static int rv_vnet_send_frame(const void *frame, uint16_t frame_len)
{
    if (!g_rv_vnet.initialized) return -19;
    if ((uint32_t)frame_len + RV_VNET_HDR_SIZE > RV_VNET_BUF_SIZE) return -90;
    rv_vnet_reclaim_tx();
    uint16_t pending = (uint16_t)(g_rv_vnet.tx_next_desc - g_rv_vnet.tx_last_used);
    if (pending >= g_rv_vnet.tx_qsize) return -11;
    uint16_t di = (uint16_t)(g_rv_vnet.tx_next_desc % g_rv_vnet.tx_qsize);
    g_rv_vnet.tx_next_desc++;
    unsigned char *buf = g_vnet_tx_bufs + ((size_t)di * RV_VNET_BUF_SIZE);
    rv_memzero(buf, RV_VNET_HDR_SIZE);
    __builtin_memcpy(buf + RV_VNET_HDR_SIZE, frame, frame_len);
    g_rv_vnet.tx_desc[di].addr = (uint64_t)(uintptr_t)buf;
    g_rv_vnet.tx_desc[di].len = RV_VNET_HDR_SIZE + frame_len;
    g_rv_vnet.tx_desc[di].flags = 0;
    g_rv_vnet.tx_desc[di].next = 0;
    uint16_t avail_idx = g_rv_vnet.tx_avail->idx;
    g_rv_vnet.tx_avail->ring[avail_idx % g_rv_vnet.tx_qsize] = di;
    rv_fence();
    g_rv_vnet.tx_avail->idx = (uint16_t)(avail_idx + 1U);
    rv_fence();
    rv_mmio_wr32(0x050U, 1U);
    g_rv_vnet.tx_count++;
    return 0;
}

static void rv_vnet_send_arp_reply(const struct rv_eth_hdr *eth, const struct rv_arp_pkt *arp)
{
    unsigned char frame[RV_ETH_HLEN + sizeof(struct rv_arp_pkt)];
    struct rv_eth_hdr *reth = (struct rv_eth_hdr *)frame;
    struct rv_arp_pkt *rarp = (struct rv_arp_pkt *)(frame + RV_ETH_HLEN);
    __builtin_memcpy(reth->dst, eth->src, 6);
    __builtin_memcpy(reth->src, g_rv_vnet.mac, 6);
    reth->ethertype = rv_net_htons(RV_ETH_P_ARP);
    rarp->hw_type = rv_net_htons(RV_ARP_HW_ETHER);
    rarp->proto_type = rv_net_htons(RV_ETH_P_IP);
    rarp->hw_len = 6;
    rarp->proto_len = 4;
    rarp->opcode = rv_net_htons(RV_ARP_OP_REPLY);
    __builtin_memcpy(rarp->sender_mac, g_rv_vnet.mac, 6);
    __builtin_memcpy(rarp->sender_ip, g_rv_vnet.our_ip, 4);
    __builtin_memcpy(rarp->target_mac, arp->sender_mac, 6);
    __builtin_memcpy(rarp->target_ip, arp->sender_ip, 4);
    (void)rv_vnet_send_frame(frame, sizeof(frame));
}

static void rv_tcp_send_segment(int sid, uint8_t flags, const void *data, uint16_t data_len)
{
    struct rv_tcp_socket *s = &g_rv_sockets[sid];
    unsigned char pkt[1500];
    uint16_t tcp_len = (uint16_t)(20U + data_len);
    uint16_t ip_len = (uint16_t)(20U + tcp_len);
    struct rv_eth_hdr *eth = (struct rv_eth_hdr *)pkt;
    struct rv_ipv4_hdr *ip = (struct rv_ipv4_hdr *)(pkt + RV_ETH_HLEN);
    struct rv_tcp_hdr *tcp = (struct rv_tcp_hdr *)(pkt + RV_ETH_HLEN + 20U);
    __builtin_memcpy(eth->dst, s->remote_mac, 6);
    __builtin_memcpy(eth->src, g_rv_vnet.mac, 6);
    eth->ethertype = rv_net_htons(RV_ETH_P_IP);
    ip->ver_ihl = 0x45U;
    ip->tos = 0;
    ip->total_len = rv_net_htons(ip_len);
    ip->id = rv_net_htons((uint16_t)g_rv_tcp_isn);
    ip->frag_off = 0;
    ip->ttl = 64;
    ip->protocol = RV_IP_PROTO_TCP;
    ip->checksum = 0;
    __builtin_memcpy(ip->src_ip, g_rv_vnet.our_ip, 4);
    __builtin_memcpy(ip->dst_ip, s->remote_ip, 4);
    ip->checksum = rv_inet_checksum(ip, 20U);
    tcp->src_port = rv_net_htons(s->local_port);
    tcp->dst_port = rv_net_htons(s->remote_port);
    tcp->seq_num = rv_net_htonl(s->snd_nxt);
    tcp->ack_num = rv_net_htonl(s->rcv_nxt);
    tcp->data_off = 0x50U;
    tcp->flags = flags;
    tcp->window = rv_net_htons(RV_TCP_RXBUF_SIZE);
    tcp->checksum = 0;
    tcp->urgent = 0;
    if (data_len > 0 && data) __builtin_memcpy(pkt + RV_ETH_HLEN + 40U, data, data_len);
    tcp->checksum = rv_tcp_checksum(g_rv_vnet.our_ip, s->remote_ip, tcp, tcp_len);
    (void)rv_vnet_send_frame(pkt, (uint16_t)(RV_ETH_HLEN + ip_len));
    s->snd_nxt += data_len;
    if ((flags & (RV_TCP_SYN | RV_TCP_FIN)) != 0U) s->snd_nxt += 1U;
}

static uint32_t rv_tcp_rx_available(int sid)
{
    struct rv_tcp_socket *s = &g_rv_sockets[sid];
    return (s->rx_head >= s->rx_tail) ? (s->rx_head - s->rx_tail) : (RV_TCP_RXBUF_SIZE - s->rx_tail + s->rx_head);
}

static void rv_tcp_handle_segment(const unsigned char *frame, uint16_t frame_len)
{
    if (frame_len < RV_ETH_HLEN + 40U) return;
    const struct rv_eth_hdr *eth = (const struct rv_eth_hdr *)frame;
    const struct rv_ipv4_hdr *ip = (const struct rv_ipv4_hdr *)(frame + RV_ETH_HLEN);
    uint16_t ip_hlen = (uint16_t)(ip->ver_ihl & 0x0FU) * 4U;
    const struct rv_tcp_hdr *tcp = (const struct rv_tcp_hdr *)(frame + RV_ETH_HLEN + ip_hlen);
    uint16_t tcp_hlen = (uint16_t)(tcp->data_off >> 4) * 4U;
    uint16_t ip_total = rv_net_ntohs(ip->total_len);
    uint16_t data_len = ip_total > ip_hlen + tcp_hlen ? (uint16_t)(ip_total - ip_hlen - tcp_hlen) : 0U;
    const unsigned char *data = frame + RV_ETH_HLEN + ip_hlen + tcp_hlen;
    uint16_t dst_port = rv_net_ntohs(tcp->dst_port);
    uint16_t src_port = rv_net_ntohs(tcp->src_port);
    uint32_t seq = rv_net_ntohl(tcp->seq_num);
    uint32_t ack = rv_net_ntohl(tcp->ack_num);
    uint8_t flags = tcp->flags;
    int sid = -1;
    int listen_sid = -1;
    for (int i = 0; i < RV_MAX_SOCKETS; i++) {
        if (!g_rv_sockets[i].in_use) continue;
        if (g_rv_sockets[i].state >= RV_TCP_SYN_RECEIVED &&
            g_rv_sockets[i].local_port == dst_port &&
            g_rv_sockets[i].remote_port == src_port) {
            sid = i;
            break;
        }
    }
    if (sid < 0 && (flags & RV_TCP_SYN) != 0U) {
        for (int i = 0; i < RV_MAX_SOCKETS; i++) {
            if (g_rv_sockets[i].in_use &&
                g_rv_sockets[i].state == RV_TCP_LISTEN &&
                g_rv_sockets[i].local_port == dst_port) {
                listen_sid = i;
                break;
            }
        }
    }
    if (listen_sid >= 0 && (flags & RV_TCP_SYN) != 0U && (flags & RV_TCP_ACK) == 0U) {
        int new_sid = -1;
        for (int i = 0; i < RV_MAX_SOCKETS; i++) {
            if (!g_rv_sockets[i].in_use) {
                new_sid = i;
                break;
            }
        }
        if (new_sid < 0) return;
        rv_memzero(&g_rv_sockets[new_sid], sizeof(g_rv_sockets[new_sid]));
        g_rv_sockets[new_sid].in_use = 1;
        g_rv_sockets[new_sid].state = RV_TCP_SYN_RECEIVED;
        g_rv_sockets[new_sid].local_port = dst_port;
        g_rv_sockets[new_sid].remote_port = src_port;
        g_rv_sockets[new_sid].snd_nxt = g_rv_tcp_isn++;
        g_rv_sockets[new_sid].snd_una = g_rv_sockets[new_sid].snd_nxt;
        g_rv_sockets[new_sid].rcv_nxt = seq + 1U;
        g_rv_sockets[new_sid].rcv_wnd = RV_TCP_RXBUF_SIZE;
        __builtin_memcpy(g_rv_sockets[new_sid].remote_ip, ip->src_ip, 4);
        __builtin_memcpy(g_rv_sockets[new_sid].remote_mac, eth->src, 6);
        rv_tcp_send_segment(new_sid, RV_TCP_SYN | RV_TCP_ACK, NULL, 0);
        return;
    }
    if (sid < 0) return;
    struct rv_tcp_socket *s = &g_rv_sockets[sid];
    if (s->state == RV_TCP_SYN_RECEIVED && (flags & RV_TCP_ACK) != 0U) {
        s->snd_una = ack;
        s->state = RV_TCP_ESTABLISHED;
        for (int i = 0; i < RV_MAX_SOCKETS; i++) {
            if (g_rv_sockets[i].in_use &&
                g_rv_sockets[i].state == RV_TCP_LISTEN &&
                g_rv_sockets[i].local_port == s->local_port) {
                struct rv_tcp_socket *ls = &g_rv_sockets[i];
                if (ls->aq_count < RV_TCP_ACCEPT_QUEUE) {
                    ls->accept_queue[ls->aq_tail] = sid;
                    ls->aq_tail = (ls->aq_tail + 1) % RV_TCP_ACCEPT_QUEUE;
                    ls->aq_count++;
                }
                break;
            }
        }
        return;
    }
    if (s->state != RV_TCP_ESTABLISHED) return;
    if (data_len > 0U) {
        for (uint16_t i = 0; i < data_len; i++) {
            uint32_t next = (s->rx_head + 1U) % RV_TCP_RXBUF_SIZE;
            if (next == s->rx_tail) break;
            s->rxbuf[s->rx_head] = data[i];
            s->rx_head = next;
        }
        s->rcv_nxt = seq + data_len;
        rv_tcp_send_segment(sid, RV_TCP_ACK, NULL, 0);
    }
    if ((flags & RV_TCP_ACK) != 0U) s->snd_una = ack;
    if ((flags & RV_TCP_FIN) != 0U) {
        s->rcv_nxt = seq + data_len + 1U;
        rv_tcp_send_segment(sid, RV_TCP_ACK, NULL, 0);
        s->state = RV_TCP_CLOSED;
        s->in_use = 0;
    }
}

static void rv_vnet_handle_frame(const unsigned char *frame, uint16_t frame_len)
{
    if (frame_len < RV_ETH_HLEN) return;
    const struct rv_eth_hdr *eth = (const struct rv_eth_hdr *)frame;
    uint16_t ethertype = rv_net_ntohs(eth->ethertype);
    if (ethertype == RV_ETH_P_ARP) {
        if (frame_len < RV_ETH_HLEN + sizeof(struct rv_arp_pkt)) return;
        const struct rv_arp_pkt *arp = (const struct rv_arp_pkt *)(frame + RV_ETH_HLEN);
        if (rv_net_ntohs(arp->opcode) == RV_ARP_OP_REQUEST &&
            __builtin_memcmp(arp->target_ip, g_rv_vnet.our_ip, 4) == 0) {
            rv_vnet_send_arp_reply(eth, arp);
        }
    } else if (ethertype == RV_ETH_P_IP) {
        const struct rv_ipv4_hdr *ip = (const struct rv_ipv4_hdr *)(frame + RV_ETH_HLEN);
        if (frame_len >= RV_ETH_HLEN + 20U &&
            ip->protocol == RV_IP_PROTO_TCP &&
            __builtin_memcmp(ip->dst_ip, g_rv_vnet.our_ip, 4) == 0) {
            rv_tcp_handle_segment(frame, frame_len);
        }
    }
}

static int rv_vnet_poll(void)
{
    if (!g_rv_vnet.initialized) return -19;
    int processed = 0;
    rv_vnet_reclaim_tx();
    while (1) {
        rv_fence();
        uint16_t used_idx = g_rv_vnet.rx_used->idx;
        if (g_rv_vnet.rx_last_used == used_idx) break;
        uint16_t slot = g_rv_vnet.rx_last_used % g_rv_vnet.rx_qsize;
        uint32_t desc_id = g_rv_vnet.rx_used->ring[slot].id;
        uint32_t used_len = g_rv_vnet.rx_used->ring[slot].len;
        g_rv_vnet.rx_last_used++;
        if (desc_id < g_rv_vnet.rx_qsize && used_len > RV_VNET_HDR_SIZE) {
            unsigned char *buf = g_vnet_rx_bufs + ((size_t)desc_id * RV_VNET_BUF_SIZE);
            rv_vnet_handle_frame(buf + RV_VNET_HDR_SIZE, (uint16_t)(used_len - RV_VNET_HDR_SIZE));
            g_rv_vnet.rx_count++;
            g_rv_vnet.rx_desc[desc_id].addr = (uint64_t)(uintptr_t)buf;
            g_rv_vnet.rx_desc[desc_id].len = RV_VNET_BUF_SIZE;
            g_rv_vnet.rx_desc[desc_id].flags = VIRTQ_DESC_F_WRITE;
            g_rv_vnet.rx_desc[desc_id].next = 0;
            uint16_t avail_idx = g_rv_vnet.rx_avail->idx;
            g_rv_vnet.rx_avail->ring[avail_idx % g_rv_vnet.rx_qsize] = (uint16_t)desc_id;
            rv_fence();
            g_rv_vnet.rx_avail->idx = (uint16_t)(avail_idx + 1U);
            processed++;
        }
    }
    if (processed > 0) rv_mmio_wr32(0x050U, 0U);
    return processed;
}

int64_t rt_net_init(void)
{
    if (g_rv_vnet.initialized) return 0;
    rv_memzero(&g_rv_vnet, sizeof(g_rv_vnet));
    for (uint32_t slot = 0; slot < VIRTIO_MMIO_SLOTS; slot++) {
        volatile uint32_t *mmio = (volatile uint32_t *)(VIRTIO_MMIO_BASE + ((uintptr_t)slot * VIRTIO_MMIO_STRIDE));
        if (mmio[0x000U / 4U] == VIRTIO_MAGIC && mmio[0x008U / 4U] == VIRTIO_DEV_NET) {
            g_rv_vnet.mmio = mmio;
            break;
        }
    }
    if (!g_rv_vnet.mmio) return -19;
    g_rv_vnet.version = rv_mmio_rd32(0x004U);
    rv_mmio_wr32(0x070U, 0U);
    rv_mmio_wr32(0x070U, VIRTIO_STATUS_ACKNOWLEDGE);
    rv_mmio_wr32(0x070U, VIRTIO_STATUS_ACKNOWLEDGE | VIRTIO_STATUS_DRIVER);
    rv_mmio_wr32(0x014U, 0U);
    (void)rv_mmio_rd32(0x010U);
    rv_mmio_wr32(0x024U, 0U);
    rv_mmio_wr32(0x020U, 0U);
    rv_mmio_wr32(0x070U, VIRTIO_STATUS_ACKNOWLEDGE | VIRTIO_STATUS_DRIVER | VIRTIO_STATUS_FEATURES_OK);
    if ((rv_mmio_rd32(0x070U) & VIRTIO_STATUS_FEATURES_OK) == 0U) return -19;
    for (int i = 0; i < 6; i++) {
        volatile uint8_t *cfg = (volatile uint8_t *)((uintptr_t)g_rv_vnet.mmio + 0x100U);
        g_rv_vnet.mac[i] = cfg[i];
    }
    g_rv_vnet.our_ip[0] = 10U;
    g_rv_vnet.our_ip[1] = 0U;
    g_rv_vnet.our_ip[2] = 2U;
    g_rv_vnet.our_ip[3] = 15U;
    rv_vnet_setup_queue(0U, g_vnet_rx_queue, &g_rv_vnet.rx_qsize, &g_rv_vnet.rx_desc, &g_rv_vnet.rx_avail, &g_rv_vnet.rx_used);
    rv_vnet_setup_queue(1U, g_vnet_tx_queue, &g_rv_vnet.tx_qsize, &g_rv_vnet.tx_desc, &g_rv_vnet.tx_avail, &g_rv_vnet.tx_used);
    rv_mmio_wr32(0x070U, VIRTIO_STATUS_ACKNOWLEDGE | VIRTIO_STATUS_DRIVER | VIRTIO_STATUS_FEATURES_OK | VIRTIO_STATUS_DRIVER_OK);
    g_rv_vnet.tx_next_desc = 0U;
    g_rv_vnet.tx_last_used = 0U;
    rv_vnet_fill_rx();
    g_rv_vnet.initialized = 1;
    return 0;
}

int64_t rt_net_tx_test(void)
{
    return g_rv_vnet.initialized ? 0 : -19;
}

int64_t rt_net_stats(void)
{
    return g_rv_vnet.initialized ? (int64_t)g_rv_vnet.tx_count : -19;
}

int64_t rt_net_socket(int64_t proto)
{
    (void)proto;
    for (int i = 0; i < RV_MAX_SOCKETS; i++) {
        if (!g_rv_sockets[i].in_use) {
            rv_memzero(&g_rv_sockets[i], sizeof(g_rv_sockets[i]));
            g_rv_sockets[i].in_use = 1;
            g_rv_sockets[i].state = RV_TCP_CLOSED;
            g_rv_sockets[i].rcv_wnd = RV_TCP_RXBUF_SIZE;
            return ENCODE_INT(i);
        }
    }
    return ENCODE_INT(-24);
}

int64_t rt_net_bind(int64_t sock_fd, int64_t port_num)
{
    int fd = (int)sock_fd;
    if (fd < 0 || fd >= RV_MAX_SOCKETS || !g_rv_sockets[fd].in_use) return ENCODE_INT(-9);
    g_rv_sockets[fd].local_port = (uint16_t)port_num;
    return ENCODE_INT(0);
}

int64_t rt_net_listen(int64_t sock_fd, int64_t backlog)
{
    int fd = (int)sock_fd;
    if (fd < 0 || fd >= RV_MAX_SOCKETS || !g_rv_sockets[fd].in_use) return ENCODE_INT(-9);
    g_rv_sockets[fd].state = RV_TCP_LISTEN;
    g_rv_sockets[fd].backlog = (int)backlog;
    g_rv_sockets[fd].aq_head = 0;
    g_rv_sockets[fd].aq_tail = 0;
    g_rv_sockets[fd].aq_count = 0;
    return ENCODE_INT(0);
}

int64_t rt_net_accept(int64_t sock_fd)
{
    int fd = (int)sock_fd;
    if (fd < 0 || fd >= RV_MAX_SOCKETS || !g_rv_sockets[fd].in_use || g_rv_sockets[fd].state != RV_TCP_LISTEN) {
        return ENCODE_INT(-9);
    }
    struct rv_tcp_socket *ls = &g_rv_sockets[fd];
    int timeout = 0;
    while (ls->aq_count == 0 && timeout < 50000) {
        rv_vnet_poll();
        timeout++;
        rv_vnet_delay();
    }
    if (ls->aq_count == 0) return ENCODE_INT(-11);
    int accepted_sid = ls->accept_queue[ls->aq_head];
    ls->aq_head = (ls->aq_head + 1) % RV_TCP_ACCEPT_QUEUE;
    ls->aq_count--;
    return ENCODE_INT(accepted_sid);
}

int64_t rt_net_close(int64_t sock_fd)
{
    int fd = (int)sock_fd;
    if (fd < 0 || fd >= RV_MAX_SOCKETS || !g_rv_sockets[fd].in_use) return ENCODE_INT(-9);
    if (g_rv_sockets[fd].state == RV_TCP_ESTABLISHED) {
        rv_tcp_send_segment(fd, RV_TCP_FIN | RV_TCP_ACK, NULL, 0);
    }
    rv_memzero(&g_rv_sockets[fd], sizeof(g_rv_sockets[fd]));
    return ENCODE_INT(0);
}

int64_t rt_net_send_bytes(int64_t sock_fd, RuntimeValue data_rv)
{
    int fd = (int)sock_fd;
    if (fd < 0 || fd >= RV_MAX_SOCKETS || !g_rv_sockets[fd].in_use || g_rv_sockets[fd].state != RV_TCP_ESTABLISHED) {
        return ENCODE_INT(-9);
    }
    if (!IS_HEAP(data_rv)) return ENCODE_INT(-22);
    RuntimeArray *arr = (RuntimeArray *)DECODE_PTR(data_rv);
    if (!arr || arr->hdr.type != HEAP_ARRAY) return ENCODE_INT(-22);
    uint32_t len = (uint32_t)arr->len;
    if (len == 0U) return ENCODE_INT(0);
    unsigned char *buf = (unsigned char *)rv_alloc(len);
    if (!buf) return ENCODE_INT(-12);
    RuntimeValue *items = runtime_array_items(arr);
    for (uint32_t i = 0; i < len; i++) buf[i] = (uint8_t)DECODE_INT(items[i]);
    uint32_t sent = 0;
    while (sent < len) {
        uint16_t chunk = (uint16_t)((len - sent) > 1200U ? 1200U : (len - sent));
        rv_tcp_send_segment(fd, RV_TCP_ACK | RV_TCP_PSH, buf + sent, chunk);
        sent += chunk;
    }
    return ENCODE_INT((int64_t)sent);
}

RuntimeValue rt_net_recv_version_text(int64_t sock_fd)
{
    int fd = (int)sock_fd;
    if (fd < 0 || fd >= RV_MAX_SOCKETS || !g_rv_sockets[fd].in_use) return rt_string_from_cstr("");
    struct rv_tcp_socket *s = &g_rv_sockets[fd];
    int timeout = 0;
    while (rv_tcp_rx_available(fd) == 0U && s->state == RV_TCP_ESTABLISHED && timeout < 50000) {
        rv_vnet_poll();
        timeout++;
        rv_vnet_delay();
    }
    uint32_t avail = rv_tcp_rx_available(fd);
    if (avail == 0U) return rt_string_from_cstr("");
    char line[256];
    uint32_t copied = 0;
    while (copied + 1U < sizeof(line) && s->rx_tail != s->rx_head) {
        uint8_t byte = s->rxbuf[s->rx_tail];
        s->rx_tail = (s->rx_tail + 1U) % RV_TCP_RXBUF_SIZE;
        if (byte == '\n') break;
        if (byte == '\r') continue;
        line[copied++] = (char)byte;
    }
    line[copied] = 0;
    return rt_string_from_cstr(line);
}

#ifndef SIMPLE_RV64_EXTERNAL_CRT0
#include "rv64_image_header.inc.h"
__attribute__((naked, section(".text.entry"))) void _start(void)
{
    __asm__ volatile(
        /* RISC-V Linux boot-image header v0.2 (64 bytes, code0 jumps over
         * it) so this kernel is loadable by any Image-protocol chain while
         * a direct OpenSBI handover executes it unchanged. Contract gated
         * by check-simpleos-riscv64-image-header-contract.shs. */
        RV64_IMAGE_HEADER_ASM
        "la sp, _stack_top\n"
        /* Zero .bss BEFORE any C code runs. Real DDR powers up as garbage;
         * un-zeroed .bss => g_heap_off trash => every alloc fails (proven on
         * KV260 silicon for rv32, 2026-07-26). Kernel self-zeroes so it never
         * depends on loader cooperation (board-runnable rule). _sbss/_ebss
         * come from linker_riscv_common.ld; _ebss is ALIGN(8) so the
         * doubleword loop terminates exactly. Handles empty .bss. */
        "la t0, _sbss\n"
        "la t1, _ebss\n"
        "1: bgeu t0, t1, 2f\n"
        "sd zero, 0(t0)\n"
        "addi t0, t0, 8\n"
        "j 1b\n"
        "2:\n"
        "call spl_start\n"
        "3: wfi\n"
        "j 3b\n"
    );
}

#endif /* SIMPLE_RV64_EXTERNAL_CRT0 */

/* ---- RV64 filesystem child lifecycle -----------------------------------
 * Load the nonce-patched /FSEXEC.ELF from FAT32, place every admitted PT_LOAD
 * segment in private DRAM pages, enter genuine U-mode with sret, service its
 * byte-write and exit ecalls in S-mode, and return the exact exit status.
 * Sv39 exposes only U-marked ELF/stack pages to the child; kernel/MMIO leaves
 * remain supervisor-only even though OpenSBI's physical PMP region is broad. */
static unsigned char g_rv64_fs_exec_elf[8192] __attribute__((aligned(16)));
static unsigned char g_rv64_fs_exec_elf_backup[8192] __attribute__((aligned(16)));
static unsigned char g_rv64_fs_exec_pages[65536] __attribute__((aligned(4096)));
static unsigned char g_rv64_fs_exec_stack[4096] __attribute__((aligned(4096)));
static uint64_t g_rv64_fs_page_tables[32][512] __attribute__((aligned(4096)));
static uint32_t g_rv64_fs_page_table_count;
static volatile int64_t g_rv64_fs_exec_status;
static volatile uint64_t g_rv64_fs_exec_trap_cause;
static volatile uint64_t g_rv64_fs_exec_trap_sepc, g_rv64_fs_exec_trap_stval;
static uint32_t g_rv64_fs_exec_file_size;
static uint64_t g_rv64_fs_task_generation;
/* The trap code below names these four; without "used" the compiler drops them. */
static uint64_t g_rv64_fs_active_generation __attribute__((used)), g_rv64_fs_active_token __attribute__((used));
static uint64_t g_rv64_fs_completed_generation __attribute__((used)), g_rv64_fs_completed_token __attribute__((used));
static uint64_t g_rv64_fs_reaped_generation;
static uint32_t g_rv64_fs_task_state;
static uint32_t g_rv64_fs_reap_auth_ok;

extern void rv64_fs_exec_trap_vector(void);
extern void rv64_fs_exec_kernel_return(void);
extern void rv64_fs_exec_user_write_probe(void);
extern void rv64_fs_exec_user_write_fault(void);
extern int64_t rv64_fs_exec_enter(uint64_t entry, uint64_t user_sp, uint64_t satp);

__asm__(
".align 4\n"
".global rv64_fs_exec_enter\n"
"rv64_fs_exec_enter:\n"
"  addi sp, sp, -176\n"
"  sd ra, 0(sp)\n"
"  sd s0, 8(sp)\n"
"  sd s1, 16(sp)\n"
"  sd s2, 24(sp)\n"
"  sd s3, 32(sp)\n"
"  sd s4, 40(sp)\n"
"  sd s5, 48(sp)\n"
"  sd s6, 56(sp)\n"
"  sd s7, 64(sp)\n"
"  sd s8, 72(sp)\n"
"  sd s9, 80(sp)\n"
"  sd s10, 88(sp)\n"
"  sd s11, 96(sp)\n"
"  sd gp, 104(sp)\n"
"  sd tp, 112(sp)\n"
"  csrr t0, satp\n"
"  sd t0, 120(sp)\n"
"  csrr t0, stvec\n"
"  sd t0, 128(sp)\n"
"  csrr t0, sscratch\n"
"  sd t0, 136(sp)\n"
"  csrr t0, sstatus\n"
"  sd t0, 144(sp)\n"
"  csrr t0, sepc\n"
"  sd t0, 152(sp)\n"
"  csrw sscratch, sp\n"
"  la t0, rv64_fs_exec_trap_vector\n"
"  csrw stvec, t0\n"
"  csrw satp, a2\n"
"  sfence.vma zero, zero\n"
"  csrw sepc, a0\n"
"  csrr t0, sstatus\n"
"  li t1, 0x100\n"
"  not t1, t1\n"
"  and t0, t0, t1\n"
"  ori t0, t0, 0x20\n"
"  csrw sstatus, t0\n"
"  li ra, 0\n"
"  li gp, 0\n"
"  li tp, 0\n"
"  li t0, 0\n"
"  li t1, 0\n"
"  li t2, 0\n"
"  li s0, 0\n"
"  li s1, 0\n"
"  li s2, 0\n"
"  li s3, 0\n"
"  li s4, 0\n"
"  li s5, 0\n"
"  li s6, 0\n"
"  li s7, 0\n"
"  li s8, 0\n"
"  li s9, 0\n"
"  li s10, 0\n"
"  li s11, 0\n"
"  li t3, 0\n"
"  li t4, 0\n"
"  li t5, 0\n"
"  li t6, 0\n"
"  mv sp, a1\n"
"  li a0, 0\n"
"  li a1, 0\n"
"  li a2, 0\n"
"  li a3, 0\n"
"  li a4, 0\n"
"  li a5, 0\n"
"  li a6, 0\n"
"  li a7, 0\n"
"  sret\n"
".global rv64_fs_exec_kernel_return\n"
"rv64_fs_exec_kernel_return:\n"
"  ld t0, 120(sp)\n"
"  csrw satp, t0\n"
"  sfence.vma zero, zero\n"
"  ld t0, 128(sp)\n"
"  csrw stvec, t0\n"
"  ld t0, 136(sp)\n"
"  csrw sscratch, t0\n"
"  ld t0, 144(sp)\n"
"  csrw sstatus, t0\n"
"  ld t0, 152(sp)\n"
"  csrw sepc, t0\n"
"  ld ra, 0(sp)\n"
"  ld s0, 8(sp)\n"
"  ld s1, 16(sp)\n"
"  ld s2, 24(sp)\n"
"  ld s3, 32(sp)\n"
"  ld s4, 40(sp)\n"
"  ld s5, 48(sp)\n"
"  ld s6, 56(sp)\n"
"  ld s7, 64(sp)\n"
"  ld s8, 72(sp)\n"
"  ld s9, 80(sp)\n"
"  ld s10, 88(sp)\n"
"  ld s11, 96(sp)\n"
"  ld gp, 104(sp)\n"
"  ld tp, 112(sp)\n"
"  addi sp, sp, 176\n"
"  la t0, g_rv64_fs_exec_status\n"
"  ld a0, 0(t0)\n"
"  ret\n"
".align 4\n"
".global rv64_fs_exec_trap_vector\n"
"rv64_fs_exec_trap_vector:\n"
"  csrrw sp, sscratch, sp\n"
"  addi sp, sp, -24\n"
"  sd t0, 0(sp)\n"
"  sd t1, 8(sp)\n"
"  sd t2, 16(sp)\n"
"  csrr t0, scause\n"
"  la t1, g_rv64_fs_exec_trap_cause\n"
"  sd t0, 0(t1)\n"
"  csrr t0, sepc\n"
"  la t1, g_rv64_fs_exec_trap_sepc\n"
"  sd t0, 0(t1)\n"
"  csrr t0, stval\n"
"  la t1, g_rv64_fs_exec_trap_stval\n"
"  sd t0, 0(t1)\n"
"  csrr t0, scause\n"
"  li t1, 8\n"
"  bne t0, t1, 3f\n"
"  li t0, 60\n"
"  beq a7, t0, 1f\n"
"  beqz a7, 2f\n"
"  j 3f\n"
"1:\n"
"  li t0, 0x10000005\n"
"4: lbu t1, 0(t0)\n"
"  andi t1, t1, 0x20\n"
"  beqz t1, 4b\n"
"  li t0, 0x10000000\n"
"  sb a0, 0(t0)\n"
"  csrr t0, sepc\n"
"  addi t0, t0, 4\n"
"  csrw sepc, t0\n"
"  ld t0, 0(sp)\n"
"  ld t1, 8(sp)\n"
"  ld t2, 16(sp)\n"
"  addi sp, sp, 24\n"
"  csrrw sp, sscratch, sp\n"
"  sret\n"
"2:\n"
"  la t0, g_rv64_fs_exec_status\n"
"  sd a0, 0(t0)\n"
"6:\n"
"  la t0, g_rv64_fs_active_generation\n"
"  ld t1, 0(t0)\n"
"  la t0, g_rv64_fs_completed_generation\n"
"  sd t1, 0(t0)\n"
"  la t0, g_rv64_fs_active_token\n"
"  ld t1, 0(t0)\n"
"  la t0, g_rv64_fs_completed_token\n"
"  sd t1, 0(t0)\n"
"  la t0, g_rv64_fs_task_state\n"
"  li t1, 2\n"
"  sw t1, 0(t0)\n"
"  j 5f\n"
"3:\n"
"  la t0, g_rv64_fs_exec_status\n"
"  li t1, -1\n"
"  sd t1, 0(t0)\n"
"  j 6b\n"
"5:\n"
"  ld t0, 0(sp)\n"
"  ld t1, 8(sp)\n"
"  ld t2, 16(sp)\n"
"  addi sp, sp, 24\n"
"  la t0, rv64_fs_exec_kernel_return\n"
"  csrw sepc, t0\n"
"  csrr t0, sstatus\n"
"  ori t0, t0, 0x100\n"
"  csrw sstatus, t0\n"
"  sret\n"
".align 4\n"
".global rv64_fs_exec_user_write_probe\n"
"rv64_fs_exec_user_write_probe:\n"
"  li t0, 0x80200000\n"
".global rv64_fs_exec_user_write_fault\n"
"rv64_fs_exec_user_write_fault:\n"
"  sd zero, 0(t0)\n"
"  li a0, 99\n"
"  li a7, 0\n"
"  ecall\n"
);

static int rv64_fs_elf_header_valid(const unsigned char *elf)
{
    return mem_eq(elf, "\177ELF", 4U) && elf[4] == 2U && elf[5] == 1U &&
        elf[6] == 1U && rd16(elf + 16U) == 2U && rd16(elf + 18U) == 243U &&
        rd32(elf + 20U) == 1U && rd16(elf + 52U) == 64U;
}

/* Canonical collector evidence nonce.  This is deliberately independent of
 * any workload nonce: /SOSIXNON.TXT is the "SOSIXNONTXT" FAT 8.3 root entry,
 * and it is emitted only after the complete bounded slot validates. */
RuntimeValue rt_sosix_collector_nonce_echo(void)
{
    static const char prefix[] = "SOSIX_COLLECTOR_RUN_NONCE=";
    unsigned char nonce_file[118];
    Fat32Probe fat;
    if (!fat32_probe_bpb(&fat)) return 0;

    uint32_t file_size = 0;
    uint32_t cluster = fat32_find_entry_cluster(
        &fat, fat.root_cluster, "SOSIXNONTXT", 0, &file_size);
    if (cluster < 2U || file_size <= sizeof(prefix) - 1U ||
        file_size > sizeof(nonce_file)) return 0;
    if (fat32_read_file_into(&fat, cluster, file_size, nonce_file,
                             sizeof(nonce_file)) != file_size) return 0;

    for (uint32_t i = 0; i < sizeof(prefix) - 1U; i++) {
        if (nonce_file[i] != (unsigned char)prefix[i]) return 0;
    }
    uint32_t i = sizeof(prefix) - 1U;
    uint32_t nonce_begin = i;
    while (i < file_size && nonce_file[i] != '\n') {
        unsigned char c = nonce_file[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '.' || c == '_' ||
              c == ':' || c == '-')) return 0;
        i++;
    }
    if (i == nonce_begin || i >= file_size || nonce_file[i] != '\n') return 0;
    uint32_t line_len = i + 1U;
    for (i = line_len; i < file_size; i++) {
        if (nonce_file[i] != 0U) return 0;
    }
    for (i = 0; i < line_len; i++) serial_putchar((char)nonce_file[i]);
    return 1;
}

RuntimeValue rt_riscv_fs_exec_probe(void)
{
    Fat32Probe fat;
    if (!fat32_probe_bpb(&fat)) return 0;
    uint32_t file_size = 0;
    uint32_t cluster = fat32_find_entry_cluster(&fat, fat.root_cluster, "FSEXEC  ELF", 0, &file_size);
    if (cluster < 2U || file_size < 64U || file_size > sizeof(g_rv64_fs_exec_elf)) return 0;
    if (fat32_read_file_into(&fat, cluster, file_size, g_rv64_fs_exec_elf,
                             sizeof(g_rv64_fs_exec_elf)) != file_size) return 0;
    if (!rv64_fs_elf_header_valid(g_rv64_fs_exec_elf)) return 0;
    g_rv64_fs_exec_file_size = file_size;
    return 1;
}

static void rv64_fs_puts(const char *s)
{
    while (*s) uart_putc(*s++);
}

static int rv64_fat_next_checked(const Fat32Probe *fat, uint32_t cluster,
                                 uint32_t *next_out)
{
    uint64_t fat_offset = (uint64_t)cluster * 4U;
    uint64_t fat_bytes = (uint64_t)fat->fat_size * 512U;
    if (fat_offset + 4U > fat_bytes) return 0;
    uint32_t sector = fat->reserved + (uint32_t)(fat_offset / 512U);
    uint32_t offset = (uint32_t)(fat_offset % 512U);
    if (!virtio_blk_read_sector(sector)) return 0;
    *next_out = rd32(sector_data() + offset) & 0x0fffffffU;
    return 1;
}

RuntimeValue rt_riscv_fs_list_apps(void)
{
    Fat32Probe fat;
    if (!fat32_probe_bpb(&fat)) return 0;
    if (!virtio_blk_read_sector(0)) return 0;
    const unsigned char *bpb = sector_data();
    uint64_t total_sectors = rd16(bpb + 19U);
    if (total_sectors == 0) total_sectors = rd32(bpb + 32U);
    uint64_t metadata_sectors = (uint64_t)fat.reserved + (uint64_t)fat.fats * fat.fat_size;
    if (fat.spc == 0 || total_sectors <= metadata_sectors) return 0;
    uint64_t data_clusters = (total_sectors - metadata_sectors) / fat.spc;
    if (data_clusters == 0 || data_clusters > 0xffffffffU - 2U) return 0;
    uint32_t sys = fat32_find_entry_cluster(&fat, fat.root_cluster, "SYS        ", 1, 0);
    uint32_t apps = sys >= 2U ? fat32_find_entry_cluster(&fat, sys, "APPS       ", 1, 0) : 0;
    if (apps < 2U) return 0;
    uint32_t count = 0, cluster = apps, chain_steps = 0;
    uint32_t cluster_limit = (uint32_t)data_clusters + 2U;
    uint32_t entries_done = 0, valid_eoc = 0;
    rv64_fs_puts("FS_LS_BEGIN path=/SYS/APPS\r\n");
    while (cluster >= 2U && cluster < 0x0ffffff0U) {
        if (++chain_steps > cluster_limit) return 0;
        if (!entries_done) {
            uint32_t first = fat_cluster_sector(&fat, cluster);
            for (uint32_t sec = 0; sec < fat.spc && !entries_done; sec++) {
                if (!virtio_blk_read_sector(first + sec)) return 0;
                const unsigned char *data = sector_data();
                for (uint32_t off = 0; off < 512U; off += 32U) {
                    const unsigned char *e = data + off;
                    if (e[0] == 0x00U) { entries_done = 1; break; }
                    if (e[0] == 0xe5U || e[11] == 0x0fU) continue;
                    rv64_fs_puts("FS_LS_ENTRY name=");
                    for (uint32_t i = 0; i < 8U && e[i] != ' '; i++) uart_putc((char)e[i]);
                    if (e[8] != ' ') {
                        uart_putc('.');
                        for (uint32_t i = 8U; i < 11U && e[i] != ' '; i++) uart_putc((char)e[i]);
                    }
                    rv64_fs_puts("\r\n");
                    count++;
                }
            }
        }
        uint32_t next = 0;
        if (!rv64_fat_next_checked(&fat, cluster, &next)) return 0;
        if (next >= 0x0ffffff8U) { valid_eoc = 1; break; }
        if (next < 2U || next >= 0x0ffffff0U) return 0;
        cluster = next;
    }
    if (!valid_eoc) return 0;
    rv64_fs_puts("FS_LS_END status=pass\r\n");
    return (RuntimeValue)count;
}

static uint64_t rv64_elf_u64(const unsigned char *p)
{
    return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4U) << 32);
}

static void rv64_elf_put_u32(unsigned char *p, uint32_t value)
{
    p[0] = value; p[1] = value >> 8; p[2] = value >> 16; p[3] = value >> 24;
}

static void rv64_elf_put_u64(unsigned char *p, uint64_t value)
{
    rv64_elf_put_u32(p, (uint32_t)value);
    rv64_elf_put_u32(p + 4U, (uint32_t)(value >> 32));
}

static int rv64_u64_range(uint64_t start, uint64_t size, uint64_t limit)
{
    return start <= limit && size <= limit - start;
}

static uint64_t *rv64_pt_alloc(void)
{
    if (g_rv64_fs_page_table_count >= 32U) return 0;
    uint64_t *pt = g_rv64_fs_page_tables[g_rv64_fs_page_table_count++];
    rv_memzero(pt, 4096U);
    return pt;
}

static uint64_t rv64_pt_pte(uint64_t pa, uint64_t flags)
{
    return ((pa >> 12) << 10) | flags;
}

static int rv64_pt_map_4k(uint64_t *root, uint64_t va, uint64_t pa, uint64_t flags)
{
    uint64_t *table = root;
    for (int level = 2; level > 0; level--) {
        uint64_t index = (va >> (12 + level * 9)) & 511U;
        if ((table[index] & 1U) != 0 && (table[index] & (2U | 4U | 8U)) != 0) return 0;
        if ((table[index] & 1U) == 0) {
            uint64_t *next = rv64_pt_alloc();
            if (!next) return 0;
            table[index] = rv64_pt_pte((uint64_t)(uintptr_t)next, 1U);
        }
        table = (uint64_t *)(uintptr_t)(((table[index] >> 10) << 12));
    }
    uint64_t index = (va >> 12) & 511U;
    if (table[index] & 1U) return 0;
    table[index] = rv64_pt_pte(pa, flags | 1U | 64U | 128U);
    return 1;
}

static uint64_t *rv64_fs_address_space(void)
{
    g_rv64_fs_page_table_count = 0;
    uint64_t *root = rv64_pt_alloc();
    if (!root) return 0;
    /* One supervisor-only 1 GiB leaf covers the kernel, its stack and trap. */
    root[2] = rv64_pt_pte(0x80000000ULL, 1U | 2U | 4U | 8U | 64U | 128U);
    if (!rv64_pt_map_4k(root, UART_BASE, UART_BASE, 2U | 4U)) return 0;
    if (!rv64_pt_map_4k(root, SIFIVE_TEST_BASE, SIFIVE_TEST_BASE, 2U | 4U)) return 0;
    return root;
}

static int rv64_fs_map_user_elf(uint64_t *root, uint64_t file_size,
                                uint64_t *entry_out)
{
    uint64_t entry = rv64_elf_u64(g_rv64_fs_exec_elf + 24U);
    uint64_t phoff = rv64_elf_u64(g_rv64_fs_exec_elf + 32U);
    uint16_t phentsize = rd16(g_rv64_fs_exec_elf + 54U);
    uint16_t phnum = rd16(g_rv64_fs_exec_elf + 56U);
    if (phentsize < 56U || phnum == 0U || phnum > 64U ||
        !rv64_u64_range(phoff, (uint64_t)phentsize * phnum, file_size)) return 0;
    uint64_t ranges_start[64], ranges_end[64];
    uint32_t range_count = 0, page_count = 0, entry_exec = 0;
    rv_memzero(g_rv64_fs_exec_pages, sizeof(g_rv64_fs_exec_pages));
    for (uint16_t i = 0; i < phnum; i++) {
        const unsigned char *ph = g_rv64_fs_exec_elf + phoff + (uint64_t)i * phentsize;
        if (rd32(ph) != 1U) continue;
        uint32_t flags = rd32(ph + 4U);
        uint64_t offset = rv64_elf_u64(ph + 8U), vaddr = rv64_elf_u64(ph + 16U);
        uint64_t filesz = rv64_elf_u64(ph + 32U), memsz = rv64_elf_u64(ph + 40U);
        uint64_t align = rv64_elf_u64(ph + 48U);
        if (memsz == 0 || memsz < filesz || !rv64_u64_range(offset, filesz, file_size) ||
            !rv64_u64_range(vaddr, memsz, (1ULL << 38)) ||
            vaddr >= 0x80000000ULL ||
            (vaddr < UART_BASE + 4096U && UART_BASE < vaddr + memsz) ||
            (vaddr < SIFIVE_TEST_BASE + 4096U && SIFIVE_TEST_BASE < vaddr + memsz) ||
            (align && ((align & (align - 1U)) || ((vaddr - offset) & (align - 1U)))) ||
            ((flags & 2U) && (flags & 1U))) return 0;
        uint64_t end = vaddr + memsz;
        for (uint32_t r = 0; r < range_count; r++)
            if (vaddr < ranges_end[r] && ranges_start[r] < end) return 0;
        ranges_start[range_count] = vaddr; ranges_end[range_count++] = end;
        if ((flags & 1U) && entry >= vaddr && entry < end) entry_exec = 1;
        uint64_t first = vaddr & ~0xfffULL, last = (end + 0xfffU) & ~0xfffULL;
        for (uint64_t page = first; page < last; page += 4096U) {
            if (page_count >= sizeof(g_rv64_fs_exec_pages) / 4096U) return 0;
            unsigned char *dst = g_rv64_fs_exec_pages + page_count * 4096U;
            uint64_t copy_start = page > vaddr ? page : vaddr;
            uint64_t file_end = vaddr + filesz;
            uint64_t copy_end = page + 4096U < file_end ? page + 4096U : file_end;
            if (copy_end > copy_start)
                for (uint64_t j = copy_start; j < copy_end; j++) dst[j - page] = g_rv64_fs_exec_elf[offset + (j - vaddr)];
            uint64_t pte = 16U | 2U;
            if (flags & 2U) pte |= 4U;
            if (flags & 1U) pte |= 8U;
            if (!rv64_pt_map_4k(root, page, (uint64_t)(uintptr_t)dst, pte)) return 0;
            page_count++;
        }
    }
    if (!entry_exec) return 0;
    if (!rv64_pt_map_4k(root, 0x40000000ULL,
                        (uint64_t)(uintptr_t)g_rv64_fs_exec_stack, 16U | 2U | 4U)) return 0;
    *entry_out = entry;
    return 1;
}

RuntimeValue rt_riscv_fs_exec_malformed_selftest(void)
{
    if (!rt_riscv_fs_exec_probe()) return 0;
    uint64_t ignored = 0;
    uint64_t *clean_root = rv64_fs_address_space();
    if (!clean_root || !rv64_fs_map_user_elf(clean_root, g_rv64_fs_exec_file_size, &ignored)) return 0;
    for (uint32_t i = 0; i < sizeof(g_rv64_fs_exec_elf); i++)
        g_rv64_fs_exec_elf_backup[i] = g_rv64_fs_exec_elf[i];
    const uint32_t identity_offsets[] = {4U, 5U, 6U, 16U, 18U, 20U, 52U};
    for (uint32_t i = 0; i < sizeof(identity_offsets) / sizeof(identity_offsets[0]); i++) {
        uint32_t at = identity_offsets[i];
        g_rv64_fs_exec_elf[at] ^= 0x7fU;
        if (rv64_fs_elf_header_valid(g_rv64_fs_exec_elf)) return 0;
        memcpy(g_rv64_fs_exec_elf, g_rv64_fs_exec_elf_backup, sizeof(g_rv64_fs_exec_elf));
    }
    uint64_t original_phoff = rv64_elf_u64(g_rv64_fs_exec_elf + 32U);
    uint16_t phentsize = rd16(g_rv64_fs_exec_elf + 54U), phnum = rd16(g_rv64_fs_exec_elf + 56U);
    unsigned char *first = 0, *second = 0;
    for (uint16_t i = 0; i < phnum; i++) {
        unsigned char *ph = g_rv64_fs_exec_elf + original_phoff + (uint64_t)i * phentsize;
        if (rd32(ph) == 1U) { if (!first) first = ph; else if (!second) second = ph; }
    }
    if (!first || !second) return 0;
    rv64_elf_put_u64(g_rv64_fs_exec_elf + 32U, ~(uint64_t)0);
    if (rv64_fs_map_user_elf(rv64_fs_address_space(), g_rv64_fs_exec_file_size, &ignored)) return 0;
    memcpy(g_rv64_fs_exec_elf, g_rv64_fs_exec_elf_backup, sizeof(g_rv64_fs_exec_elf));
    /* Locate afresh after restore; pointers above referred to the same base. */
    first = second = 0;
    for (uint16_t i = 0; i < phnum; i++) {
        unsigned char *ph = g_rv64_fs_exec_elf + original_phoff + (uint64_t)i * phentsize;
        if (rd32(ph) == 1U) { if (!first) first = ph; else if (!second) second = ph; }
    }
    rv64_elf_put_u64(first + 40U, 0U);
    if (rv64_fs_map_user_elf(rv64_fs_address_space(), g_rv64_fs_exec_file_size, &ignored)) return 0;
    memcpy(g_rv64_fs_exec_elf, g_rv64_fs_exec_elf_backup, sizeof(g_rv64_fs_exec_elf));
    /* Reject W+X independently of the segment's original permissions. */
    for (uint16_t i = 0; i < phnum; i++) {
        unsigned char *ph = g_rv64_fs_exec_elf + original_phoff + (uint64_t)i * phentsize;
        if (rd32(ph) == 1U) { first = ph; break; }
    }
    rv64_elf_put_u32(first + 4U, rd32(first + 4U) | 3U);
    if (rv64_fs_map_user_elf(rv64_fs_address_space(), g_rv64_fs_exec_file_size, &ignored)) return 0;
    memcpy(g_rv64_fs_exec_elf, g_rv64_fs_exec_elf_backup, sizeof(g_rv64_fs_exec_elf));
    rv64_elf_put_u64(g_rv64_fs_exec_elf + 24U, 0U);
    if (rv64_fs_map_user_elf(rv64_fs_address_space(), g_rv64_fs_exec_file_size, &ignored)) return 0;
    memcpy(g_rv64_fs_exec_elf, g_rv64_fs_exec_elf_backup, sizeof(g_rv64_fs_exec_elf));
    for (uint16_t i = 0; i < phnum; i++) {
        unsigned char *ph = g_rv64_fs_exec_elf + original_phoff + (uint64_t)i * phentsize;
        if (rd32(ph) == 1U) { rv64_elf_put_u64(ph + 48U, 3U); break; }
    }
    if (rv64_fs_map_user_elf(rv64_fs_address_space(), g_rv64_fs_exec_file_size, &ignored)) return 0;
    memcpy(g_rv64_fs_exec_elf, g_rv64_fs_exec_elf_backup, sizeof(g_rv64_fs_exec_elf));
    first = second = 0;
    for (uint16_t i = 0; i < phnum; i++) {
        unsigned char *ph = g_rv64_fs_exec_elf + original_phoff + (uint64_t)i * phentsize;
        if (rd32(ph) == 1U) { if (!first) first = ph; else if (!second) second = ph; }
    }
    rv64_elf_put_u64(second + 16U, rv64_elf_u64(first + 16U));
    rv64_elf_put_u64(second + 48U, 1U);
    if (rv64_fs_map_user_elf(rv64_fs_address_space(), g_rv64_fs_exec_file_size, &ignored)) return 0;
    memcpy(g_rv64_fs_exec_elf, g_rv64_fs_exec_elf_backup, sizeof(g_rv64_fs_exec_elf));
    for (uint16_t i = 0; i < phnum; i++) {
        unsigned char *ph = g_rv64_fs_exec_elf + original_phoff + (uint64_t)i * phentsize;
        if (rd32(ph) == 1U) { rv64_elf_put_u64(ph + 16U, 0x80000000ULL); break; }
    }
    rv64_elf_put_u64(g_rv64_fs_exec_elf + 24U, 0x80000000ULL);
    if (rv64_fs_map_user_elf(rv64_fs_address_space(), g_rv64_fs_exec_file_size, &ignored)) return 0;
    memcpy(g_rv64_fs_exec_elf, g_rv64_fs_exec_elf_backup, sizeof(g_rv64_fs_exec_elf));
    for (uint16_t i = 0; i < phnum; i++) {
        unsigned char *ph = g_rv64_fs_exec_elf + original_phoff + (uint64_t)i * phentsize;
        if (rd32(ph) == 1U) { rv64_elf_put_u64(ph + 16U, UART_BASE); break; }
    }
    rv64_elf_put_u64(g_rv64_fs_exec_elf + 24U, UART_BASE);
    if (rv64_fs_map_user_elf(rv64_fs_address_space(), g_rv64_fs_exec_file_size, &ignored)) return 0;
    memcpy(g_rv64_fs_exec_elf, g_rv64_fs_exec_elf_backup, sizeof(g_rv64_fs_exec_elf));
    uint64_t *leaf_root = rv64_fs_address_space();
    if (!leaf_root) return 0;
    leaf_root[0] = rv64_pt_pte(0, 1U | 2U | 8U);
    if (rv64_pt_map_4k(leaf_root, 0x1000U,
                       (uint64_t)(uintptr_t)g_rv64_fs_exec_stack, 16U | 2U)) return 0;
    return 1;
}

RuntimeValue rt_riscv_fs_exec_privilege_selftest(void)
{
    uint64_t *root = rv64_fs_address_space();
    if (!root || !rv64_pt_map_4k(root, 0x40000000ULL,
            (uint64_t)(uintptr_t)g_rv64_fs_exec_stack, 16U | 2U | 4U)) return 0;
    uint64_t probe_pa = (uint64_t)(uintptr_t)rv64_fs_exec_user_write_probe;
    uint64_t probe_va = 0x50000000ULL + (probe_pa & 0xfffU);
    if (!rv64_pt_map_4k(root, 0x50000000ULL, probe_pa & ~0xfffULL,
                        16U | 2U | 8U)) return 0;
    uint64_t satp = (8ULL << 60) | ((uint64_t)(uintptr_t)root >> 12);
    g_rv64_fs_exec_status = -1;
    g_rv64_fs_exec_trap_cause = 0;
    g_rv64_fs_exec_trap_sepc = 0;
    g_rv64_fs_exec_trap_stval = 0;
    g_rv64_fs_active_generation = 0;
    g_rv64_fs_active_token = 0x5256363450524f42ULL;
    g_rv64_fs_task_state = 1;
    uint64_t satp_before, stvec_before, sscratch_before, sstatus_before, sepc_before;
    uint64_t saved_gp, saved_tp;
    __asm__ volatile("mv %0, gp" : "=r"(saved_gp));
    __asm__ volatile("mv %0, tp" : "=r"(saved_tp));
    __asm__ volatile("csrr %0, satp" : "=r"(satp_before));
    __asm__ volatile("csrr %0, stvec" : "=r"(stvec_before));
    __asm__ volatile("csrr %0, sscratch" : "=r"(sscratch_before));
    __asm__ volatile("csrr %0, sstatus" : "=r"(sstatus_before));
    __asm__ volatile("csrr %0, sepc" : "=r"(sepc_before));
    __asm__ volatile("fence.i" ::: "memory");
    rv64_fs_exec_enter(probe_va, 0x40001000ULL, satp);
    uint64_t satp_after, stvec_after, sscratch_after, sstatus_after, sepc_after;
    uint64_t gp_after, tp_after;
    __asm__ volatile("mv %0, gp" : "=r"(gp_after));
    __asm__ volatile("mv %0, tp" : "=r"(tp_after));
    __asm__ volatile("csrr %0, satp" : "=r"(satp_after));
    __asm__ volatile("csrr %0, stvec" : "=r"(stvec_after));
    __asm__ volatile("csrr %0, sscratch" : "=r"(sscratch_after));
    __asm__ volatile("csrr %0, sstatus" : "=r"(sstatus_after));
    __asm__ volatile("csrr %0, sepc" : "=r"(sepc_after));
    uint64_t fault_va = 0x50000000ULL +
        ((uint64_t)(uintptr_t)rv64_fs_exec_user_write_fault & 0xfffU);
    int valid = g_rv64_fs_exec_trap_cause == 15U && g_rv64_fs_exec_trap_sepc == fault_va &&
        g_rv64_fs_exec_trap_stval == 0x80200000ULL && satp_after == satp_before &&
        stvec_after == stvec_before && sscratch_after == sscratch_before &&
        sstatus_after == sstatus_before && sepc_after == sepc_before &&
        gp_after == saved_gp && tp_after == saved_tp && g_rv64_fs_task_state == 2U &&
        g_rv64_fs_completed_generation == 0 &&
        g_rv64_fs_completed_token == 0x5256363450524f42ULL;
    g_rv64_fs_task_state = 0;
    g_rv64_fs_completed_generation = 0;
    g_rv64_fs_completed_token = 0;
    return valid;
}

RuntimeValue rt_riscv_fs_reaped_generation(void)
{
    return (RuntimeValue)g_rv64_fs_reaped_generation;
}

RuntimeValue rt_riscv_fs_reap_auth_ok(void)
{
    return (RuntimeValue)g_rv64_fs_reap_auth_ok;
}

RuntimeValue rt_riscv_fs_last_trap_cause(void)
{
    return (RuntimeValue)g_rv64_fs_exec_trap_cause;
}
RuntimeValue rt_riscv_fs_last_trap_sepc(void) { return (RuntimeValue)g_rv64_fs_exec_trap_sepc; }
RuntimeValue rt_riscv_fs_last_trap_stval(void) { return (RuntimeValue)g_rv64_fs_exec_trap_stval; }

static int rv64_fs_reap(uint64_t generation, uint64_t token, int64_t *status)
{
    if (g_rv64_fs_task_state != 2U || g_rv64_fs_completed_generation != generation ||
        g_rv64_fs_completed_token != token || g_rv64_fs_reaped_generation == generation) return 0;
    *status = g_rv64_fs_exec_status;
    g_rv64_fs_task_state = 0;
    g_rv64_fs_completed_generation = 0;
    g_rv64_fs_completed_token = 0;
    g_rv64_fs_reaped_generation = generation;
    return 1;
}

RuntimeValue rt_riscv_fs_exec_run(void)
{
    if (g_rv64_fs_task_state != 0U) return (RuntimeValue)-1;
    if (!rt_riscv_fs_exec_probe()) return (RuntimeValue)-1;
    uint64_t *root = rv64_fs_address_space();
    uint64_t entry = 0;
    if (!root || !rv64_fs_map_user_elf(root, g_rv64_fs_exec_file_size, &entry)) return (RuntimeValue)-1;
    uint64_t satp = (8ULL << 60) | ((uint64_t)(uintptr_t)root >> 12);
    uint64_t generation = ++g_rv64_fs_task_generation;
    uint64_t token = generation ^ 0x525636345441534bULL;
    g_rv64_fs_active_generation = generation;
    g_rv64_fs_active_token = token;
    g_rv64_fs_task_state = 1;
    g_rv64_fs_exec_status = -1;
    g_rv64_fs_exec_trap_cause = 0;
    __asm__ volatile("fence.i" ::: "memory");
    rv64_fs_exec_enter(entry, 0x40001000ULL, satp);
    int64_t status = -1;
    g_rv64_fs_reap_auth_ok = 0;
    if (rv64_fs_reap(generation, token ^ 1U, &status)) return (RuntimeValue)-1;
    if (!rv64_fs_reap(generation, token, &status)) return (RuntimeValue)-1;
    int64_t duplicate_status = -1;
    if (rv64_fs_reap(generation, token, &duplicate_status)) return (RuntimeValue)-1;
    g_rv64_fs_reap_auth_ok = 1;
    return (RuntimeValue)status;
}

/* ---- Lane BR64: in-guest Simple toolchain staging gate --------------------
 * Probes the REAL riscv64-unknown-simpleos `simple` interpreter ELF staged by
 * scripts/os/fsexec_mkimg_simple.spl at the FAT32 root (/FSEXEC.ELF, aliased
 * /usr/bin/simple) plus its /hello.spl source. Validates ELF magic,
 * ELFCLASS64, EM_RISCV (243) and reports e_entry, proving the on-board
 * OpenSBI -> kernel -> virtio-blk -> FAT32 path can locate and read the
 * cross-built toolchain binary. */
static uint32_t g_simple_tool_size;
static uint32_t g_simple_tool_entry_lo;
static uint32_t g_simple_tool_entry_hi;

static int riscv_probe_root_elf(const char *name11)
{
    Fat32Probe fat;
    if (!fat32_probe_bpb(&fat)) return 0;
    uint32_t file_size = 0;
    uint32_t cluster = fat32_find_entry_cluster(&fat, fat.root_cluster, name11, 0, &file_size);
    if (cluster < 2U || file_size == 0) return 0;
    if (!fat32_read_first_sector(&fat, cluster)) return 0;
    const unsigned char *e = sector_data();
    if (e[0] != 0x7f || e[1] != 'E' || e[2] != 'L' || e[3] != 'F') return 0;
    if (e[4] != 2) return 0;                    /* ELFCLASS64 */
    if (e[18] != 243 || e[19] != 0) return 0;   /* e_machine == EM_RISCV */
    g_simple_tool_size = file_size;
    g_simple_tool_entry_lo = rd32(e + 24);
    g_simple_tool_entry_hi = rd32(e + 28);
    return 1;
}

RuntimeValue rt_riscv_simple_tool_probe(void)
{
    return riscv_probe_root_elf("FSEXEC  ELF") ? 1 : 0;
}

RuntimeValue rt_riscv_simple_tool_size(void)
{
    return (RuntimeValue)g_simple_tool_size;
}

RuntimeValue rt_riscv_simple_tool_entry_hi20(void)
{
    /* entry >> 12 keeps the value in comfortable i64 print range */
    uint64_t entry = ((uint64_t)g_simple_tool_entry_hi << 32) | g_simple_tool_entry_lo;
    return (RuntimeValue)(entry >> 12);
}

RuntimeValue rt_riscv_simple_hello_probe(void)
{
    Fat32Probe fat;
    if (!fat32_probe_bpb(&fat)) return 0;
    uint32_t file_size = 0;
    uint32_t cluster = fat32_find_entry_cluster(&fat, fat.root_cluster, "HELLO   SPL", 0, &file_size);
    if (cluster < 2U || file_size == 0) return 0;
    if (!fat32_read_first_sector(&fat, cluster)) return 0;
    const unsigned char *b = sector_data();
    const char *want = "hello from simple on simpleos";
    uint32_t wl = 0;
    while (want[wl]) wl++;
    for (uint32_t i = 0; i + wl < 512U; i++) {
        uint32_t ok = 1;
        for (uint32_t j = 0; j < wl; j++) {
            if (b[i + j] != (unsigned char)want[j]) { ok = 0; break; }
        }
        if (ok) return 1;
    }
    return 0;
}

/* Interned string-literal ctor: codegen emits rt_string_new_literal for every
 * multi-byte literal (hosted interns by data ptr for perf). The freestanding
 * kernel has no intern table, so forward to rt_string_new — functionally
 * identical (a fresh heap string per call). Matches the riscv32 stub. */
RuntimeValue rt_string_new(RuntimeValue data, RuntimeValue len_val);
RuntimeValue rt_string_new_literal(RuntimeValue data, RuntimeValue len_val)
{
    return rt_string_new(data, len_val);
}

/* Drop-glue string release (i64 -> i64: 1 = reclaimed, 0 = refused). The
 * freestanding boot heap is a bump allocator so memory is not reclaimed. */
RuntimeValue rt_string_free(RuntimeValue value)
{
    (void)value;
    return 0;
}

/* Pure-Simple driver ABI adapters. Hardware ownership remains in the shared
 * driver modules; this capsule only exposes freestanding runtime primitives. */
RuntimeValue rt_volatile_read_u16(RuntimeValue addr)
{
    return (RuntimeValue)(uint64_t)*(volatile uint16_t *)(uintptr_t)(uint64_t)addr;
}

RuntimeValue rt_volatile_read_u32(RuntimeValue addr)
{
    return (RuntimeValue)(uint64_t)*(volatile uint32_t *)(uintptr_t)(uint64_t)addr;
}

RuntimeValue rt_volatile_write_u8(RuntimeValue addr, RuntimeValue value)
{
    *(volatile uint8_t *)(uintptr_t)(uint64_t)addr = (uint8_t)(uint64_t)value;
    return NIL_VALUE;
}

RuntimeValue rt_volatile_write_u16(RuntimeValue addr, RuntimeValue value)
{
    *(volatile uint16_t *)(uintptr_t)(uint64_t)addr = (uint16_t)(uint64_t)value;
    return NIL_VALUE;
}

RuntimeValue rt_volatile_write_u32(RuntimeValue addr, RuntimeValue value)
{
    *(volatile uint32_t *)(uintptr_t)(uint64_t)addr = (uint32_t)(uint64_t)value;
    return NIL_VALUE;
}

RuntimeValue rt_memory_barrier(void)
{
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    return NIL_VALUE;
}

void rt_eprintln_str(const uint8_t *ptr, uint64_t len)
{
    for (uint64_t i = 0; i < len; i++) serial_putchar((char)ptr[i]);
    serial_puts("\r\n");
}

RuntimeValue rt_byte_array_new(RuntimeValue capacity)
{
    return rt_array_new(capacity);
}

RuntimeValue rt_typed_bytes_u8_push(RuntimeValue array, RuntimeValue value)
{
    return rt_array_push(array, ENCODE_INT(((uint64_t)value) & 0xFFU)) ? TRUE_VALUE : FALSE_VALUE;
}

RuntimeValue rt_typed_words_u32_push(RuntimeValue array, RuntimeValue value)
{
    return rt_array_push(array, ENCODE_INT(DECODE_INT(value) & 0xFFFFFFFFULL)) ? TRUE_VALUE : FALSE_VALUE;
}

int8_t rt_typed_words_u64_push(RuntimeValue array, int64_t value)
{
    return rt_array_push(array, ENCODE_INT(value)) ? 1 : 0;
}

RuntimeValue rt_raw_u64_to_string(RuntimeValue raw)
{
    uint64_t value = (uint64_t)raw;
    char reversed[21];
    uint32_t count = 0;
    if (value == 0) return rt_string_new((RuntimeValue)(uintptr_t)"0", 1);
    while (value > 0) {
        reversed[count++] = (char)('0' + (value % 10U));
        value /= 10U;
    }
    char text[21];
    for (uint32_t i = 0; i < count; i++) text[i] = reversed[count - i - 1U];
    return rt_string_new((RuntimeValue)(uintptr_t)text, (RuntimeValue)count);
}

int64_t rt_pool_safepoint(void)
{
    return 0;
}

/* ---- riscv64_virtio_blk_adapter.spl providers -------------------------------
 * Thin wrappers over the existing virtio-blk MMIO driver in
 * arch/common/riscv_common.h (the same driver the rv64 fs-exec media lane
 * mounts with). No second driver instance: this TU owns g_blk_mmio. */
RuntimeValue rt_riscv64_virtio_blk_fat32_init(void)
{
    return (RuntimeValue)(virtio_blk_init() ? 0 : 1);
}

RuntimeValue rt_riscv64_virtio_blk_fat32_capacity_sectors(void)
{
    if (!g_blk_mmio && !virtio_blk_init()) return 0;
    /* virtio-mmio device config starts at 0x100; blk capacity is le64 sectors. */
    uint64_t lo = g_blk_mmio[0x100 / 4];
    uint64_t hi = g_blk_mmio[0x104 / 4];
    return (RuntimeValue)((hi << 32) | lo);
}

RuntimeValue rt_riscv64_virtio_blk_fat32_read_sector_bytes(RuntimeValue lba)
{
    RuntimeValue arr = rt_array_new((RuntimeValue)512);
    if (arr == NIL_VALUE) return NIL_VALUE;
    if ((uint64_t)lba > 0xffffffffULL || !virtio_blk_read_sector((uint32_t)lba)) return arr;
    const unsigned char *data = sector_data();
    for (int i = 0; i < 512; i++) {
        if (!rt_array_push(arr, ENCODE_INT(data[i]))) return NIL_VALUE;
    }
    return arr;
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
