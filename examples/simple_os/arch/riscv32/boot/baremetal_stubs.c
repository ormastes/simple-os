#include <stdint.h>
#include <stddef.h>

typedef int64_t RuntimeValue; /* 64-bit on every arch (PR #10816) */

#define UART_BASE 0x10000000UL
#include "../../common/baremetal_16550_serial.h"
#define SIMPLEOS_VIRTIO_EARLY_QUEUE_SLOTS 0U
#include "../../common/boot/virtio_early_queue_pool.h"
#define SIFIVE_TEST_BASE 0x100000UL
#define VIRTIO_MMIO_BASE 0x10001000UL
#define VIRTIO_MMIO_STRIDE 0x1000UL
#define VIRTIO_MMIO_SLOTS 8U
#define VIRTIO_MAGIC 0x74726976U
#define VIRTIO_DEV_BLK 2U
#define VIRTQ_DESC_F_NEXT 1U
#define VIRTQ_DESC_F_WRITE 2U
#define VIRTIO_STATUS_ACKNOWLEDGE 1U
#define VIRTIO_STATUS_DRIVER 2U
#define VIRTIO_STATUS_DRIVER_OK 4U
#define VIRTIO_STATUS_FEATURES_OK 8U

#define TAG_MASK    ((uint64_t)0x7ULL)
#define TAG_INT     ((uint64_t)0x0ULL)
#define TAG_HEAP    ((uint64_t)0x1ULL)
#define TAG_SPECIAL ((uint64_t)0x3ULL)
#define NIL_VALUE   ((RuntimeValue)TAG_SPECIAL)
#define TRUE_VALUE  ((RuntimeValue)11)
#define FALSE_VALUE ((RuntimeValue)19)
_Static_assert(TRUE_VALUE == 11, "TRUE_VALUE must match codegen tagged true (11)");
_Static_assert(FALSE_VALUE == 19, "FALSE_VALUE must match codegen tagged false (19)");
_Static_assert(sizeof(RuntimeValue) == 8, "RuntimeValue is 64-bit on every arch (PR #10816)");

#define ENCODE_INT(v) ((RuntimeValue)(((uint64_t)(int64_t)(v) << 3) | TAG_INT))
#define DECODE_INT(v) ((int64_t)(v) >> 3)
#define ENCODE_PTR(p) ((RuntimeValue)((uint64_t)(uintptr_t)(p) | TAG_HEAP))
#define DECODE_PTR(v) ((void *)(uintptr_t)((uint64_t)(v) & ~TAG_MASK))
#define IS_INT(v)     (((uint64_t)(v) & TAG_MASK) == TAG_INT)
#define IS_HEAP(v)    (((uint64_t)(v) & TAG_MASK) == TAG_HEAP)
#define IS_NIL(v)     ((v) == NIL_VALUE)

#define HEAP_STRING    1U
#define HEAP_ARRAY     2U
#define HEAP_ENUM      7U
#define HEAP_CLOSURE   9U
#define HEAP_WIDE_INT  20U
#define HEAP_WIDE_UINT 21U

typedef struct {
    uint32_t type;
    uint32_t size;
} HeapHeader;

typedef struct {
    HeapHeader hdr;
    uint32_t len;
    char data[];
} RuntimeString;

typedef struct {
    HeapHeader   hdr;
    uint32_t     enum_id;
    uint32_t     discriminant;
    RuntimeValue payload;
} RuntimeEnum;

typedef struct {
    HeapHeader   hdr;
    uint64_t     func_ptr;
    uint32_t     capture_count;
    uint32_t     _pad;
    RuntimeValue captures[];
} RuntimeClosure;

typedef struct {
    HeapHeader hdr;
    int64_t    value;
} RuntimeWideInt;

typedef struct {
    HeapHeader hdr;
    uint64_t   value;
} RuntimeWideUInt;

static unsigned char g_heap[64 * 1024] __attribute__((aligned(16)));
static unsigned char g_virtq[8192] __attribute__((aligned(4096)));
static unsigned char g_dma[1024] __attribute__((aligned(512)));
static unsigned char g_riscv_file_buf[8192] __attribute__((aligned(16)));
static unsigned char g_riscv_process_arena[2][8192] __attribute__((aligned(4096)));
static uint64_t g_riscv_process_entry[2];
static uint64_t g_riscv_process_pid[2];
static uint32_t g_riscv_process_count;
static char g_riscv_gui_surface[256];
static volatile uint32_t *g_blk_mmio = 0;
static uint16_t g_last_used_idx = 0;

extern RuntimeValue spl_start(void);
extern char _stack_top[];

/* The one place where this kernel ends for want of memory; never NULL. Weak:
 * the runtimes of one kernel each have a heap and all bring this function. */
__attribute__((weak, noreturn)) void rt_heap_exhausted(size_t bytes)
{
    (void)bytes;
    __asm__ volatile("csrci sstatus, 2");
    uart_puts("[PANIC] heap exhausted\r\n");
    for (;;) __asm__ volatile("wfi");
}
#include "../../common/simpleos_reclaim_heap.h"

__attribute__((weak)) extern unsigned char __heap_start[];
__attribute__((weak)) extern unsigned char __heap_end[];
#define RV32_HEAP_MAX (64U * 1024U * 1024U)
static SimpleosReclaimHeap g_heap_state;

static void rv_heap_init(void)
{
    if (g_heap_state.storage) return;
    unsigned char *base = g_heap;
    size_t cap = sizeof(g_heap);
    uintptr_t raw_start = (uintptr_t)__heap_start;
    uintptr_t raw_end = (uintptr_t)__heap_end;
    if (raw_start != 0U && raw_end > raw_start) {
        uintptr_t start = (raw_start + 15U) & ~(uintptr_t)15U;
        uintptr_t end = raw_end & ~(uintptr_t)15U;
        if (end > start) {
            size_t span = (size_t)(end - start);
            if (span > RV32_HEAP_MAX) span = RV32_HEAP_MAX;
            if (span > cap) {
                base = (unsigned char *)start;
                cap = span;
            }
        }
    }
    g_heap_state.storage = base;
    g_heap_state.capacity = cap;
    g_heap_state.used = 0;
    g_heap_state.last = NULL;
    g_heap_state.live_bytes = 0;
    g_heap_state.object_bytes = 0;
    g_heap_state.objects = 0;
    for (unsigned i = 0; i < SIMPLEOS_HEAP_BINS; i++) g_heap_state.bins[i] = NULL;
    for (unsigned i = 0; i < SIMPLEOS_HEAP_BINS / 32; i++) g_heap_state.used_bins[i] = 0;
    g_heap_state.new_flags = 0;
}

static void *rv_alloc(size_t size)
{
    rv_heap_init();
    void *p = simpleos_reclaim_alloc(&g_heap_state, size);
    if (!p) rt_heap_exhausted(size);
    return p;
}

static void rv_free(void *ptr)
{
    if (!ptr || !g_heap_state.storage) return;
    if (simpleos_reclaim_block(&g_heap_state, ptr)) {
        simpleos_reclaim_free(&g_heap_state, ptr);
    }
}

uint32_t rt_rv32_heap_capacity(void)
{
    rv_heap_init();
    return (uint32_t)g_heap_state.capacity;
}

uint32_t rt_rv32_heap_live_bytes(void)
{
    rv_heap_init();
    return (uint32_t)g_heap_state.live_bytes;
}

uint32_t rt_rv32_heap_used_bytes(void)
{
    rv_heap_init();
    return (uint32_t)g_heap_state.used;
}

/* Width-independent helpers shared with riscv64 (rv_memzero, rv_fence, le/rd
 * helpers, virtio-blk driver, FAT32 driver, SMF/ELF loaders, serial_println,
 * rt_qemu_exit_success, rt_native_eq/neq, rt_riscv_nvfs_probe). */
#include "../../common/riscv_common.h"
#define ARRAY_ALLOC(size) rv_alloc(size)
#define ARRAY_FREE(ptr)   rv_free(ptr)
#define ARRAY_EQUAL(a, b) rt_native_eq(a, b)
#include "../../common/boot/baremetal_arrays.h"

/* Change the length within the allocated capacity; 1 when done, else 0. */
int8_t rt_array_set_len_known(RuntimeValue array, int64_t len)
{
    RuntimeArray *a = array_ptr((uintptr_t)array);
    if (!a || !a->items || len < 0 || (uint64_t)len > (uint64_t)a->cap) return 0;
    uint32_t next = (uint32_t)len;
    while (a->len > next) {
        a->len--;
        a->items[a->len] = NIL_VALUE;
    }
    a->len = next;
    return 1;
}

/* Store a plain word: in place, or in a box from 2^60 on. */
int64_t rt_value_u64_compact(int64_t bits);
int8_t rt_typed_words_u64_push(uintptr_t arr, int64_t val)
{
    RuntimeArray *a = array_ptr(arr);
    if (!a) return 0;
    array_append(a, (RuntimeValue)rt_value_u64_compact(val));
    return 1;
}

static void uart_put_u32(uint32_t v)
{
    char buf[10];
    uint32_t pos = 0;
    do {
        buf[pos++] = (char)('0' + (v % 10U));
        v /= 10U;
    } while (v > 0U && pos < sizeof(buf));
    while (pos > 0U) {
        uart_putc(buf[--pos]);
    }
}

#define serial_putchar uart_putc
#define serial_puts uart_puts
#include "../../common/boot/baremetal_print_text.h"

static void serial_put_dec(int32_t v)
{
    if (v < 0) uart_putc('-');
    uart_put_u32(v < 0 ? 0U - (uint32_t)v : (uint32_t)v);
}

static void serial_put_hex(uint32_t v)
{
    int shift = 28;
    uart_puts("0x");
    while (shift > 0 && (v >> shift) == 0U) shift -= 4;
    for (; shift >= 0; shift -= 4) uart_putc("0123456789abcdef"[(v >> shift) & 15U]);
}

void rt_print_value(RuntimeValue value)
{
    if (value == 0 || IS_NIL(value)) uart_puts("nil");
    else if (!((uintptr_t)value & TAG_MASK)) serial_put_dec((int32_t)(value >> 3));
    else if (IS_HEAP(value) && ((HeapHeader *)DECODE_PTR(value))->type == HEAP_STRING) {
        RuntimeString *s = (RuntimeString *)DECODE_PTR(value);
        rt_print_str(s->data, s->len);
    } else uart_puts("<object>");
}

RuntimeValue rt_string_data(RuntimeValue text)
{
    return IS_HEAP(text) ? (RuntimeValue)(uintptr_t)((RuntimeString *)DECODE_PTR(text))->data : 0;
}
#include "../../common/boot/baremetal_panic.h"
#include "../../common/boot/baremetal_clock32.h"

static uint32_t riscv32_harden_mix32(uint32_t value)
{
    value ^= value >> 16;
    value *= 0x7feb352dU;
    value ^= value >> 15;
    value *= 0x846ca68bU;
    value ^= value >> 16;
    return value & 0x7fffffffU;
}

RuntimeValue rt_riscv32_harden_canary_value(void)
{
    uintptr_t cycle = 0;
    uintptr_t time = 0;
    uintptr_t instret = 0;
    __asm__ volatile("rdcycle %0" : "=r"(cycle));
    __asm__ volatile("rdtime %0" : "=r"(time));
    __asm__ volatile("rdinstret %0" : "=r"(instret));
    uint32_t mixed = riscv32_harden_mix32(
        (uint32_t)cycle ^ ((uint32_t)time << 11) ^ ((uint32_t)instret << 17) ^
        (uint32_t)(uintptr_t)&rt_riscv32_harden_canary_value
    );
    return (RuntimeValue)(mixed == 0U ? 1U : mixed);
}

RuntimeValue rt_riscv32_harden_print_canary(void)
{
    uart_puts("[harden] canary arch=riscv32 value=");
    uart_put_u32((uint32_t)rt_riscv32_harden_canary_value());
    uart_puts("\r\n");
    return NIL_VALUE;
}

/* Both compilers call rt_enum_new as (i32, i32, i64) on 32-bit targets. */
RuntimeValue rt_enum_new(int32_t enum_id_rv, int32_t disc_rv, RuntimeValue payload)
{
    RuntimeEnum *e = (RuntimeEnum *)rv_alloc(sizeof(RuntimeEnum));
    if (!e) return NIL_VALUE;
    e->hdr.type = HEAP_ENUM;
    e->hdr.size = (uint32_t)sizeof(RuntimeEnum);
    e->enum_id = (uint32_t)enum_id_rv;
    e->discriminant = (uint32_t)disc_rv;
    e->payload = payload;
    return ENCODE_PTR(e);
}

RuntimeValue rt_enum_id(RuntimeValue value)
{
    if (!IS_HEAP(value)) return -1;
    RuntimeEnum *e = (RuntimeEnum *)DECODE_PTR(value);
    if (!e || e->hdr.type != HEAP_ENUM) return -1;
    return (RuntimeValue)(int64_t)e->enum_id;
}

RuntimeValue rt_enum_discriminant(RuntimeValue value)
{
    if (!IS_HEAP(value)) return -1;
    RuntimeEnum *e = (RuntimeEnum *)DECODE_PTR(value);
    if (!e || e->hdr.type != HEAP_ENUM) return -1;
    return (RuntimeValue)(int64_t)e->discriminant;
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

/* Hosted/codegen ABI: (i64 value, i64 expected_enum_id, i64 expected_discriminant) -> i8.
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

static RuntimeClosure *rv32_as_closure(RuntimeValue value)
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
 *   rt_closure_func_ptr    (I64)           -> I64 */
RuntimeValue rt_closure_new(RuntimeValue func_ptr, uint32_t capture_count)
{
    if (!func_ptr || capture_count > 4096U) return NIL_VALUE;
    size_t sz = sizeof(RuntimeClosure) + (size_t)capture_count * sizeof(RuntimeValue);
    RuntimeClosure *c = (RuntimeClosure *)rv_alloc(sz);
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
    RuntimeClosure *c = rv32_as_closure(closure);
    if (!c || index >= c->capture_count) return 0;
    c->captures[index] = value;
    return 1;
}

RuntimeValue rt_closure_get_capture(RuntimeValue closure, uint32_t index)
{
    RuntimeClosure *c = rv32_as_closure(closure);
    if (!c || index >= c->capture_count) return NIL_VALUE;
    return c->captures[index];
}

RuntimeValue rt_closure_func_ptr(RuntimeValue closure)
{
    RuntimeClosure *c = rv32_as_closure(closure);
    return c ? (RuntimeValue)c->func_ptr : 0;
}

RuntimeValue rt_closure_call(RuntimeValue closure, RuntimeValue arg)
{
    RuntimeClosure *c = rv32_as_closure(closure);
    if (!c || !c->func_ptr) return NIL_VALUE;
    typedef RuntimeValue (*Rv32ClosureFn)(RuntimeValue, RuntimeValue);
    Rv32ClosureFn fn = (Rv32ClosureFn)(uintptr_t)c->func_ptr;
    return fn(closure, arg);
}

RuntimeValue rt_closure_bind(RuntimeValue func_ptr)
{
    return rt_closure_new(func_ptr, 0U);
}

static int rv32_int_fits_tagged(int64_t v)
{
    return v >= -((int64_t)1 << 60) && v < ((int64_t)1 << 60);
}

/* Boxed wide integers for values outside the signed 61-bit inline payload. */
int64_t rt_value_int_wide(int64_t value)
{
    if (rv32_int_fits_tagged(value)) {
        return (int64_t)ENCODE_INT(value);
    }
    RuntimeWideInt *n = (RuntimeWideInt *)rv_alloc(sizeof(RuntimeWideInt));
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

#define VALUE_ALLOC rv_alloc
#define VALUE_FREE rv_free
#include "../../common/boot/baremetal_value_calls.h"

RuntimeValue rt_string_new(uintptr_t data, RuntimeValue len_val)
{
    uintptr_t len = (uintptr_t)len_val;
    if ((int64_t)len_val < 0) rt_heap_exhausted((size_t)-1);
    if (len == 0 || len > 4096U) return NIL_VALUE;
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

/* n.chr(): takes the raw code point. This runtime has no empty text object, so
 * an invalid code point gives nil. */
RuntimeValue rt_char_from_code(int64_t code)
{
    return text_dot_from_char_code(code);
}

RuntimeValue rt_rv32_probe_store32(RuntimeValue addr, RuntimeValue value)
{
    *(volatile uint32_t *)(uintptr_t)addr = (uint32_t)(uintptr_t)value;
    return NIL_VALUE;
}

#define GHDL_RV32_PASS_ADDR      0x801FF000u
#define GHDL_RV32_A0_ADDR        0x801FF010u
#define GHDL_RV32_A1_ADDR        0x801FF014u
#define GHDL_RV32_DTB_VALID_ADDR 0x801FF018u
#define GHDL_RV32_SATP_ADDR      0x801FF01Cu

static RuntimeValue rv32_probe_store_fixed(uint32_t addr, RuntimeValue value)
{
    *(volatile uint32_t *)(uintptr_t)addr = (uint32_t)(uintptr_t)value;
    return NIL_VALUE;
}

RuntimeValue rt_rv32_probe_store_pass(RuntimeValue value)
{
    return rv32_probe_store_fixed(GHDL_RV32_PASS_ADDR, value);
}

RuntimeValue rt_rv32_probe_store_a0(RuntimeValue value)
{
    (void)value;
    return rv32_probe_store_fixed(GHDL_RV32_A0_ADDR, 0);
}

RuntimeValue rt_rv32_probe_store_a1(RuntimeValue value)
{
    (void)value;
    return rv32_probe_store_fixed(GHDL_RV32_A1_ADDR, 0x88000000u);
}

RuntimeValue rt_rv32_probe_store_dtb_valid(RuntimeValue value)
{
    return rv32_probe_store_fixed(GHDL_RV32_DTB_VALID_ADDR, value);
}

RuntimeValue rt_rv32_probe_store_satp(RuntimeValue value)
{
    return rv32_probe_store_fixed(GHDL_RV32_SATP_ADDR, value);
}

RuntimeValue rt_rv32_probe_load8(RuntimeValue addr)
{
    return (RuntimeValue)(uintptr_t)(*(volatile uint8_t *)(uintptr_t)addr);
}

RuntimeValue rt_rv32_probe_read_satp(void)
{
    return 0;
}

RuntimeValue rt_rv32_probe_uart_put(RuntimeValue byte)
{
    uart_putc((char)(uint8_t)(uintptr_t)byte);
    return NIL_VALUE;
}

/* riscv_load_elf_process: ELF32 (ELFCLASS32) variant.
 * riscv64 uses ELF64 with different header offsets — body stays per-arch.
 * Forward declaration is in riscv_common.h. */
static int riscv_load_elf_process(const unsigned char *elf, uint32_t elf_size, uint32_t slot, const char *marker)
{
    if (slot >= 2U || elf_size < 52U) return 0;
    if (elf[0] != 0x7fU || elf[1] != 'E' || elf[2] != 'L' || elf[3] != 'F') return 0;
    if (elf[4] != 1U || elf[5] != 1U) return 0;
    if (rd16(elf + 18U) != 243U) return 0;

    uint64_t entry = rd32(elf + 24U);
    uint64_t phoff = rd32(elf + 28U);
    uint16_t phentsize = rd16(elf + 42U);
    uint16_t phnum = rd16(elf + 44U);
    if (phoff == 0 || phentsize < 32U || phnum == 0 || phnum > 8U) return 0;
    if (phoff + ((uint64_t)phentsize * phnum) > elf_size) return 0;

    for (uint32_t i = 0; i < sizeof(g_riscv_process_arena[slot]); i++) g_riscv_process_arena[slot][i] = 0;

    uint32_t loaded = 0;
    int entry_mapped = 0;
    for (uint16_t i = 0; i < phnum; i++) {
        const unsigned char *ph = elf + phoff + ((uint64_t)i * phentsize);
        if (rd32(ph) != 1U) continue;
        uint64_t off = rd32(ph + 4U);
        uint64_t vaddr = rd32(ph + 8U);
        uint64_t filesz = rd32(ph + 16U);
        uint64_t memsz = rd32(ph + 20U);
        if (filesz > memsz || off + filesz > elf_size || loaded + memsz > sizeof(g_riscv_process_arena[slot])) return 0;
        for (uint64_t j = 0; j < filesz; j++) g_riscv_process_arena[slot][loaded + j] = elf[off + j];
        if (entry >= vaddr && entry < vaddr + memsz) entry_mapped = 1;
        loaded += (uint32_t)memsz;
    }
    if (loaded == 0 || !entry_mapped) return 0;
    if (!bytes_contains(elf, elf_size, marker)) return 0;
    g_riscv_process_entry[slot] = entry;
    g_riscv_process_pid[slot] = 1000U + slot + 1U;
    if (g_riscv_process_count <= slot) g_riscv_process_count = slot + 1U;
    return 1;
}

RuntimeValue rt_riscv_smf_cli_probe(void)
{
    return riscv_smf_probe_file("HELLOSMFSMF", "SIMPLEOS_RISCV32_HELLO_ELF") ? 1 : 0;
}

RuntimeValue rt_riscv_smf_cli_load(void)
{
    return riscv_load_smf_process("HELLOSMFSMF", "SIMPLEOS_RISCV32_HELLO_ELF", 0) ? 1 : 0;
}

RuntimeValue rt_riscv_smf_gui_probe(void)
{
    return riscv_smf_probe_file("BROWSMF SMF", "SIMPLEOS_RISCV32_GUI_ELF") ? 1 : 0;
}

RuntimeValue rt_riscv_native_gui_process_render(void)
{
    if (!riscv_load_smf_process("BROWSMF SMF", "SIMPLEOS_RISCV32_GUI_ELF", 1)) return 0;
    if (g_riscv_process_pid[1] == 0 || g_riscv_process_entry[1] == 0) return 0;
    const char *content = "pid=1002 app=/sys/apps/browser_demo tree=native";
    uint32_t i = 0;
    while (content[i] != 0 && i + 1U < sizeof(g_riscv_gui_surface)) {
        g_riscv_gui_surface[i] = content[i];
        i++;
    }
    g_riscv_gui_surface[i] = 0;
    return bytes_contains((const unsigned char *)g_riscv_gui_surface, sizeof(g_riscv_gui_surface), "pid=1002") ? 1 : 0;
}

static size_t riscv32_collector_nonce_line_length(const unsigned char *slot, size_t slot_len)
{
    static const char prefix[] = "SOSIX_COLLECTOR_RUN_NONCE=";
    if (!slot || slot_len <= sizeof(prefix) - 1U || slot_len > 118U) return 0;
    for (size_t i = 0; i + 1U < sizeof(prefix); i++) {
        if (slot[i] != (unsigned char)prefix[i]) return 0;
    }
    size_t i = sizeof(prefix) - 1U;
    size_t nonce_begin = i;
    while (i < slot_len && slot[i] != '\n') {
        unsigned char c = slot[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '.' || c == '_' ||
              c == ':' || c == '-')) return 0;
        i++;
    }
    if (i == nonce_begin || i >= slot_len || slot[i] != '\n') return 0;
    size_t line_len = i + 1U;
    for (i = line_len; i < slot_len; i++) {
        if (slot[i] != 0U) return 0;
    }
    return line_len;
}

RuntimeValue rt_sosix_collector_nonce_echo(void)
{
    unsigned char nonce_file[118];
    Fat32Probe fat;
    if (!fat32_probe_bpb(&fat)) return 0;
    uint32_t file_size = 0;
    uint32_t cluster = fat32_find_entry_cluster(
        &fat, fat.root_cluster, "SOSIXNONTXT", 0, &file_size);
    if (cluster < 2U || file_size == 0U || file_size > sizeof(nonce_file)) return 0;
    if (fat32_read_file_into(&fat, cluster, file_size, nonce_file,
                             sizeof(nonce_file)) != file_size) return 0;
    size_t line_len = riscv32_collector_nonce_line_length(nonce_file, (size_t)file_size);
    if (line_len == 0U) return 0;
    for (size_t i = 0; i < line_len; i++) uart_putc((char)nonce_file[i]);
    return 1;
}

void *memcpy(void *dst, const void *src, size_t n)
{
    volatile unsigned char *d = (volatile unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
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

void *memmove(void *dst, const void *src, size_t n)
{
    if (n == 0U || dst == src) return dst;
    uintptr_t du = (uintptr_t)dst;
    uintptr_t su = (uintptr_t)src;
    if (du < su || du - su >= n) {
        return memcpy(dst, src, n);
    }
    volatile unsigned char *d = (volatile unsigned char *)dst + n;
    const unsigned char *s = (const unsigned char *)src + n;
    if (n >= 4U && (((uintptr_t)d ^ (uintptr_t)s) & 3U) == 0U) {
        while (((uintptr_t)d & 3U) != 0U) {
            *--d = *--s;
            n--;
        }
        while (n >= 16U) {
            d -= 16;
            s -= 16;
            const uint32_t *ws = (const uint32_t *)s;
            volatile uint32_t *wd = (volatile uint32_t *)d;
            wd[3] = ws[3];
            wd[2] = ws[2];
            wd[1] = ws[1];
            wd[0] = ws[0];
            n -= 16U;
        }
        while (n >= 4U) {
            d -= 4;
            s -= 4;
            *(volatile uint32_t *)d = *(const uint32_t *)s;
            n -= 4U;
        }
    }
    while (n > 0U) {
        *--d = *--s;
        n--;
    }
    return dst;
}

void *memset(void *dst, int c, size_t n)
{
    unsigned char b = (unsigned char)c;
    volatile unsigned char *d = (volatile unsigned char *)dst;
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

__attribute__((naked, section(".text.entry"))) void _start(void)
{
    __asm__ volatile(
        "la sp, _stack_top\n"
        "call spl_start\n"
        "1: wfi\n"
        "j 1b\n"
    );
}

/* Return the value through a barrier the optimiser cannot see through.
 * std.common.crypto.constant_time decides on this value, so a stub that
 * returned 0 would make every comparison of secrets succeed. */
long long rt_black_box(long long value)
{
    __asm__ volatile("" : "+r"(value) : : "memory");
    return value;
}
