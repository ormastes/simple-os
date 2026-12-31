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

#define BUMP_TEXT_VALUE   RuntimeValue
#define BUMP_TEXT         RuntimeString
#define BUMP_TEXT_TYPE(t) ((t)->hdr.type)
#define BUMP_TEXT_BASE    RV_HEAP_BASE
#define BUMP_TEXT_TOP     g_heap_off
#define BUMP_TEXT_BOTTOM  0
#define BUMP_TEXT_ALIGN   16UL
#include "../../common/baremetal_bump_text_release.h"

/* Width-independent helpers shared with riscv32 (rv_memzero, rv_fence, le/rd
 * helpers, virtio-blk driver, FAT32 driver, SMF/ELF loaders, serial_println,
 * rt_qemu_exit_success, rt_native_eq/neq, rt_riscv_nvfs_probe). */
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
/* serial_puts is defined below and writes the UART directly. It takes a
 * C string in every build and allocates nothing, so it can report that an
 * allocation just failed. */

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

#include "rv64_stubs_serial_string.inc.c"

/* Strong definition so linking with weak rt_riscv_uart_put in
 * rv64_display_backend.c keeps rt_riscv_uart_put strongly bound (T).
 * Mirrors rv64_display_backend.c and freestanding_runtime.c
 * (ormastes/simple#22475 commit d2f88069ac44). */
void rt_riscv_uart_put(uint64_t byte)
{
    if (rv64_console_putc) {
        rv64_console_putc((char)byte);
        return;
    }
    *(volatile uint8_t *)UART_BASE = (uint8_t)byte;
}

#include "../../common/boot/text_codepoint_runtime.h"

#include "rv64_stubs_string_array_core.inc.c"
/* Every element is an 8 byte slot, also of a [u8]: the span functions rely on it. */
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

/* A new array of the used elements, nil for anything but an array. Self-hosted compilers
 * from 2026-12-27 on copy a [u8] with this. */
RuntimeValue rt_array_clone(RuntimeValue arr)
{
    if (!IS_HEAP(arr)) return NIL_VALUE;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!a || a->hdr.type != HEAP_ARRAY) return NIL_VALUE;
    RuntimeValue out = rt_array_new(ENCODE_INT((int64_t)a->len));
    if (out == NIL_VALUE) return NIL_VALUE;
    RuntimeArray *copy = (RuntimeArray *)DECODE_PTR(out);
    RuntimeValue *from = runtime_array_items(a);
    for (uint64_t i = 0; i < a->len; i++) copy->items[i] = from[i];
    copy->len = a->len;
    return out;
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

#include "rv64_stubs_mmio_enum_value.inc.c"

/* The LLVM C ABI passes a borrowed pointer for an extern text argument.
 * rt_string_new allocates one trailing NUL and the bump heap is stable.
 * A literal is a C string already and is returned as it is, as on arm64 and
 * in the hosted runtime; NULL for a word that is no text. */
const char *rt_interp_cstr(RuntimeValue value)
{
    return rv64_text_view(value).data;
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

#include "rv64_stubs_text_helpers.inc.c"
RuntimeValue rt_string_replace_all(RuntimeValue str, RuntimeValue old_val, RuntimeValue new_val)
{
    if (!IS_HEAP(str) || !IS_HEAP(old_val) || !IS_HEAP(new_val)) return NIL_VALUE;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
    RuntimeString *o = (RuntimeString *)DECODE_PTR(old_val);
    RuntimeString *n = (RuntimeString *)DECODE_PTR(new_val);
    if (!s || !o || !n || s->hdr.type != HEAP_STRING || o->hdr.type != HEAP_STRING || n->hdr.type != HEAP_STRING) {
        return NIL_VALUE;
    }
    if (o->len == 0 || o->len > s->len) return text_shared(str);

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
    if (count == 0) return text_shared(str);

    uint64_t out_len_wide =
        (uint64_t)s->len - (uint64_t)count * o->len + (uint64_t)count * n->len;
    if (out_len_wide > (uint64_t)UINT32_MAX - sizeof(RuntimeString) - 1U) return text_shared(str);
    uint32_t out_len = (uint32_t)out_len_wide;
    RuntimeString *out = (RuntimeString *)rv_alloc(sizeof(RuntimeString) + out_len + 1U);
    if (!out) return text_shared(str);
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

#include "rv64_stubs_text_case_harden.inc.c"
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

#include "rv64_stubs_vnet_proto.inc.c"
#include "rv64_stubs_net_api.inc.c"
#include "rv64_stubs_fs_exec.inc.c"
#include "rv64_stubs_fs_exec_tests.inc.c"
/* --- network stack runtime symbols (object/bool/enum/virtq/dma) ----------- */

/* 1: no scope will free the object, so compiled code gives it to rt_free. True because the
 * rt_transient_array_scope_* functions of this kernel own nothing; whoever gives them real
 * scopes changes these two as well. */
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

/* A float in an `any`: its bits with the tag in the lowest three. */
RuntimeValue rt_value_float(double value)
{
    uint64_t bits;
    __builtin_memcpy(&bits, &value, sizeof bits);
    return (RuntimeValue)((bits & ~(uint64_t)TAG_MASK) | TAG_FLOAT);
}

/* The heap takes nothing back. */
void rt_array_free(RuntimeValue array) { (void)array; }

#include "../../common/boot/baremetal_value_calls.h"
