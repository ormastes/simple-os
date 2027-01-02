/* Boot code runs with the MMU off, where RAM is Device memory and any unaligned
 * access faults even with SCTLR_EL1.A clear. Clang -O2 merges byte loads such as
 * the FAT32 BPB fields into unaligned ones, so forbid that in every build lane. */
#pragma clang attribute push(__attribute__((target("strict-align"))), apply_to = function)
#include <stdint.h>
#include "../../common/boot/freestanding_bool_abi.h"
#include <stddef.h>
#define SIMPLEOS_HEAP_FRAME_MIN (4u * 1024u * 1024u)
#include "../../common/simpleos_reclaim_heap.h"
#include "virtio_input_mmio_contract.h"
#include "arm64_nonce_slot_contract.h"
#include "arm_fs_path_classifier.h"

typedef int64_t RuntimeValue;

int64_t rt_arm64_syscall(uint64_t id, uint64_t arg0, uint64_t arg1,
                         uint64_t arg2, uint64_t arg3, uint64_t arg4)
{
    register uint64_t x0 __asm__("x0") = arg0;
    register uint64_t x1 __asm__("x1") = arg1;
    register uint64_t x2 __asm__("x2") = arg2;
    register uint64_t x3 __asm__("x3") = arg3;
    register uint64_t x4 __asm__("x4") = arg4;
    register uint64_t x8 __asm__("x8") = id;
    __asm__ volatile("svc #0"
                     : "+r"(x0)
                     : "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x8)
                     : "memory", "cc");
    return (int64_t)x0;
}

#define PL011_BASE   0x09000000ULL
#define BAREMETAL_PL011_ENABLE_DIRECT_PUTS 1
#include "../../common/baremetal_pl011_serial.h"

static void serial_put_hex(uint64_t v)
{
    static const char hex[] = "0123456789abcdef";
    serial_puts("0x");
    int started = 0;
    for (int i = 60; i >= 0; i -= 4) {
        int nibble = (v >> i) & 0xF;
        if (nibble || started || i == 0) {
            serial_putchar(hex[nibble]);
            started = 1;
        }
    }
}

static void serial_put_dec(int64_t v)
{
    if (v < 0) {
        serial_putchar('-');
        if (v == (-9223372036854775807LL - 1)) {
            serial_puts("9223372036854775808");
            return;
        }
        v = -v;
    }
    char buf[21];
    int pos = 0;
    uint64_t uv = (uint64_t)v;
    do {
        buf[pos++] = '0' + (char)(uv % 10);
        uv /= 10;
    } while (uv > 0);
    while (pos > 0) {
        serial_putchar(buf[--pos]);
    }
}

static void serial_puthex(uint32_t v) {
    static const char hex[] = "0123456789abcdef";
    if (v > 0xFFFF) { serial_putchar(hex[(v>>28)&0xF]); serial_putchar(hex[(v>>24)&0xF]); serial_putchar(hex[(v>>20)&0xF]); serial_putchar(hex[(v>>16)&0xF]); }
    if (v > 0xFF) { serial_putchar(hex[(v>>12)&0xF]); serial_putchar(hex[(v>>8)&0xF]); }
    serial_putchar(hex[(v>>4)&0xF]); serial_putchar(hex[v&0xF]);
}

#define TAG_MASK    0x7ULL
#define TAG_INT     0x0ULL
#define TAG_HEAP    0x1ULL
#define TAG_FLOAT   0x2ULL
#define TAG_SPECIAL 0x3ULL

#define ENCODE_INT(v)  ((RuntimeValue)(((uint64_t)(int64_t)(v) << 3) | TAG_INT))
#define DECODE_INT(v)  ((int64_t)((uint64_t)(v) >> 3))

#define ENCODE_PTR(p)  ((RuntimeValue)((uint64_t)(uintptr_t)(p) | TAG_HEAP))
#define DECODE_PTR(v)  ((void*)((uint64_t)(v) & ~TAG_MASK))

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

typedef struct {
    uint32_t type;
    uint32_t size;
} HeapHeader;

/* len MUST be uint64_t / data at offset 16 — codegen inlines .len() as an
 * i64 load at offset 8. See arch/common/baremetal_runtime.h. */
typedef struct {
    HeapHeader hdr;
    uint64_t   len;
    char       data[];
} RuntimeString;
_Static_assert(offsetof(RuntimeString, len) == 8, "RuntimeString.len must sit at offset 8");
_Static_assert(offsetof(RuntimeString, data) == 16, "RuntimeString.data must sit at offset 16");

#ifdef SIMPLEOS_ARM64_HOSTED_ARRAY_ABI
/* Hosted out-of-line layout (pure-Simple LLVM/MIR lane): `rt_array_push`
 * mutates in place without moving the `RuntimeArray *` header, matching
 * helpers.rs hosted offsets (len@8, cap@16, items@24). */
typedef struct {
    HeapHeader    hdr;
    uint64_t      len;
    uint64_t      cap;
    RuntimeValue *items;
} RuntimeArray;
_Static_assert(offsetof(RuntimeArray, len) == 8, "Hosted RuntimeArray.len must sit at offset 8");
_Static_assert(offsetof(RuntimeArray, cap) == 16, "Hosted RuntimeArray.cap must sit at offset 16");
_Static_assert(offsetof(RuntimeArray, items) == 24, "Hosted RuntimeArray.items must sit at offset 24");
#else
/* FAM layout (Rust-seed Cranelift baremetal ABI: Target::uses_fam_array_abi()):
 * inline items[] at offset 16, u32 len@8, u32 cap@12. */
typedef struct {
    HeapHeader    hdr;
    uint32_t      len;
    uint32_t      cap;
    RuntimeValue  items[];
} RuntimeArray;
_Static_assert(offsetof(RuntimeArray, len) == 8, "FAM RuntimeArray.len must sit at offset 8");
_Static_assert(offsetof(RuntimeArray, cap) == 12, "FAM RuntimeArray.cap must sit at offset 12");
_Static_assert(offsetof(RuntimeArray, items) == 16, "FAM RuntimeArray.items must sit at offset 16");
#endif

static inline int _arm64_arr_has_items(const RuntimeArray *a)
{
#ifdef SIMPLEOS_ARM64_HOSTED_ARRAY_ABI
    return a && a->items != (const RuntimeValue *)0;
#else
    return a != (const RuntimeArray *)0;
#endif
}

#define HEAP_STRING 1
#define HEAP_ARRAY  2
#define HEAP_MAP    3
#define HEAP_OBJECT 4
#define HEAP_ENUM   7

/* One validated SIMPLEOS_QEMU_NONCE= line fits the 118-byte nonce slot
 * (see arm64_nonce_slot_contract.h); the recorded user-stdout line is
 * bounded by the same contract. */
#define ARM64_USER_STDOUT_MAX 118

static uint64_t simpleos_raw_or_encoded_int(RuntimeValue value)
{
    return IS_INT(value) ? (uint64_t)DECODE_INT(value) : (uint64_t)value;
}

typedef struct {
    HeapHeader   hdr;
    uint32_t     enum_id;
    uint32_t     discriminant;
    RuntimeValue payload;
} RuntimeEnum;

typedef struct {
    HeapHeader    hdr;
    uint32_t      len;
    uint32_t      cap;
    RuntimeValue *keys;
    RuntimeValue *values;
} RuntimeMap;

RuntimeValue rt_map_clone(RuntimeValue map);
RuntimeValue rt_map_new(void);
RuntimeValue rt_map_set(RuntimeValue map, RuntimeValue key, RuntimeValue value);
RuntimeValue rt_map_get(RuntimeValue map, RuntimeValue key);
RuntimeValue rt_array_new(RuntimeValue cap_val);
RuntimeValue rt_array_push(RuntimeValue arr, RuntimeValue val);
static int _rt_str_view(RuntimeValue v, const char **out_p, uint64_t *out_len);

RuntimeValue rt_string_concat(RuntimeValue a, RuntimeValue b);
RuntimeValue rt_string_from_cstr(const char *cstr);
RuntimeValue rt_string_new(RuntimeValue data, RuntimeValue len_val);
RuntimeValue rt_native_eq(RuntimeValue a, RuntimeValue b);
RuntimeValue rt_value_to_string(RuntimeValue val);
RuntimeValue rt_value_format_string(RuntimeValue val, RuntimeValue fmt_ptr, RuntimeValue fmt_len);
RuntimeValue rt_string_format(RuntimeValue fmt, RuntimeValue val);
RuntimeValue rt_string_slice(RuntimeValue str, RuntimeValue start, RuntimeValue end);
void rt_print_value(RuntimeValue val);
void *calloc(size_t n, size_t sz);

/* 512 MiB: the full entry-closure module-init set allocates ~168 MiB of
 * runtime arrays/strings at __simple_call_module_inits time (the x86_64 and
 * rv64 lanes always ran these inits; the arm64 CRT only started calling them
 * for the clang-bringup lane), and the mounted-namespace payload read for the
 * R3 clang image needs another ~115 MiB on top. 160 MiB exhausted before
 * spl_start finished (run-20260925_130440: "[PANIC] heap exhausted
 * requested=131088 used=167709904 total=167772160"). */
static char   _heap[768 * 1024 * 1024] __attribute__((aligned(16)));
static SimpleosReclaimHeap _heap_state = {(unsigned char *)_heap, sizeof(_heap), 0, NULL, {NULL}};

/* Boot-time heap allocation profile (bring-up instrumentation): one line per
 * allocation >= 64 KiB (size + wrapper-level return address) and one sampled
 * line per 8192 allocations of any size. The lr values resolve with
 * `aarch64-linux-gnu-addr2line -f -e build/os/simpleos_arm64_clang_bringup.elf
 * <lr...>` to the exact allocating init body — added to pin the module-init
 * set's ~512 MiB allocation demand that OOMs the freestanding heap before
 * spl_start's banner (see doc/08_tracking/aarch64_in_guest_clang_compile_
 * lane_status_2026-09-25.md, Blocker 4). */
static uint64_t g_heap_alloc_count;
/* Simple-code caller of the most recent array/string constructor (Blocker 4
 * module-init attribution): set by rt_array_new / rt_array_new_with_cap /
 * rt_byte_array_new(_len) / rt_string_new right before they malloc, so the
 * per-alloc profile line can name the compiled module-init body that asked
 * for the array, not just the C wrapper. */
static uintptr_t g_array_ctor_caller_lr;
static void _heap_alloc_profile(size_t sz, size_t used_after, uintptr_t lr)
{
    static size_t next_milestone = 64u * 1024u * 1024u;
    g_heap_alloc_count++;
    if (sz >= 65536u || (g_heap_alloc_count & 0x1FFFu) == 0) {
        serial_puts("[heap] alloc bytes=");
        serial_put_dec((int64_t)sz);
        serial_puts(" used_after=");
        serial_put_dec((int64_t)used_after);
        serial_puts(" n=");
        serial_put_dec((int64_t)g_heap_alloc_count);
        serial_puts(" lr=0x");
        serial_puthex((uint64_t)lr);
        serial_puts(" init_lr=0x");
        serial_puthex((uint64_t)g_array_ctor_caller_lr);
        serial_puts("\r\n");
    }
    if (used_after >= next_milestone) {
        serial_puts("[heap] consumed ");
        serial_put_dec((int64_t)(next_milestone / (1024u * 1024u)));
        serial_puts(" MiB\r\n");
        next_milestone += 64u * 1024u * 1024u;
    }
}

#define LARGE_ALLOC_MIN 4096u

/* The one place where this kernel ends for want of memory; never NULL. */
__attribute__((noreturn)) void rt_heap_exhausted(size_t bytes)
{
    serial_puts("[PANIC] heap exhausted requested=");
    serial_put_dec((int64_t)bytes);
    serial_puts(" used=");
    serial_put_dec((int64_t)_heap_state.used);
    serial_puts(" total=");
    serial_put_dec((int64_t)sizeof(_heap));
    serial_puts(" init_lr=0x");
    serial_puthex((uint64_t)g_array_ctor_caller_lr);
    serial_puts("\r\n");
    for(;;) __asm__ volatile("wfe");
}

static void *_heap_alloc_lr(size_t sz, uintptr_t lr)
{
    void *p = simpleos_reclaim_alloc(&_heap_state, sz);
    if (!p) rt_heap_exhausted(sz);
    _heap_alloc_profile(sz, _heap_state.used, lr);
    return p;
}

static void *_heap_alloc(size_t sz)
{
    return _heap_alloc_lr(sz, (uintptr_t)__builtin_return_address(0));
}

#include "../../common/boot/baremetal_text_letters.h"
#include "../../common/boot/virtio_early_queue_pool.h"

static int arm64_heap_contains(const void *p, size_t min_size)
{
    if (is_text_letter(p)) return min_size <= sizeof(TextLetter);
    uintptr_t addr = (uintptr_t)p;
    uintptr_t base = (uintptr_t)_heap;
    uintptr_t used_end = base + _heap_state.used;
    return addr >= base && addr + min_size >= addr && addr + min_size <= used_end;
}

uint64_t simpleos_arm64_heap_base(void)
{
    return (uint64_t)(uintptr_t)_heap;
}

uint64_t simpleos_arm64_heap_size(void)
{
    return (uint64_t)sizeof(_heap);
}

extern char _start[] __attribute__((weak));
extern char _ebss[] __attribute__((weak));
static int _rt_is_non_string_heap_obj(RuntimeValue v);

static int _arm64_is_mapped_cstr_ptr(uintptr_t addr)
{
    if (addr < 0x10000ULL || addr >= 0x0001000000000000ULL) return 0;
    if (arm64_heap_contains((const void *)addr, 1)) return 1;
    uintptr_t img_lo = (uintptr_t)_start;
    uintptr_t img_hi = (uintptr_t)_ebss;
    if (img_lo != 0 && img_hi > img_lo) {
        return addr >= img_lo && addr < img_hi;
    }
#if defined(__aarch64__)
    return addr >= 0x40000000ULL && addr < 0x80000000ULL;
#else
    return 1;
#endif
}

void *malloc(size_t sz)
{
    return _heap_alloc_lr(sz, (uintptr_t)__builtin_return_address(0));
}

void free(void *p)
{
    if (!p || !simpleos_reclaim_block(&_heap_state, p)) return;
    simpleos_reclaim_free(&_heap_state, p);
}

void *realloc(void *p, size_t sz)
{
    uintptr_t lr = (uintptr_t)__builtin_return_address(0);
    if (p && !simpleos_reclaim_block(&_heap_state, p)) {
        return _heap_alloc_lr(sz, lr);
    }
    void *n = simpleos_reclaim_realloc(&_heap_state, p, sz);
    if (!n && sz != 0) rt_heap_exhausted(sz);
    if (!p && n) _heap_alloc_profile(sz, _heap_state.used, lr);
    return n;
}

void *calloc(size_t n, size_t sz)
{
    if (sz != 0 && n > ((size_t)-1) / sz) rt_heap_exhausted((size_t)-1);
    size_t total = n * sz;
    void *p = _heap_alloc_lr(total, (uintptr_t)__builtin_return_address(0));
    if (p) __builtin_memset(p, 0, total);
    return p;
}

RuntimeValue rt_alloc(RuntimeValue sz)
{
    /* The freestanding extern ABI passes integer args RAW (untagged), same as
     * rt_mmio_* which use addr directly. Do NOT run sz through
     * simpleos_raw_or_encoded_int: with TAG_INT==0 it mis-detects any raw size
     * divisible by 8 as a tagged int and right-shifts it by 3, under-allocating
     * to 1/8 (e.g. a 3 MB framebuffer became ~384 KB, corrupting the heap). */
    size_t bytes = (size_t)(uint64_t)sz;
    if (bytes == 0) return 0;
    void *p = malloc(bytes);
    if (!p) return 0;
    __builtin_memset(p, 0, bytes);
    return (RuntimeValue)(uintptr_t)p;
}

RuntimeValue rt_alloc_zeroed(RuntimeValue sz)
{
    /* RAW size — see rt_alloc above (no tag-decode heuristic). */
    size_t bytes = (size_t)(uint64_t)sz;
    void *p = malloc(bytes);
    if (!p) return NIL_VALUE;
    __builtin_memset(p, 0, bytes);
    return ENCODE_PTR(p);
}

RuntimeValue rt_dealloc(RuntimeValue ptr)
{
    (void)ptr;
    return NIL_VALUE;
}

void *memcpy(void *dst, const void *src, size_t n)
{
    volatile uint8_t *d = (volatile uint8_t *)dst;
    const uint8_t    *s = (const uint8_t *)src;
    if (n >= 8U && (((uintptr_t)d ^ (uintptr_t)s) & 7U) == 0U) {
        while (((uintptr_t)d & 7U) != 0U) {
            *d++ = *s++;
            n--;
        }
        while (n >= 32U) {
            const uint64_t *ws = (const uint64_t *)s;
            volatile uint64_t *wd = (volatile uint64_t *)d;
            uint64_t w0 = ws[0];
            uint64_t w1 = ws[1];
            uint64_t w2 = ws[2];
            uint64_t w3 = ws[3];
            wd[0] = w0;
            wd[1] = w1;
            wd[2] = w2;
            wd[3] = w3;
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
    } else if (n >= 16U) {
        /* Strictly 8-byte-aligned shifted-word loop (safe with SCTLR_EL1.M == 0):
         * assemble the initial partial word from bytes s[0..head-1] so we never
         * read before src or past src + n. Pre-loading w0..w3 before writing
         * wd[0..3] also preserves forward overlap correctness for memmove. */
        while (((uintptr_t)d & 7U) != 0U) {
            *d++ = *s++;
            n--;
        }
        unsigned shift = (unsigned)((uintptr_t)s & 7U);
        unsigned head = 8U - shift;
        if (n >= (size_t)head + 8U) {
            unsigned rsh = head * 8U;
            unsigned lsh = shift * 8U;
            uint64_t carry = 0U;
            for (unsigned i = 0; i < head; i++) {
                carry |= (uint64_t)s[i] << (i * 8U);
            }
            const uint64_t *ws = (const uint64_t *)(s + head);
            volatile uint64_t *wd = (volatile uint64_t *)d;
            size_t rem = n - head;
            while (rem >= 32U) {
                uint64_t w0 = ws[0];
                uint64_t w1 = ws[1];
                uint64_t w2 = ws[2];
                uint64_t w3 = ws[3];
                wd[0] = carry | (w0 << rsh);
                wd[1] = (w0 >> lsh) | (w1 << rsh);
                wd[2] = (w1 >> lsh) | (w2 << rsh);
                wd[3] = (w2 >> lsh) | (w3 << rsh);
                carry = w3 >> lsh;
                ws += 4;
                wd += 4;
                rem -= 32U;
                n -= 32U;
            }
            while (rem >= 8U) {
                uint64_t w = *ws++;
                *wd++ = carry | (w << rsh);
                carry = w >> lsh;
                rem -= 8U;
                n -= 8U;
            }
            d = (volatile uint8_t *)wd;
            s = (const uint8_t *)ws - head;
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
    if (n >= 8U) {
        while (((uintptr_t)d & 7U) != 0U) {
            *d++ = b;
            n--;
        }
        uint64_t pat = (uint64_t)b * 0x0101010101010101ULL;
        while (n >= 32U) {
            volatile uint64_t *wd = (volatile uint64_t *)d;
            wd[0] = pat;
            wd[1] = pat;
            wd[2] = pat;
            wd[3] = pat;
            d += 32;
            n -= 32U;
        }
        while (n >= 8U) {
            *(volatile uint64_t *)d = pat;
            d += 8;
            n -= 8U;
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
    if ((uintptr_t)dst == (uintptr_t)src || n == 0U) return dst;
    if ((uintptr_t)dst < (uintptr_t)src) return memcpy(dst, src, n);

    volatile uint8_t *d = (volatile uint8_t *)dst + n;
    const uint8_t    *s = (const uint8_t *)src + n;
    if (n >= 8U && (((uintptr_t)d ^ (uintptr_t)s) & 7U) == 0U) {
        while (((uintptr_t)d & 7U) != 0U) {
            *--d = *--s;
            n--;
        }
        while (n >= 32U) {
            d -= 32;
            s -= 32;
            const uint64_t *ws = (const uint64_t *)s;
            volatile uint64_t *wd = (volatile uint64_t *)d;
            uint64_t w3 = ws[3];
            uint64_t w2 = ws[2];
            uint64_t w1 = ws[1];
            uint64_t w0 = ws[0];
            wd[3] = w3;
            wd[2] = w2;
            wd[1] = w1;
            wd[0] = w0;
            n -= 32U;
        }
        while (n >= 8U) {
            d -= 8;
            s -= 8;
            *(volatile uint64_t *)d = *(const uint64_t *)s;
            n -= 8U;
        }
    } else if (n >= 16U) {
        /* Strictly 8-byte-aligned backward shifted-word loop (MMU-off safe):
         * seed carry from the trailing tail bytes below s so we never read
         * before src or past src + n. */
        while (((uintptr_t)d & 7U) != 0U) {
            *--d = *--s;
            n--;
        }
        unsigned tail = (unsigned)((uintptr_t)s & 7U);
        unsigned rem_shift = 8U - tail;
        if (n >= (size_t)tail + 8U) {
            unsigned lsh = tail * 8U;
            unsigned rsh = rem_shift * 8U;
            const uint8_t *tail_p = s - tail;
            uint64_t carry = 0U;
            for (unsigned i = 0; i < tail; i++) {
                carry |= (uint64_t)tail_p[i] << (i * 8U);
            }
            const uint64_t *ws = (const uint64_t *)tail_p;
            volatile uint64_t *wd = (volatile uint64_t *)d;
            size_t rem = n - tail;
            while (rem >= 32U) {
                ws -= 4;
                wd -= 4;
                uint64_t w3 = ws[3];
                uint64_t w2 = ws[2];
                uint64_t w1 = ws[1];
                uint64_t w0 = ws[0];
                wd[3] = (carry << rsh) | (w3 >> lsh);
                wd[2] = (w3 << rsh) | (w2 >> lsh);
                wd[1] = (w2 << rsh) | (w1 >> lsh);
                wd[0] = (w1 << rsh) | (w0 >> lsh);
                carry = w0;
                rem -= 32U;
                n -= 32U;
            }
            while (rem >= 8U) {
                ws -= 1;
                wd -= 1;
                uint64_t w = ws[0];
                wd[0] = (carry << rsh) | (w >> lsh);
                carry = w;
                rem -= 8U;
                n -= 8U;
            }
            d = (volatile uint8_t *)wd;
            s = (const uint8_t *)ws + tail;
        }
    }
    while (n > 0U) {
        *--d = *--s;
        n--;
    }
    return dst;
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

RuntimeValue rt_string_new(RuntimeValue data, RuntimeValue len_val)
{
    int64_t len = len_val;
    if (len == 1 && data) return text_letter((const void *)(uintptr_t)data);
    if (len < 0) rt_heap_exhausted((size_t)-1);
    if (len > 0x100000) return NIL_VALUE;
    g_array_ctor_caller_lr = (uintptr_t)__builtin_return_address(0);
    RuntimeString *s = (RuntimeString *)malloc(sizeof(RuntimeString) + (size_t)len + 1);
    if (!s) return NIL_VALUE;
    s->hdr.type = HEAP_STRING;
    s->hdr.size = (uint32_t)(sizeof(RuntimeString) + (size_t)len + 1);
    s->len = (uint64_t)len;
    const char *src = (const char *)(uintptr_t)data;
    if (src && len > 0) __builtin_memcpy(s->data, src, (size_t)len);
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
    s->len = (uint64_t)len;
    __builtin_memcpy(s->data, cstr, len);
    s->data[len] = '\0';
    return ENCODE_PTR(s);
}

RuntimeValue rt_raw_u64_to_string(RuntimeValue raw)
{
    uint64_t uv = (uint64_t)raw;
    if (uv == 0) return rt_string_from_cstr("0");
    char buf[21];
    int pos = 0;
    while (uv > 0) { buf[pos++] = '0' + (char)(uv % 10); uv /= 10; }
    uint32_t len = (uint32_t)pos;
    RuntimeString *s = (RuntimeString *)malloc(sizeof(RuntimeString) + len + 1);
    if (!s) return NIL_VALUE;
    s->hdr.type = HEAP_STRING;
    s->hdr.size = (uint32_t)(sizeof(RuntimeString) + len + 1);
    s->len = len;
    int out = 0;
    while (pos > 0) s->data[out++] = buf[--pos];
    s->data[out] = '\0';
    return ENCODE_PTR(s);
}

RuntimeValue rt_string_len(RuntimeValue str)
{
    /* Return RAW (untagged): compiled callers use the result as an integer
     * value. Must handle BOTH heap RuntimeString* and raw C-strings (including
     * 8-byte-aligned s->data pointers returned by rt_interp_cstr). */
    const char *p = (const char *)0;
    uint64_t len = 0;
    if (!_rt_str_view(str, &p, &len)) return 0;
    return (RuntimeValue)len;
}

RuntimeValue rt_string_char_at(RuntimeValue str, RuntimeValue idx)
{
    const char *p = (const char *)0;
    uint64_t len = 0;
    if (!_rt_str_view(str, &p, &len)) return NIL_VALUE;
    /* Freestanding extern ABI: scalar args are RAW i64. */
    int64_t i = (int64_t)idx;
    if (i < 0 || (uint64_t)i >= len) return NIL_VALUE;
    /* Canonical ABI returns a 1-char RuntimeString. */
    return rt_string_new((RuntimeValue)(uintptr_t)(&p[i]), (RuntimeValue)1);
}

RuntimeValue rt_string_concat(RuntimeValue a, RuntimeValue b)
{
    const char *pa = (const char *)0, *pb = (const char *)0;
    uint64_t la = 0, lb = 0;
    int oka = _rt_str_view(a, &pa, &la);
    int okb = _rt_str_view(b, &pb, &lb);
    if (!oka && !okb) return NIL_VALUE;
    if (!oka) { pa = ""; la = 0; }
    if (!okb) { pb = ""; lb = 0; }
    if (la > 0x0FFFFFFFULL || lb > 0x0FFFFFFFULL - la) return NIL_VALUE;
    uint64_t total = la + lb;
    RuntimeString *r = (RuntimeString *)malloc(sizeof(RuntimeString) + (size_t)total + 1);
    if (!r) return NIL_VALUE;
    r->hdr.type = HEAP_STRING;
    r->hdr.size = (uint32_t)(sizeof(RuntimeString) + total + 1);
    r->len = total;
    if (la > 0) __builtin_memcpy(r->data, pa, (size_t)la);
    if (lb > 0) __builtin_memcpy(r->data + la, pb, (size_t)lb);
    r->data[total] = '\0';
    return ENCODE_PTR(r);
}

RuntimeValue rt_string_eq(RuntimeValue a, RuntimeValue b)
{
    const char *pa = (const char *)0, *pb = (const char *)0;
    uint64_t la = 0, lb = 0;
    if (!_rt_str_view(a, &pa, &la) || !_rt_str_view(b, &pb, &lb)) return ENCODE_INT(a == b ? 1 : 0);
    if (la != lb) return ENCODE_INT(0);
    for (uint64_t i = 0; i < la; i++) {
        if (pa[i] != pb[i]) return ENCODE_INT(0);
    }
    return ENCODE_INT(1);
}

RuntimeValue rt_string_data(RuntimeValue str)
{
    const char *p = (const char *)0;
    uint64_t len = 0;
    if (!_rt_str_view(str, &p, &len)) return 0;
    return (RuntimeValue)(uintptr_t)p;
}

RuntimeValue rt_string_slice(RuntimeValue str, RuntimeValue start, RuntimeValue end)
{
    const char *p = (const char *)0;
    uint64_t slen = 0;
    if (!_rt_str_view(str, &p, &slen)) return NIL_VALUE;
    int64_t a = DECODE_INT(start);
    int64_t b = DECODE_INT(end);
    if (a < 0) a = 0;
    if (b > (int64_t)slen) b = (int64_t)slen;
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
    __builtin_memcpy(r->data, p + a, len);
    r->data[len] = '\0';
    return ENCODE_PTR(r);
}

/* The compiler releases a text that a runtime function made, and counts on
 * rt_string_free to refuse one that has another holder. Whoever hands out its own
 * argument, or keeps the text it hands out, passes it through here. */
static RuntimeValue text_shared(RuntimeValue text)
{
    SimpleosHeapBlock *block = IS_HEAP(text) ? simpleos_reclaim_block(&_heap_state, DECODE_PTR(text)) : NULL;
    if (block) block->span_flags |= SIMPLEOS_HEAP_SHARED;
    return text;
}

RuntimeValue rt_value_to_string(RuntimeValue val)
{
    if (IS_INT(val)) {
        int64_t n = DECODE_INT(val);
        if (n == 0) return rt_string_from_cstr("0");
        if (n == (-9223372036854775807LL - 1))
            return rt_string_from_cstr("-9223372036854775808");
        char buf[21];
        int pos = 0;
        int neg = 0;
        uint64_t uv;
        if (n < 0) { neg = 1; uv = (uint64_t)(-n); }
        else { uv = (uint64_t)n; }
        while (uv > 0) { buf[pos++] = '0' + (char)(uv % 10); uv /= 10; }
        uint32_t len = (uint32_t)(pos + neg);
        RuntimeString *s = (RuntimeString *)malloc(sizeof(RuntimeString) + len + 1);
        if (!s) return NIL_VALUE;
        s->hdr.type = HEAP_STRING;
        s->hdr.size = (uint32_t)(sizeof(RuntimeString) + len + 1);
        s->len = len;
        int out = 0;
        if (neg) s->data[out++] = '-';
        while (pos > 0) s->data[out++] = buf[--pos];
        s->data[out] = '\0';
        return ENCODE_PTR(s);
    }
    if (IS_HEAP(val)) {
        HeapHeader *h = (HeapHeader *)DECODE_PTR(val);
        if (h && h->type == HEAP_STRING) return text_shared(val);
        if (h && h->type == HEAP_ARRAY) return rt_string_from_cstr("<array>");
        if (h && h->type == HEAP_MAP) return rt_string_from_cstr("<map>");
        return rt_string_from_cstr("<object>");
    }
    if (IS_NIL(val)) return rt_string_from_cstr("nil");
    if (IS_FLOAT(val)) return rt_string_from_cstr("<float>");
    return rt_string_from_cstr("<unknown>");
}

RuntimeValue rt_len(RuntimeValue v)
{
    if (IS_INT(v)) return 0;
    if (!IS_HEAP(v)) return 0;
    HeapHeader *h = (HeapHeader *)DECODE_PTR(v);
    if (!h) return 0;
    if (h->type == HEAP_STRING) return (RuntimeValue)((RuntimeString *)h)->len;
    if (h->type == HEAP_ARRAY) return (RuntimeValue)((RuntimeArray *)h)->len;
    if (h->type == HEAP_MAP) return (RuntimeValue)((RuntimeMap *)h)->len;
    return 0;
}

/* DECODE_INT turns a negative number into a large positive one. */
static int64_t decode_index(RuntimeValue idx) { return (int64_t)idx >> 3; }

RuntimeValue rt_index_get(RuntimeValue v, RuntimeValue idx)
{
    if (!IS_HEAP(v)) return NIL_VALUE;
    HeapHeader *h = (HeapHeader *)DECODE_PTR(v);
    if (!h) return NIL_VALUE;
    if (h->type == HEAP_STRING) {
        /* rt_string_char_at takes a RAW i64 index on this lane (Wall-6 layer-3
         * fix), but this operator entry point receives the TAGGED form
         * (rt_value_int) — the array path below already DECODEs. Decode here
         * too (mirrors the x86_64 sibling): passing the tagged value through
         * shifted every string index by 3 bits, so s[i] read out of bounds and
         * returned NIL — char_from_code's ASCII table lookup then materialized
         * "" for every char, FAT32 _parse_short_name yielded "." for every
         * dirent, and the /CLANG.ELF open scanned zero entries (NotFound). */
        if (!IS_INT(idx)) return NIL_VALUE;
        int64_t i = decode_index(idx);
        if (i < 0) i += (int64_t)((RuntimeString *)h)->len;
        return rt_string_char_at(v, (RuntimeValue)i);
    }
    if (h->type == HEAP_ARRAY) {
        int64_t i = decode_index(idx);
        RuntimeArray *a = (RuntimeArray *)h;
        if (i < 0) i += (int64_t)a->len;
        if (i < 0 || (uint64_t)i >= a->len) return NIL_VALUE;
        return a->items[i];
    }
    if (h->type == HEAP_MAP) return rt_map_get(v, idx);
    return NIL_VALUE;
}

RuntimeValue rt_index_set(RuntimeValue v, RuntimeValue idx, RuntimeValue val)
{
    if (!IS_HEAP(v)) return NIL_VALUE;
    HeapHeader *h = (HeapHeader *)DECODE_PTR(v);
    if (!h) return NIL_VALUE;
    if (h->type == HEAP_ARRAY) {
        int64_t i = decode_index(idx);
        RuntimeArray *a = (RuntimeArray *)h;
        if (i < 0) i += (int64_t)a->len;
        if (i < 0 || (uint64_t)i >= a->len) return NIL_VALUE;
        a->items[i] = val;
        return val;
    }
    if (h->type == HEAP_MAP) {
        rt_map_set(v, idx, val);
        return val;
    }
    return NIL_VALUE;
}

/* Prints a text given as a tagged value. */
static void print_text_value(RuntimeValue str)
{
    if (IS_HEAP(str)) {
        RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
        if (s && s->hdr.type == HEAP_STRING && s->len < 0x100000) {
            for (uint32_t i = 0; i < s->len; i++) serial_putchar(s->data[i]);
            return;
        }
    }
    if (str != 0) {
        RuntimeString *s = (RuntimeString *)(uintptr_t)str;
        if (s->hdr.type == HEAP_STRING && s->len < 0x100000) {
            for (uint32_t i = 0; i < s->len; i++) serial_putchar(s->data[i]);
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

void rt_print_int(RuntimeValue val) { serial_put_dec(DECODE_INT(val)); }
void rt_println_int(RuntimeValue val) { serial_put_dec(DECODE_INT(val)); serial_putchar('\r'); serial_putchar('\n'); }
void rt_print_char(RuntimeValue val) { serial_putchar((char)DECODE_INT(val)); }

static size_t arm64_nonce_runtime_line_length(RuntimeValue value, uint8_t slot[118])
{
    if (!IS_HEAP(value)) return 0;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(value);
    if (!a || a->hdr.type != HEAP_ARRAY || a->len > 118U) return 0;
    size_t slot_len = (size_t)a->len;
    for (size_t i = 0; i < slot_len; i++) slot[i] = (uint8_t)DECODE_INT(a->items[i]);
    return arm64_nonce_slot_line_length(slot, slot_len);
}

RuntimeValue rt_qemu_nonce_echo_bytes(RuntimeValue value)
{
    uint8_t slot[118];
    size_t line_len = arm64_nonce_runtime_line_length(value, slot);
    if (line_len == 0U) return 0;
    for (size_t i = 0; i < line_len; i++) serial_putchar((char)slot[i]);
    return 1;
}
void rt_print_hex(RuntimeValue val) { serial_put_hex((uint64_t)DECODE_INT(val)); }
void rt_print_bool(RuntimeValue val) { if (DECODE_INT(val)) serial_puts("true"); else serial_puts("false"); }
void rt_println_bool(RuntimeValue val) { rt_print_bool(val); serial_putchar('\r'); serial_putchar('\n'); }

RuntimeValue rt_print(RuntimeValue val)
{
    if (IS_HEAP(val)) {
        HeapHeader *h = (HeapHeader *)DECODE_PTR(val);
        if (h && h->type == HEAP_STRING) {
            RuntimeString *s = (RuntimeString *)h;
            for (uint32_t i = 0; i < s->len; i++) serial_putchar(s->data[i]);
        } else {
            serial_puts("<object>");
        }
    } else if (IS_NIL(val)) {
        serial_puts("nil");
    } else if (IS_INT(val)) {
#if defined(__aarch64__)
        if (!_rt_is_non_string_heap_obj(val) && _arm64_is_mapped_cstr_ptr((uintptr_t)val)) {
            serial_puts((const char *)(uintptr_t)val);
            return NIL_VALUE;
        }
#endif
        serial_put_dec(DECODE_INT(val));
    } else {
        serial_puts("<value>");
    }
    return NIL_VALUE;
}

RuntimeValue rt_println(RuntimeValue val)
{
    rt_print(val);
    serial_putchar('\r');
    serial_putchar('\n');
    return NIL_VALUE;
}

void rt_framebuffer_copy(RuntimeValue dst, RuntimeValue src, RuntimeValue count)
{
    if (!IS_HEAP(dst) || !IS_HEAP(src)) return;
    uint8_t *d = (uint8_t *)DECODE_PTR(dst);
    const uint8_t *s = (const uint8_t *)DECODE_PTR(src);
    int64_t n = DECODE_INT(count);
    if (n <= 0) return;
    for (int64_t i = 0; i < n; i++) d[i] = s[i];
}

void rt_framebuffer_write(RuntimeValue addr, RuntimeValue offset, RuntimeValue val)
{
    if (!IS_HEAP(addr)) return;
    uint8_t *base = (uint8_t *)DECODE_PTR(addr);
    int64_t off = DECODE_INT(offset);
    int64_t v = DECODE_INT(val);
    base[off] = (uint8_t)v;
}

/* ---- rt_volatile_* (volatile MMIO access) + barriers ----
 * externs are `rt_volatile_*(addr: i64, value: i64)` — RAW machine i64 at the FFI
 * boundary (NOT tagged RuntimeValue), matching x86_64/boot/rt_extras.c. */
RuntimeValue rt_volatile_read_u8(RuntimeValue addr) {
    return (RuntimeValue)(uint64_t)*(volatile uint8_t *)(uintptr_t)(uint64_t)addr;
}
RuntimeValue rt_volatile_read_u16(RuntimeValue addr) {
    return (RuntimeValue)(uint64_t)*(volatile uint16_t *)(uintptr_t)(uint64_t)addr;
}
RuntimeValue rt_volatile_read_u32(RuntimeValue addr) {
    return (RuntimeValue)(uint64_t)*(volatile uint32_t *)(uintptr_t)(uint64_t)addr;
}
RuntimeValue rt_volatile_read_u64(RuntimeValue addr) {
    return (RuntimeValue)*(volatile uint64_t *)(uintptr_t)(uint64_t)addr;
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
RuntimeValue rt_volatile_write_u64(RuntimeValue addr, RuntimeValue val) {
    *(volatile uint64_t *)(uintptr_t)(uint64_t)addr = (uint64_t)val;
    return NIL_VALUE;
}
/* arm64 has a weak memory model — real DMB, not a no-op. */
RuntimeValue rt_load_barrier(void) {
    __asm__ volatile("dmb ld" ::: "memory");
    return NIL_VALUE;
}
RuntimeValue rt_store_barrier(void) {
    __asm__ volatile("dmb st" ::: "memory");
    return NIL_VALUE;
}

/* ===================================================================
 * Slice 2: portable runtime-ABI symbols.
 * Bodies sourced from the x86_64 boot stubs and the riscv64
 * freestanding runtime (same tagged-RuntimeValue model as this file);
 * hosted-runtime variants (runtime_native.c) were adapted to the
 * baremetal RuntimeString/RuntimeArray model below.
 * =================================================================== */

/* Forward decls for array and wide-int helpers defined later in this file. */
RuntimeValue rt_array_new_with_cap(RuntimeValue cap_val);
RuntimeValue rt_array_get(RuntimeValue arr, RuntimeValue idx);
RuntimeValue rt_array_set(RuntimeValue arr, RuntimeValue idx, RuntimeValue val);
RuntimeValue rt_value_int(RuntimeValue value);
RuntimeValue rt_value_u64(RuntimeValue bits);
RuntimeValue rt_value_as_u64(RuntimeValue value);
RuntimeValue rt_value_unbox_int(RuntimeValue value);
static int _rt_str_view(RuntimeValue v, const char **out_p, uint64_t *out_len);

RuntimeValue rt_string_concat(RuntimeValue a, RuntimeValue b);

#define HEAP_WIDE_INT  20
#define HEAP_WIDE_UINT 21
typedef struct { HeapHeader hdr; int64_t value; } RuntimeWideInt;
typedef struct { HeapHeader hdr; uint64_t value; } RuntimeWideUInt;

static int _rt_is_non_numeric_heap(RuntimeValue v)
{
    if (!IS_HEAP(v)) return 0;
    HeapHeader *h = (HeapHeader *)DECODE_PTR(v);
    if (!h) return 0;
    return h->type != HEAP_WIDE_INT && h->type != HEAP_WIDE_UINT;
}

/* --- float bit reinterpret & boxing (masked TAG_FLOAT = (bits & ~7ULL) | 2,
 * matching LLVM codegen box_float and value_runtime_owner.c any_box_f64) --- */
RuntimeValue rt_value_float(double value)
{
    uint64_t bits;
    __builtin_memcpy(&bits, &value, sizeof(bits));
    return (RuntimeValue)((bits & ~TAG_MASK) | TAG_FLOAT);
}
double rt_value_as_float(RuntimeValue value)
{
    if (IS_FLOAT(value)) {
        uint64_t bits = (uint64_t)value & ~TAG_MASK;
        double result;
        __builtin_memcpy(&result, &bits, sizeof(result));
        return result;
    }
    if (IS_INT(value)) {
        return (double)((int64_t)value >> 3);
    }
    if (IS_HEAP(value)) {
        HeapHeader *h = (HeapHeader *)DECODE_PTR(value);
        if (h && h->type == HEAP_WIDE_INT) return (double)((RuntimeWideInt *)h)->value;
        if (h && h->type == HEAP_WIDE_UINT) return (double)((RuntimeWideUInt *)h)->value;
        return 0.0;
    }
    if (value == TRUE_VALUE) return 1.0;
    return 0.0;
}
RuntimeValue f32_from_bits(RuntimeValue bits)
{
    uint32_t fbits = (uint32_t)(rt_value_as_u64(bits) & 0xFFFFFFFFULL);
    float fval;
    __builtin_memcpy(&fval, &fbits, sizeof(fval));
    return rt_value_float((double)fval);
}
RuntimeValue f32_to_bits(RuntimeValue val)
{
    double dval = rt_value_as_float(val);
    float fval = (float)dval;
    uint32_t fbits;
    __builtin_memcpy(&fbits, &fval, sizeof(fbits));
    return ENCODE_INT((int64_t)fbits);
}
RuntimeValue f64_from_bits(RuntimeValue bits)
{
    uint64_t fbits = (uint64_t)rt_value_as_u64(bits);
    return (RuntimeValue)((fbits & ~TAG_MASK) | TAG_FLOAT);
}
RuntimeValue f64_to_bits(RuntimeValue val)
{
    uint64_t fbits;
    if (IS_FLOAT(val)) {
        fbits = (uint64_t)val & ~TAG_MASK;
    } else {
        double dval = rt_value_as_float(val);
        __builtin_memcpy(&fbits, &dval, sizeof(fbits));
    }
    return rt_value_u64((RuntimeValue)fbits);
}

/* --- any-add (from x86_64 baremetal_stubs.c) --- */
int64_t rt_any_add(int64_t left, int64_t right)
{
    /* BUGFIX (freestanding_text_concat_chain_drops_operands_2026-08-05):
     * see the x86_64 baremetal_stubs.c sibling for the full writeup -- this
     * copy inherited the same raw-`left + right` bug, which silently drops
     * data on a 3+ operand `text` `+` chain whose middle operand(s)
     * type-infer as ANY (e.g. a `.substring().trim()` chain with no
     * explicit `text` annotation). Mirror src/runtime/runtime_native.c and
     * src/runtime/simple_core/core_string.spl: dispatch to string
     * concatenation whenever either operand is a non-numeric heap value. */
    if (_rt_is_non_numeric_heap(left) || _rt_is_non_numeric_heap(right)) {
        return rt_string_concat(left, right);
    }
    if (IS_FLOAT(left) || IS_FLOAT(right)) {
        return (int64_t)rt_value_float(rt_value_as_float(left) + rt_value_as_float(right));
    }
    if (IS_HEAP(left) || IS_HEAP(right)) {
        int64_t l = (IS_INT(left) || IS_HEAP(left) || left == TRUE_VALUE || left == FALSE_VALUE)
            ? (int64_t)rt_value_unbox_int(left) : 0;
        int64_t r = (IS_INT(right) || IS_HEAP(right) || right == TRUE_VALUE || right == FALSE_VALUE)
            ? (int64_t)rt_value_unbox_int(right) : 0;
        return (int64_t)rt_value_int((RuntimeValue)((uint64_t)l + (uint64_t)r));
    }
    return left + right;
}

/* --- for-loop iterable passthrough (from riscv64 freestanding_runtime.c) --- */
RuntimeValue rt_for_iterable(RuntimeValue collection)
{
    return collection;
}

/* --- process / time --- */
/* Single-process boot path: the fs-exec entry runs as the sole kernel-origin
 * task, so pid 1 is the honest current pid here. */
RuntimeValue rt_getpid(void) { return ENCODE_INT(1); }
/* Microseconds from the ARM generic timer (CNTVCT_EL0 / CNTFRQ_EL0). CNTVCT is
 * confirmed readable in this boot path (see rt_arm64_harden_canary_value). No
 * RTC is wired on this baremetal target, so this is monotonic uptime-since-boot,
 * not a Unix epoch — the honest best available without an RTC. The split
 * quotient/remainder scaling avoids u64 overflow on (cntvct * 1e6). */
RuntimeValue rt_time_now_unix_micros(void)
{
    uint64_t cntvct = 0;
    uint64_t cntfrq = 0;
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(cntvct));
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(cntfrq));
    if (cntfrq == 0) {  /* standing still, it would switch off every deadline */
        serial_puts("FATAL: this machine has no clock with a known frequency\r\n");
        for (;;) __asm__ volatile("wfe");
    }
    uint64_t micros = (cntvct / cntfrq) * 1000000ULL
                    + ((cntvct % cntfrq) * 1000000ULL) / cntfrq;
    return (RuntimeValue)micros;  /* raw, like every -> i64 result */
}

/* --- value-as-int (from x86_64 rt_extras.c) --- */
RuntimeValue rt_value_as_int(RuntimeValue v)
{
    if (IS_INT(v)) return DECODE_INT(v);
    return 0;
}

/* --- text hashing: FNV-1a over the string bytes (adapted to RuntimeString) --- */
RuntimeValue rt_hash_text(RuntimeValue str)
{
    if (!IS_HEAP(str)) return ENCODE_INT(0);
    HeapHeader *h = (HeapHeader *)DECODE_PTR(str);
    if (!h || h->type != HEAP_STRING) return ENCODE_INT(0);
    RuntimeString *s = (RuntimeString *)h;
    uint64_t hash = 1469598103934665603ULL; /* FNV offset basis */
    for (uint32_t i = 0; i < s->len; i++) {
        hash ^= (uint64_t)(uint8_t)s->data[i];
        hash *= 1099511628211ULL; /* FNV prime */
    }
    return ENCODE_INT((int64_t)(hash & 0x7FFFFFFFFFFFFFFFULL));
}

/* --- string char code (adapted from riscv64 freestanding_runtime.c) --- */
RuntimeValue rt_string_char_code_at(RuntimeValue value, RuntimeValue index_value)
{
    if (!IS_HEAP(value)) return (RuntimeValue)(-1);
    HeapHeader *h = (HeapHeader *)DECODE_PTR(value);
    if (!h || h->type != HEAP_STRING) return (RuntimeValue)(-1);
    RuntimeString *s = (RuntimeString *)h;
    /* Raw-i64 arg per the freestanding extern ABI (see rt_string_char_at). */
    int64_t index = (int64_t)index_value;
    if (index < 0) index = (int64_t)s->len + index;
    if (index < 0 || (uint64_t)index >= s->len) return (RuntimeValue)(-1);
    /* RAW return per the same ABI — the x86_64 sibling returns
     * (RuntimeValue)(uint8_t)s->data[i]. ENCODE_INT here tagged the code
     * (byte<<3), so every compiled caller's range check on the result (e.g.
     * _lower_text's `code >= 0x41 and code <= 0x5A`) compared 536..720
     * against 65..90 and NEVER fired: _lower_text returned its input
     * unchanged, and the /CLANG.ELF directory lookup compared "CLANG.ELF"
     * against lowercased dirent names (mt-scan: entries=6 all correct,
     * found=err — Wall 8 layer 2, run-20260925_220619). */
    return (RuntimeValue)(uint8_t)s->data[index];
}

/* --- bytes <-> text. arrays here are RuntimeArray of ENCODE_INT(byte). --- */
RuntimeValue rt_bytes_from_raw(RuntimeValue ptr, RuntimeValue len)
{
    uint8_t *p = (uint8_t *)(uintptr_t)DECODE_INT(ptr);
    int64_t n = DECODE_INT(len);
    if (!p || n <= 0) return rt_array_new((RuntimeValue)0);
    RuntimeValue arr = rt_array_new((RuntimeValue)n);
    for (int64_t i = 0; i < n; i++) {
        arr = rt_array_push(arr, ENCODE_INT((int64_t)p[i]));
    }
    return arr;
}

RuntimeValue rt_bytes_to_text(RuntimeValue arr_rv)
{
    if (!IS_HEAP(arr_rv)) return rt_string_from_cstr("");
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr_rv);
    if (!a || a->hdr.type != HEAP_ARRAY || a->len == 0) return rt_string_from_cstr("");
    RuntimeString *s = (RuntimeString *)malloc(sizeof(RuntimeString) + a->len + 1);
    if (!s) return NIL_VALUE;
    s->hdr.type = HEAP_STRING;
    s->hdr.size = (uint32_t)(sizeof(RuntimeString) + a->len + 1);
    s->len = a->len;
    for (uint32_t i = 0; i < a->len; i++) {
        s->data[i] = (char)(int64_t)DECODE_INT(a->items[i]);
    }
    s->data[a->len] = '\0';
    return ENCODE_PTR(s);
}

/* bytes_to_string is the same conversion as rt_bytes_to_text */
RuntimeValue bytes_to_string(RuntimeValue arr_rv)
{
    return rt_bytes_to_text(arr_rv);
}

/* --- typed array helpers --- */
RuntimeValue rt_array_new_with_cap_u64(RuntimeValue cap)
{
    return rt_array_new_with_cap(cap);
}

/* [text] arrays share the generic RuntimeArray storage of tagged values. */
RuntimeValue rt_array_get_text(RuntimeValue arr, RuntimeValue idx)
{
    return rt_array_get(arr, idx);
}
RuntimeValue rt_array_set_text(RuntimeValue arr, RuntimeValue idx, RuntimeValue val)
{
    rt_array_set(arr, idx, val);
    return TRUE_VALUE;
}
/* data_ptr -> address of the first element slot in the RuntimeArray. */
RuntimeValue rt_array_data_ptr_text(RuntimeValue arr)
{
    if (!IS_HEAP(arr)) return ENCODE_INT(0);
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!a || a->hdr.type != HEAP_ARRAY) return ENCODE_INT(0);
    return ENCODE_INT((int64_t)(uintptr_t)a->items);
}
RuntimeValue rt_array_set_len_known_text(RuntimeValue arr, RuntimeValue len)
{
    if (!IS_HEAP(arr)) return FALSE_VALUE;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!a || a->hdr.type != HEAP_ARRAY) return FALSE_VALUE;
    int64_t n = (int64_t)len;
    if (n < 0 || (uint64_t)n > a->cap) return FALSE_VALUE;
    a->len = (uint32_t)n;
    return TRUE_VALUE;
}

/* typed-words accessors over the generic RuntimeArray (values stored tagged). */
static inline uint32_t _arm64_unbox_pixel(RuntimeValue slot);

RuntimeValue rt_typed_words_u32_at(RuntimeValue arr, RuntimeValue idx)
{
    if (!IS_HEAP(arr)) return 0;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!arm64_heap_contains(a, sizeof(RuntimeArray)) || a->hdr.type != HEAP_ARRAY || !_arm64_arr_has_items(a)) return 0;
    int64_t i = (int64_t)idx;
    if (i < 0) i += (int64_t)a->len;
    if (i < 0 || (uint64_t)i >= (uint64_t)a->len) return 0;
    return (RuntimeValue)(uint64_t)_arm64_unbox_pixel(a->items[i]);
}
RuntimeValue rt_typed_words_u32_set(RuntimeValue arr, RuntimeValue idx, RuntimeValue val)
{
    if (!IS_HEAP(arr)) return 0;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!arm64_heap_contains(a, sizeof(RuntimeArray)) || a->hdr.type != HEAP_ARRAY || !_arm64_arr_has_items(a)) return 0;
    int64_t i = (int64_t)idx;
    if (i < 0) i += (int64_t)a->len;
    if (i < 0 || (uint64_t)i >= (uint64_t)a->len) return 0;
    a->items[i] = ENCODE_INT((uint32_t)val);
    return 1;
}
RuntimeValue rt_typed_words_u64_at(RuntimeValue arr, RuntimeValue idx)
{
    if (!IS_HEAP(arr)) return 0;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!arm64_heap_contains(a, sizeof(RuntimeArray)) || a->hdr.type != HEAP_ARRAY || !_arm64_arr_has_items(a)) return 0;
    int64_t i = (int64_t)idx;
    if (i < 0) i += (int64_t)a->len;
    if (i < 0 || (uint64_t)i >= (uint64_t)a->len) return 0;
    return rt_value_as_u64(a->items[i]);
}
/* FAM push-return ABI (Target::array_push_returns_header): the typed pushes
 * return the possibly realloc-moved array header, exactly like rt_array_push,
 * so compiled push loops can rebind the post-grow value. The canonical hosted
 * runtime keeps the bool-success, stable-header ABI instead. */
RuntimeValue rt_typed_words_u64_push(RuntimeValue arr, int64_t val)
{
    return rt_array_push(arr, rt_value_u64(val));
}
int8_t rt_typed_words_u64_set(RuntimeValue arr, int64_t idx, int64_t val)
{
    if (!IS_HEAP(arr)) return 0;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!arm64_heap_contains(a, sizeof(RuntimeArray)) || a->hdr.type != HEAP_ARRAY || !_arm64_arr_has_items(a)) return 0;
    int64_t i = idx;
    if (i < 0) i += (int64_t)a->len;
    if (i < 0 || (uint64_t)i >= (uint64_t)a->len) return 0;
    a->items[i] = rt_value_u64(val);
    return 1;
}
RuntimeValue rt_array_new_with_cap_f64(int64_t cap)
{
    return rt_array_new_with_cap((RuntimeValue)cap);
}
double rt_typed_f64_at(RuntimeValue arr, int64_t idx)
{
    if (!IS_HEAP(arr)) return 0.0;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!a || a->hdr.type != HEAP_ARRAY || !_arm64_arr_has_items(a)) return 0.0;
    if (idx < 0) idx += (int64_t)a->len;
    if (idx < 0 || (uint64_t)idx >= a->len) return 0.0;
    return rt_value_as_float(a->items[idx]);
}
int8_t rt_typed_f64_set(RuntimeValue arr, int64_t idx, double value)
{
    if (!IS_HEAP(arr)) return 0;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!a || a->hdr.type != HEAP_ARRAY || !_arm64_arr_has_items(a)) return 0;
    if (idx < 0) idx += (int64_t)a->len;
    if (idx < 0 || (uint64_t)idx >= a->len) return 0;
    a->items[idx] = rt_value_float(value);
    return 1;
}
int8_t rt_typed_f64_push(RuntimeValue arr, double value)
{
    if (!IS_HEAP(arr)) return 0;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!a || a->hdr.type != HEAP_ARRAY) return 0;
    (void)rt_array_push(arr, rt_value_float(value));
    return 1;
}

/* --- interpreter call bridge: not reachable on the native boot path. --- */
RuntimeValue rt_interp_call(RuntimeValue a, RuntimeValue b, RuntimeValue c,
                            RuntimeValue d, RuntimeValue e, RuntimeValue f,
                            RuntimeValue g, RuntimeValue h)
{
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h;
    return NIL_VALUE;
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
    if ((uint64_t)raw >= 0x0001000000000000ULL) return 0;   /* negative tagged int / non-canonical */
#if defined(__aarch64__)
    if ((uint64_t)raw < 0x40000000ULL || (uint64_t)raw >= 0xC0000000ULL) return 0;
#endif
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

/* Array nesting past this limit, including a cycle, compares unequal. Enum
 * payloads loop instead: a long equal enum chain is equal and uses no stack. */
#define ARM_EQ_MAX_DEPTH 256
static RuntimeValue arm_native_eq(RuntimeValue a, RuntimeValue b, int depth)
{
again:
    if (a == b) return 1;
    if (depth >= ARM_EQ_MAX_DEPTH) return 0;
    if (IS_HEAP(a) && IS_HEAP(b)) {
        HeapHeader *ha = (HeapHeader *)DECODE_PTR(a);
        HeapHeader *hb = (HeapHeader *)DECODE_PTR(b);
        if (ha && hb && ha->type == HEAP_STRING && hb->type == HEAP_STRING) {
            RuntimeString *sa = (RuntimeString *)ha;
            RuntimeString *sb = (RuntimeString *)hb;
            if (sa->len != sb->len) return 0;
            for (uint32_t i = 0; i < sa->len; i++) {
                if (sa->data[i] != sb->data[i]) return 0;
            }
            return 1;
        }
        if (ha && hb && ha->type == HEAP_ENUM && hb->type == HEAP_ENUM) {
            RuntimeEnum *ea = (RuntimeEnum *)ha;
            RuntimeEnum *eb = (RuntimeEnum *)hb;
            if (ea->enum_id != eb->enum_id || ea->discriminant != eb->discriminant) return 0;
            a = ea->payload;
            b = eb->payload;
            goto again;
        }
        if (ha && hb && ha->type == HEAP_ARRAY && hb->type == HEAP_ARRAY) {
            RuntimeArray *aa = (RuntimeArray *)ha;
            RuntimeArray *ab = (RuntimeArray *)hb;
            if (aa->len != ab->len) return 0;
            if (aa->len > 0 && (!_arm64_arr_has_items(aa) || !_arm64_arr_has_items(ab))) return 0;
            for (uint64_t i = 0; i < aa->len; i++) {
                if (!arm_native_eq(aa->items[i], ab->items[i], depth + 1)) return 0;
            }
            return 1;
        }
        if (ha && hb && ha->type == HEAP_WIDE_INT && hb->type == HEAP_WIDE_INT)
            return ((RuntimeWideInt *)ha)->value == ((RuntimeWideInt *)hb)->value;
        if (ha && hb && ha->type == HEAP_WIDE_UINT && hb->type == HEAP_WIDE_UINT)
            return ((RuntimeWideUInt *)ha)->value == ((RuntimeWideUInt *)hb)->value;
        return 0;
    }
    {
        int mixed = rt_native_eq_mixed_text(a, b);
        if (mixed >= 0) return (RuntimeValue)mixed;
    }
    return 0;
}

RuntimeValue rt_native_eq(RuntimeValue a, RuntimeValue b) { return arm_native_eq(a, b, 0); }

RuntimeValue rt_native_neq(RuntimeValue a, RuntimeValue b)
{
    return rt_native_eq(a, b) ? 0 : 1;
}

/* Bug (2026-08-11): freestanding text ORDERING (`<`/`>`/sort) against a RAW
 * literal. rt_native_cmp below required BOTH operands IS_HEAP before doing a
 * content compare of text; a heap string vs a raw untagged char* literal
 * (e.g. `""` from emit_bootstrap_str_const) fell through to the raw signed
 * word compare at the bottom, so ordering against a literal reflected
 * malloc address, not content -- same class of defect this lane's
 * rt_native_eq already got fixed for (see the comment above it), just never
 * ported to ordering. Same conservative safety rules as that fix: raw is
 * only dereferenced when the OTHER side is a proven HEAP_STRING, guarded by
 * the 0x10000 floor, scan bounded by the heap string's own length.
 *
 * Selfcheck: src/runtime/test/rt_text_cmp_any_heap_vs_raw_selfcheck.c
 */
static int rt_text_cmp_heap_vs_raw(RuntimeString *s, RuntimeValue raw, int *ok)
{
    const char *p;
    uint32_t i;
    *ok = 0;
    if ((uint64_t)raw < 0x10000ULL) return 0;               /* nil / bool / small int */
    if ((uint64_t)raw >= 0x0001000000000000ULL) return 0;   /* negative tagged int / non-canonical */
#if defined(__aarch64__)
    if ((uint64_t)raw < 0x40000000ULL || (uint64_t)raw >= 0xC0000000ULL) return 0;
#endif
    if (((uint64_t)raw & TAG_MASK) == TAG_HEAP) return 0;   /* not a raw pointer */
    p = (const char *)(uintptr_t)raw;
    for (i = 0; i < s->len; i++) {
        unsigned char sc = (unsigned char)s->data[i];
        unsigned char pc = (unsigned char)p[i];
        if (pc == '\0') { *ok = 1; return 1; }               /* raw ends first -> s greater */
        if (sc != pc) { *ok = 1; return sc < pc ? -1 : 1; }
    }
    *ok = 1;
    return p[s->len] == '\0' ? 0 : -1;                       /* equal length, or raw has more */
}

/* Three-way ordering for erased operands emitted by the pure-Simple
 * Cranelift lane. Integer tagging is an order-preserving left shift, so a
 * signed word comparison is correct for raw and tagged integers. Heap strings
 * require byte-wise lexical ordering, matching the hosted runtime owner. */
RuntimeValue rt_native_cmp(RuntimeValue left, RuntimeValue right)
{
    if (left == right) return (RuntimeValue)0;
    if (IS_HEAP(left) && IS_HEAP(right)) {
        HeapHeader *left_header = (HeapHeader *)DECODE_PTR(left);
        HeapHeader *right_header = (HeapHeader *)DECODE_PTR(right);
        if (left_header && right_header &&
            left_header->type == HEAP_STRING && right_header->type == HEAP_STRING) {
            RuntimeString *left_string = (RuntimeString *)left_header;
            RuntimeString *right_string = (RuntimeString *)right_header;
            uint32_t count = left_string->len < right_string->len
                ? left_string->len : right_string->len;
            for (uint32_t i = 0; i < count; i++) {
                unsigned char left_byte = (unsigned char)left_string->data[i];
                unsigned char right_byte = (unsigned char)right_string->data[i];
                if (left_byte != right_byte)
                    return (RuntimeValue)(left_byte < right_byte ? -1 : 1);
            }
            if (left_string->len == right_string->len) return (RuntimeValue)0;
            return (RuntimeValue)(left_string->len < right_string->len ? -1 : 1);
        }
    }
    if (IS_HEAP(left)) {
        HeapHeader *hl = (HeapHeader *)DECODE_PTR(left);
        if (hl && hl->type == HEAP_STRING) {
            int ok;
            int r = rt_text_cmp_heap_vs_raw((RuntimeString *)hl, right, &ok);
            if (ok) return (RuntimeValue)r;
        }
    }
    if (IS_HEAP(right)) {
        HeapHeader *hr = (HeapHeader *)DECODE_PTR(right);
        if (hr && hr->type == HEAP_STRING) {
            int ok;
            int r = rt_text_cmp_heap_vs_raw((RuntimeString *)hr, left, &ok);
            if (ok) return (RuntimeValue)(-r);
        }
    }
    return (RuntimeValue)((int64_t)left < (int64_t)right ? -1 : 1);
}

#define ECAM_BASE 0x4010000000ULL
#define MAX_PCI_CACHED 32

static struct {
    uint8_t bus, dev, func;
    uint16_t vendor, devid;
    uint8_t cls, sub, progif, htype, irq;
    uint32_t bar0;
} _pci_cache[MAX_PCI_CACHED];
static int _pci_cache_count = -1;

static void _pci_scan(void)
{
    _pci_cache_count = 0;
    for (int dev = 0; dev < 32 && _pci_cache_count < MAX_PCI_CACHED; dev++) {
        volatile uint32_t *cfg = (volatile uint32_t *)(ECAM_BASE + ((uint64_t)dev << 15));
        uint32_t reg0 = cfg[0];
        uint16_t vendor = (uint16_t)(reg0 & 0xFFFF);
        uint16_t devid_val = (uint16_t)(reg0 >> 16);
        if (vendor == 0xFFFF || vendor == 0) continue;
        uint32_t class_reg = cfg[2];
        uint32_t hdr_reg = cfg[3];
        uint32_t irq_reg = cfg[15]; /* offset 0x3C */
        uint32_t bar0_reg = cfg[4]; /* offset 0x10 */
        int i = _pci_cache_count++;
        _pci_cache[i].bus = 0;
        _pci_cache[i].dev = (uint8_t)dev;
        _pci_cache[i].func = 0;
        _pci_cache[i].vendor = vendor;
        _pci_cache[i].devid = devid_val;
        _pci_cache[i].cls = (uint8_t)(class_reg >> 24);
        _pci_cache[i].sub = (uint8_t)(class_reg >> 16);
        _pci_cache[i].progif = (uint8_t)(class_reg >> 8);
        _pci_cache[i].htype = (uint8_t)(hdr_reg >> 16);
        _pci_cache[i].irq = (uint8_t)(irq_reg & 0xFF);
        _pci_cache[i].bar0 = bar0_reg & 0xFFFFFFF0;
    }
}

int64_t _pci_enumerate(uint64_t mode, uint64_t index, uint64_t buf_addr)
{
    if (_pci_cache_count < 0) _pci_scan();

    if (mode == 0) return (int64_t)_pci_cache_count;
    if (mode == 1) {
        if (index >= (uint64_t)_pci_cache_count) return -22;
        uint8_t *buf = (uint8_t *)(uintptr_t)buf_addr;
        int i = (int)index;
        buf[0] = _pci_cache[i].bus;
        buf[1] = _pci_cache[i].dev;
        buf[2] = _pci_cache[i].func;
        buf[3] = 0;
        *(uint16_t *)(buf + 4) = _pci_cache[i].vendor;
        *(uint16_t *)(buf + 6) = _pci_cache[i].devid;
        buf[8] = _pci_cache[i].cls;
        buf[9] = _pci_cache[i].sub;
        buf[10] = _pci_cache[i].progif;
        buf[11] = _pci_cache[i].htype;
        buf[12] = _pci_cache[i].irq;
        return 0;
    }
    if (mode == 2) {
        if (index >= (uint64_t)_pci_cache_count) return -22;
        int i = (int)index;
        return (int64_t)(
            ((uint64_t)_pci_cache[i].bus) |
            ((uint64_t)_pci_cache[i].dev << 8) |
            ((uint64_t)_pci_cache[i].func << 16) |
            ((uint64_t)_pci_cache[i].cls << 24) |
            ((uint64_t)_pci_cache[i].sub << 32) |
            ((uint64_t)_pci_cache[i].vendor << 40)
        );
    }
    if (mode == 3) {
        if (index >= (uint64_t)_pci_cache_count) return -22;
        int i = (int)index;
        return (int64_t)(
            ((uint64_t)_pci_cache[i].devid) |
            ((uint64_t)_pci_cache[i].progif << 16) |
            ((uint64_t)_pci_cache[i].irq << 24)
        );
    }
    if (mode == 4) {
        if (index >= (uint64_t)_pci_cache_count) return -22;
        int i = (int)index;
        switch ((int)buf_addr) {
            case 0: return (int64_t)_pci_cache[i].bus;
            case 1: return (int64_t)_pci_cache[i].dev;
            case 2: return (int64_t)_pci_cache[i].func;
            case 3: return (int64_t)_pci_cache[i].cls;
            case 4: return (int64_t)_pci_cache[i].sub;
            case 5: return (int64_t)_pci_cache[i].vendor;
            case 6: return (int64_t)_pci_cache[i].devid;
            case 7: return (int64_t)_pci_cache[i].irq;
            default: return -22;
        }
    }
    if (mode == 5) {
        if (index >= (uint64_t)_pci_cache_count) return -22;
        return (int64_t)_pci_cache[(int)index].bar0;
    }
    return -38;
}

typedef int64_t (*arm64_syscall_shim_fn)(uint64_t, uint64_t, uint64_t,
                                         uint64_t, uint64_t, uint64_t);
extern int64_t spl_handle_net_socket(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_handle_net_bind(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_handle_net_listen(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_handle_net_connect(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_handle_net_accept(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_handle_net_send_to(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_handle_net_recv_from(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_handle_ipc_send(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_handle_ipc_recv(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_handle_ipc_create_port(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_handle_file_open(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_handle_file_read(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_handle_file_write(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_handle_file_close(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_handle_file_stat(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_handle_lseek(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_handle_fcntl(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_handle_file_sync(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_handle_server_startup_evidence_consume_v1(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_shim_file_capability_check(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_shim_file_path_authorize(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_arm64_net_socket_direct(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_arm64_net_bind_direct(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_arm64_net_listen_direct(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_arm64_net_connect_direct(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_arm64_net_accept_direct(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_arm64_net_send_direct(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_arm64_net_recv_direct(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_arm64_net_close_direct(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_shim_net_capability_check(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t spl_syscall_admit(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) __attribute__((weak));
extern int64_t rt_arm64_virtio_net_ready(void);

static int64_t arm64_dispatch_optional_shim(arm64_syscall_shim_fn shim,
                                            uint64_t a0, uint64_t a1,
                                            uint64_t a2, uint64_t a3,
                                            uint64_t a4)
{
    if (!shim) return -38; /* ENOSYS: entry closure did not link the owner. */
    return shim(a0, a1, a2, a3, a4, 0);
}

/* Anonymous mmap for the ring-3 payload (defined with the user-AS helpers). */
static int64_t arm64_user_mmap(uint64_t len);

/* EL0 file-syscall C handlers (defined with the user-copy helpers below).
 * Routed directly (not through the Simple strong shims, which park the
 * guest after a syscall — run-20260926_045921). */
static int64_t arm64_svc_file_open(uint64_t, uint64_t, uint64_t);
static int64_t arm64_svc_file_read(uint64_t, uint64_t, uint64_t);
static int64_t arm64_svc_file_write(uint64_t, uint64_t, uint64_t);
static int64_t arm64_svc_file_close(uint64_t);
static int64_t arm64_svc_file_sync(uint64_t);
static int64_t arm64_svc_file_stat(uint64_t, uint64_t, uint64_t, uint64_t);
static int64_t arm64_svc_clock_gettime(uint64_t, uint64_t);
static int64_t arm64_svc_file_lseek(uint64_t, uint64_t, uint64_t);
static int64_t arm64_svc_file_fcntl(uint64_t, uint64_t, uint64_t);
static int64_t arm64_svc_file_unlink(uint64_t, uint64_t);
static int64_t arm64_svc_file_ftruncate(uint64_t, uint64_t);
static int64_t arm64_svc_file_rename(uint64_t, uint64_t, uint64_t, uint64_t);

static int64_t arm64_dispatch_file_shim(uint64_t syscall_id,
                                        arm64_syscall_shim_fn shim,
                                        uint64_t a0, uint64_t a1,
                                        uint64_t a2, uint64_t a3,
                                        uint64_t a4)
{
    if (!spl_shim_file_capability_check) return -1;
    if (spl_shim_file_capability_check(syscall_id, a0, a1, a2, a3, a4) < 0)
        return -1;
    return arm64_dispatch_optional_shim(shim, a0, a1, a2, a3, a4);
}

static int64_t arm64_dispatch_net_shim(uint64_t syscall_id,
                                       arm64_syscall_shim_fn direct,
                                       arm64_syscall_shim_fn fallback,
                                       uint64_t a0, uint64_t a1,
                                       uint64_t a2, uint64_t a3,
                                       uint64_t a4)
{
    if (!spl_shim_net_capability_check) return -1; /* deny without owner */
    if (spl_shim_net_capability_check(syscall_id, a0, a1, a2, a3, a4) < 0)
        return -1;
    if (rt_arm64_virtio_net_ready() > 0 && direct)
        return direct(a0, a1, a2, a3, a4, 0);
    return arm64_dispatch_optional_shim(fallback, a0, a1, a2, a3, a4);
}

int64_t userlib__syscall_raw__syscall(uint64_t id, uint64_t a0, uint64_t a1,
                                       uint64_t a2, uint64_t a3, uint64_t a4)
{
    (void)a3; (void)a4;
    switch (id) {
        case 0:  /* Exit */
            for (;;) __asm__ volatile("wfe");
            return 0;
        case 4:  /* GetPid */
            return 1;
        case 60: /* DebugWrite */
            serial_putchar((char)(a0 & 0xFF));
            return 0;
        case 20: return arm64_dispatch_optional_shim(spl_handle_ipc_send, a0, a1, a2, a3, a4);
        case 21: return arm64_dispatch_optional_shim(spl_handle_ipc_recv, a0, a1, a2, a3, a4);
        case 22: return arm64_dispatch_optional_shim(spl_handle_ipc_create_port, a0, a1, a2, a3, a4);
        /* File syscalls (open/read/write/stat/close) are handled by the C
         * handlers below, NOT the Simple strong shims: the strong-shim
         * execution parks the guest after a syscall (run-20260926_045921 —
         * the CPU parks at the EL0 entry after a strong-shim stat), while
         * the C-only mmap path round-trips fine. stat is path-metadata;
         * a3=1 selects fd-mode (the guest libc's fstat), answered from the
         * fd table so LLVM sees the real size (R5b: a zeroed fstat made
         * cc1 compile an empty translation unit — the linked product lost
         * main/printf). */
        case 30: return arm64_svc_file_open(a0, a1, a2);
        case 31: return arm64_svc_file_read(a0, a1, a2);
        case 32: return arm64_svc_file_write(a0, a1, a2);
        case 34: return arm64_svc_file_stat(a0, a1, a2, a3);
        /* clock_gettime (id 50): the guest toolchain aborts on ENOSYS here
         * (run-20260926_071342: "clock_gettime(CLOCK_MONOTONIC) failed" ->
         * abort, rc=134, after cc1 opened /HELLO.C). C handler like the file
         * layer above; served from the ARM generic timer (no RTC wired). */
        case 50: return arm64_svc_clock_gettime(a0, a1);
        /* id 46 (lseek) and id 69 (fcntl): wired for FILE fds (>=3) — the
         * guest's MemoryBuffer lseeks the input fd for its size and its
         * close() path issues F_SIMPLEOS_GET_OFD. stdio fds (0/1/2) keep
         * the tolerated -ENOSYS (the guest spins on a successful stderr
         * lseek — run-20260926_032421). */
        case 46: return arm64_svc_file_lseek(a0, a1, a2);
        case 69: return arm64_svc_file_fcntl(a0, a1, a2);
        /* Anonymous mmap (the guest libc's malloc arena): bump-allocate
         * zeroed pages in the recorded user address space. */
        case 10: return arm64_user_mmap(a1);
        /* munmap(11): the anonymous mmap heap is a bump
         * allocator (no free), so this is accepted as a no-op rather than
         * -ENOSYS. The guest lld's malloc arena calls munmap to shrink/free;
         * an -ENOSYS there corrupts the arena and the next nothrow-new traps
         * (run-20260926_101506, R4b BRK in operator new(nothrow)). The leak
         * is bounded by the 160 MiB user page pool. */
        case 11: return 0;
        /* mprotect(12) changes no page, so it must not answer success: a caller
         * would rely on a guard page or read-only page that is not there. */
        case 12: return -95; /* EOPNOTSUPP */
        /* The C file table owns only 3..SVC_MAX_FDS-1 (currently 15), while
         * the direct network owner issues 100..INT32_MAX-1. Keep file close
         * entirely in C; enter the Simple network owner only for its disjoint
         * descriptor range. A forged or stale network number returns EBADF.
         * The earlier all-fd strong-shim close fault remains a guest gate for
         * this narrower route; source separation alone is not admission. */
        case 33:
            if (a0 >= 100U && a0 < 2147483647U) {
                if (rt_arm64_virtio_net_ready() > 0 && spl_arm64_net_close_direct) {
                    int64_t net_rc = spl_arm64_net_close_direct(a0, 0, 0, 0, 0, 0);
                    return net_rc == -4096 ? -9 : net_rc;
                }
                return -9;
            }
            return arm64_svc_file_close(a0);
        /* unlink(39)/ftruncate(43)/rename(44): the guest lld's
         * FileOutputBuffer commit does create-temp + write + ftruncate +
         * rename(temp -> output); unimplemented they return -ENOSYS and lld
         * reports "cannot open output file" (run-20260926_100559, R4b).
         * RAM-backed files only — image files stay read-only. */
        case 39: return arm64_svc_file_unlink(a0, a1);
        case 43: return arm64_svc_file_ftruncate(a0, a1);
        case 44: return arm64_svc_file_rename(a0, a1, a2, a3);
        case 78: return arm64_svc_file_sync(a0);
        /* Ring-3 server payloads have no ambient hardware authority. Device
         * enumeration/grant/BAR/DMA remain kernel-only until the canonical
         * Device* capability shims replace these historical raw shortcuts. */
        case 80: /* DevEnumerate */ return -1;
        case 81: /* DevGetInfo */ return -1;
        case 82: /* DeviceGrant */ return -1;
        case 83: /* MapBar */ return -1;
        case 84: /* AllocDma */ return -1;
        case 85: /* FreeDma */ return -1;
        case 86: /* DeviceWaitIrq */ return -1;
        case 87: /* DeviceAckIrq */ return -1;
        case 70: return arm64_dispatch_net_shim(70, spl_arm64_net_socket_direct, spl_handle_net_socket, a0, a1, a2, a3, a4);
        case 71: return arm64_dispatch_net_shim(71, spl_arm64_net_bind_direct, spl_handle_net_bind, a0, a1, a2, a3, a4);
        case 72: return arm64_dispatch_net_shim(72, spl_arm64_net_listen_direct, spl_handle_net_listen, a0, a1, a2, a3, a4);
        case 73: return arm64_dispatch_net_shim(73, spl_arm64_net_connect_direct, spl_handle_net_connect, a0, a1, a2, a3, a4);
        case 74: return arm64_dispatch_net_shim(74, spl_arm64_net_accept_direct, spl_handle_net_accept, a0, a1, a2, a3, a4);
        case 75: return arm64_dispatch_net_shim(75, spl_arm64_net_send_direct, spl_handle_net_send_to, a0, a1, a2, a3, a4);
        case 76: return arm64_dispatch_net_shim(76, spl_arm64_net_recv_direct, spl_handle_net_recv_from, a0, a1, a2, a3, a4);
        case 116:
            return arm64_dispatch_optional_shim(
                spl_handle_server_startup_evidence_consume_v1,
                0, 0, 0, 0, 0);
        default:
            return -38; /* ENOSYS */
    }
}

int64_t syscall(uint64_t id, uint64_t a0, uint64_t a1,
                uint64_t a2, uint64_t a3, uint64_t a4)
{
    return userlib__syscall_raw__syscall(id, a0, a1, a2, a3, a4);
}

void c_pcimgr_init(void)
{
    _pci_scan();
}

static void _pl011_init(void)
{
    *pl011_reg(PL011_CR) = 0;
    *pl011_reg(PL011_ICR) = 0x7FF;
    *pl011_reg(PL011_IBRD) = 1;
    *pl011_reg(PL011_FBRD) = 0;
    *pl011_reg(PL011_LCRH) = (3 << 5) | (1 << 4);
    *pl011_reg(PL011_CR) = (1 << 0) | (1 << 8) | (1 << 9);
}

extern void spl_start(void) __attribute__((weak));
extern void __simple_call_module_inits(void) __attribute__((weak));

void _c_start(void)
{
    serial_puts_direct("[BOOT] ARM64 _c_start entered\r\n");
    _pl011_init();
    serial_puts_direct("[BOOT] ARM64 pl011 init ok\r\n");

    /* Disable alignment checking — Cranelift may emit unaligned literal pools */
    {
        uint64_t sctlr;
        __asm__ volatile("mrs %0, sctlr_el1" : "=r"(sctlr));
        sctlr &= ~(1ULL << 1); /* Clear A bit (alignment check) */
        __asm__ volatile("msr sctlr_el1, %0" : : "r"(sctlr));
        __asm__ volatile("isb");
    }

    serial_puts("SimpleOS ARM64 boot\r\n");
    serial_puts("[BOOT] PL011 UART initialized at 0x09000000\r\n");
    serial_puts("[BOOT] Heap: 512 MB bump allocator\r\n");
    serial_puts("[BOOT] RuntimeValue: tagged 64-bit\r\n");

    _pci_scan();
    serial_puts("[BOOT] PCI: ");
    serial_put_dec(_pci_cache_count);
    serial_puts(" devices found\r\n");
    for (int i = 0; i < _pci_cache_count && i < 8; i++) {
        serial_puts("[BOOT]   ");
        serial_puthex(_pci_cache[i].bus); serial_puts(":");
        serial_puthex(_pci_cache[i].dev); serial_puts(".");
        serial_puthex(_pci_cache[i].func);
        serial_puts(" vendor="); serial_puthex(_pci_cache[i].vendor);
        serial_puts(" device="); serial_puthex(_pci_cache[i].devid);
        serial_puts(" class="); serial_puthex(_pci_cache[i].cls);
        serial_puts("."); serial_puthex(_pci_cache[i].sub);
        serial_puts("\r\n");
    }

    if (__simple_call_module_inits) {
        serial_puts("[BOOT] Running module inits...\r\n");
        __simple_call_module_inits();
    }

    if (spl_start) {
        serial_puts("[BOOT] Calling spl_start()...\r\n");
        spl_start();
        serial_puts("[BOOT] spl_start() returned\r\n");
    } else {
        serial_puts("[BOOT] No spl_start() found (weak symbol)\r\n");
    }

    serial_puts("[BOOT] ARM64 boot complete\r\n");

    for (;;) {
        __asm__ volatile("wfe");
    }
}

RuntimeValue rt_add(RuntimeValue a, RuntimeValue b)
{
    if (IS_INT(a) && IS_INT(b))
        return ENCODE_INT(DECODE_INT(a) + DECODE_INT(b));
    if (IS_HEAP(a) || IS_HEAP(b))
        return rt_string_concat(a, b);
    return ENCODE_INT(0);
}

RuntimeValue rt_sub(RuntimeValue a, RuntimeValue b) { return ENCODE_INT(DECODE_INT(a) - DECODE_INT(b)); }
RuntimeValue rt_mul(RuntimeValue a, RuntimeValue b) { return ENCODE_INT(DECODE_INT(a) * DECODE_INT(b)); }
RuntimeValue rt_div(RuntimeValue a, RuntimeValue b) { int64_t d = DECODE_INT(b); if (d == 0) return ENCODE_INT(0); return ENCODE_INT(DECODE_INT(a) / d); }
RuntimeValue rt_mod(RuntimeValue a, RuntimeValue b) { int64_t d = DECODE_INT(b); if (d == 0) return ENCODE_INT(0); return ENCODE_INT(DECODE_INT(a) % d); }

RuntimeValue rt_pow(RuntimeValue a, RuntimeValue b)
{
    int64_t base = DECODE_INT(a);
    int64_t exp  = DECODE_INT(b);
    if (exp < 0) return ENCODE_INT(0);
    int64_t result = 1;
    for (int64_t i = 0; i < exp; i++) result *= base;
    return ENCODE_INT(result);
}

RuntimeValue rt_eq(RuntimeValue a, RuntimeValue b) { return rt_native_eq(a, b) ? TRUE_VALUE : FALSE_VALUE; }
RuntimeValue rt_ne(RuntimeValue a, RuntimeValue b) { return rt_native_eq(a, b) ? FALSE_VALUE : TRUE_VALUE; }
RuntimeValue rt_lt(RuntimeValue a, RuntimeValue b) { return (DECODE_INT(a) < DECODE_INT(b)) ? TRUE_VALUE : FALSE_VALUE; }
RuntimeValue rt_gt(RuntimeValue a, RuntimeValue b) { return (DECODE_INT(a) > DECODE_INT(b)) ? TRUE_VALUE : FALSE_VALUE; }
RuntimeValue rt_le(RuntimeValue a, RuntimeValue b) { return (DECODE_INT(a) <= DECODE_INT(b)) ? TRUE_VALUE : FALSE_VALUE; }
RuntimeValue rt_ge(RuntimeValue a, RuntimeValue b) { return (DECODE_INT(a) >= DECODE_INT(b)) ? TRUE_VALUE : FALSE_VALUE; }
RuntimeValue rt_and(RuntimeValue a, RuntimeValue b) { return (simpleos_bool_or_integer_truthy((uint64_t)a) && simpleos_bool_or_integer_truthy((uint64_t)b)) ? TRUE_VALUE : FALSE_VALUE; }
RuntimeValue rt_or(RuntimeValue a, RuntimeValue b) { return (simpleos_bool_or_integer_truthy((uint64_t)a) || simpleos_bool_or_integer_truthy((uint64_t)b)) ? TRUE_VALUE : FALSE_VALUE; }
RuntimeValue rt_not(RuntimeValue a) { return simpleos_bool_or_integer_truthy((uint64_t)a) ? FALSE_VALUE : TRUE_VALUE; }
RuntimeValue rt_shl(RuntimeValue a, RuntimeValue b) { return ENCODE_INT(DECODE_INT(a) << DECODE_INT(b)); }
RuntimeValue rt_shr(RuntimeValue a, RuntimeValue b) { return ENCODE_INT(DECODE_INT(a) >> DECODE_INT(b)); }
RuntimeValue rt_bitand(RuntimeValue a, RuntimeValue b) { return ENCODE_INT(DECODE_INT(a) & DECODE_INT(b)); }
RuntimeValue rt_bitor(RuntimeValue a, RuntimeValue b) { return ENCODE_INT(DECODE_INT(a) | DECODE_INT(b)); }
RuntimeValue rt_bitxor(RuntimeValue a, RuntimeValue b) { return ENCODE_INT(DECODE_INT(a) ^ DECODE_INT(b)); }
RuntimeValue rt_bitnot(RuntimeValue a) { return ENCODE_INT(~DECODE_INT(a)); }
RuntimeValue rt_neg(RuntimeValue a) { return ENCODE_INT(-DECODE_INT(a)); }

RuntimeValue rt_type_of(RuntimeValue val) {
    if (IS_NIL(val)) return rt_string_from_cstr("nil");
    if (IS_INT(val)) return rt_string_from_cstr("int");
    if (IS_FLOAT(val)) return rt_string_from_cstr("float");
    if (IS_HEAP(val)) {
        HeapHeader *h = (HeapHeader *)DECODE_PTR(val);
        if (h) {
            if (h->type == HEAP_STRING) return rt_string_from_cstr("string");
            if (h->type == HEAP_ARRAY) return rt_string_from_cstr("array");
            if (h->type == HEAP_MAP) return rt_string_from_cstr("map");
            if (h->type == HEAP_OBJECT) return rt_string_from_cstr("object");
        }
        return rt_string_from_cstr("heap");
    }
    return rt_string_from_cstr("unknown");
}

RuntimeValue rt_is_nil(RuntimeValue v) { return IS_NIL(v) ? 1 : 0; }
RuntimeValue rt_is_int(RuntimeValue v) { return IS_INT(v) ? 1 : 0; }
RuntimeValue rt_is_float(RuntimeValue v) { return IS_FLOAT(v) ? 1 : 0; }
RuntimeValue rt_is_string(RuntimeValue v) { if (!IS_HEAP(v)) return 0; HeapHeader *h = (HeapHeader *)DECODE_PTR(v); return (h && h->type == HEAP_STRING) ? 1 : 0; }
RuntimeValue rt_is_bool(RuntimeValue val)
{
    /* Compatibility predicate ABI: raw 0/1, not a tagged RuntimeValue bool. */
    return (val == TRUE_VALUE || val == FALSE_VALUE) ? 1 : 0;
}
RuntimeValue rt_is_array(RuntimeValue v) { if (!IS_HEAP(v)) return 0; HeapHeader *h = (HeapHeader *)DECODE_PTR(v); return (h && h->type == HEAP_ARRAY) ? 1 : 0; }
RuntimeValue rt_is_map(RuntimeValue v) { if (!IS_HEAP(v)) return 0; HeapHeader *h = (HeapHeader *)DECODE_PTR(v); return (h && h->type == HEAP_MAP) ? 1 : 0; }
RuntimeValue rt_is_object(RuntimeValue v) { if (!IS_HEAP(v)) return 0; HeapHeader *h = (HeapHeader *)DECODE_PTR(v); return (h && h->type == HEAP_OBJECT) ? 1 : 0; }

RuntimeValue rt_to_int(RuntimeValue val) {
    if (IS_INT(val)) return val;
    if (IS_NIL(val)) return ENCODE_INT(0);
    if (IS_HEAP(val)) {
        HeapHeader *h = (HeapHeader *)DECODE_PTR(val);
        if (h && h->type == HEAP_STRING) {
            RuntimeString *s = (RuntimeString *)h;
            if (s->len == 0) return ENCODE_INT(0);
            int64_t result = 0; int neg = 0; uint32_t i = 0;
            if (s->data[0] == '-') { neg = 1; i = 1; }
            else if (s->data[0] == '+') { i = 1; }
            for (; i < s->len; i++) {
                char c = s->data[i];
                if (c < '0' || c > '9') break;
                result = result * 10 + (c - '0');
            }
            if (neg) result = -result;
            return ENCODE_INT(result);
        }
    }
    return ENCODE_INT(0);
}
RuntimeValue rt_to_string(RuntimeValue val) { return rt_value_to_string(val); }
RuntimeValue rt_to_bool(RuntimeValue val) {
    if (val == TRUE_VALUE || val == FALSE_VALUE) return val;
    if (IS_NIL(val)) return FALSE_VALUE;
    if (IS_INT(val)) return DECODE_INT(val) ? TRUE_VALUE : FALSE_VALUE;
    if (IS_HEAP(val)) {
        HeapHeader *h = (HeapHeader *)DECODE_PTR(val);
        if (h && h->type == HEAP_STRING) return ((RuntimeString *)h)->len > 0 ? TRUE_VALUE : FALSE_VALUE;
        if (h && h->type == HEAP_ARRAY) return ((RuntimeArray *)h)->len > 0 ? TRUE_VALUE : FALSE_VALUE;
        return TRUE_VALUE;
    }
    return FALSE_VALUE;
}
RuntimeValue rt_clone(RuntimeValue val) {
    if (!IS_HEAP(val)) return val;
    HeapHeader *h = (HeapHeader *)DECODE_PTR(val);
    if (!h) return val;
    if (h->type == HEAP_STRING) {
        RuntimeString *s = (RuntimeString *)h;
        return rt_string_new((RuntimeValue)(uintptr_t)s->data, (RuntimeValue)s->len);
    }
    if (h->type == HEAP_ARRAY) {
        RuntimeArray *a = (RuntimeArray *)h;
        RuntimeValue new_arr = rt_array_new(ENCODE_INT(a->cap));
        for (uint32_t i = 0; i < a->len; i++) new_arr = rt_array_push(new_arr, a->items[i]);
        return new_arr;
    }
    if (h->type == HEAP_MAP) return rt_map_clone(val);
    return val;
}
RuntimeValue rt_freeze(RuntimeValue val) { return val; }
RuntimeValue rt_is_frozen(RuntimeValue val) { (void)val; return 0; }

static RuntimeString *decode_string(RuntimeValue v) {
    if (!IS_HEAP(v)) return (RuntimeString *)0;
    uintptr_t addr = (uintptr_t)DECODE_PTR(v);
    uintptr_t heap_lo = (uintptr_t)_heap;
    uintptr_t heap_hi = heap_lo + sizeof(_heap);
    if (is_text_letter((const void *)addr)) return (RuntimeString *)addr;
    if (addr < heap_lo || addr + sizeof(RuntimeString) > heap_hi) return (RuntimeString *)0;
    RuntimeString *s = (RuntimeString *)addr;
    if (s->hdr.type != HEAP_STRING) return (RuntimeString *)0;
    if (s->hdr.size != (uint32_t)(sizeof(RuntimeString) + s->len + 1)) return (RuntimeString *)0;
    return s;
}

static int _rt_is_non_string_heap_obj(RuntimeValue v) {
    if (!IS_HEAP(v)) return 0;
    uintptr_t addr = (uintptr_t)DECODE_PTR(v);
    uintptr_t heap_lo = (uintptr_t)_heap;
    uintptr_t heap_hi = heap_lo + sizeof(_heap);
    if (addr < heap_lo || addr + sizeof(HeapHeader) > heap_hi) return 0;
    HeapHeader *h = (HeapHeader *)addr;
    if ((h->type >= 2u && h->type <= 8u) || h->type == 20u || h->type == 21u) {
        if (h->size >= sizeof(HeapHeader) && h->size < 0x10000000u) return 1;
    }
    return 0;
}

static int _rt_str_view(RuntimeValue v, const char **out_p, uint64_t *out_len) {
    RuntimeString *s = decode_string(v);
    if (s) { *out_p = s->data; *out_len = s->len; return 1; }
    if (_rt_is_non_string_heap_obj(v)) return 0;
    if (_arm64_is_mapped_cstr_ptr((uintptr_t)v)) {
        const char *p = (const char *)(uintptr_t)v;
        uint64_t n = 0;
        while (p[n] != '\0') n++;
        *out_p = p; *out_len = n;
        return 1;
    }
    return 0;
}

RuntimeValue rt_string_contains(RuntimeValue str, RuntimeValue needle) {
    const char *s, *n; uint64_t sl, nl;
    if (!_rt_str_view(str, &s, &sl) || !_rt_str_view(needle, &n, &nl)) return 0;
    if (nl == 0) return 1; if (nl > sl) return 0;
    for (uint64_t i = 0; i <= sl - nl; i++) {
        uint64_t j; for (j = 0; j < nl; j++) { if (s[i+j] != n[j]) break; }
        if (j == nl) return 1;
    } return 0;
}

RuntimeValue rt_string_starts_with(RuntimeValue str, RuntimeValue prefix) {
    const char *s, *p; uint64_t sl, pl;
    if (!_rt_str_view(str, &s, &sl) || !_rt_str_view(prefix, &p, &pl)) return 0;
    if (pl > sl) return 0;
    for (uint64_t i = 0; i < pl; i++) { if (s[i] != p[i]) return 0; }
    return 1;
}

RuntimeValue rt_string_ends_with(RuntimeValue str, RuntimeValue suffix) {
    const char *s, *x; uint64_t sl, xl;
    if (!_rt_str_view(str, &s, &sl) || !_rt_str_view(suffix, &x, &xl)) return 0;
    if (xl > sl) return 0;
    uint64_t off = sl - xl;
    for (uint64_t i = 0; i < xl; i++) { if (s[off+i] != x[i]) return 0; }
    return 1;
}

RuntimeValue rt_string_index_of(RuntimeValue str, RuntimeValue needle) {
    const char *s, *n; uint64_t sl, nl;
    if (!_rt_str_view(str, &s, &sl) || !_rt_str_view(needle, &n, &nl) || nl == 0) return ENCODE_INT(-1);
    if (nl > sl) return ENCODE_INT(-1);
    for (uint64_t i = 0; i <= sl - nl; i++) {
        uint64_t j; for (j = 0; j < nl; j++) { if (s[i+j] != n[j]) break; }
        if (j == nl) return ENCODE_INT((int64_t)i);
    } return ENCODE_INT(-1);
}

RuntimeValue rt_string_last_index_of(RuntimeValue str, RuntimeValue needle) {
    RuntimeString *s = decode_string(str); RuntimeString *n = decode_string(needle);
    if (!s || !n || n->len == 0) return ENCODE_INT(-1); if (n->len > s->len) return ENCODE_INT(-1);
    for (int64_t i = (int64_t)(s->len - n->len); i >= 0; i--) {
        uint32_t j; for (j = 0; j < n->len; j++) { if (s->data[i+j] != n->data[j]) break; }
        if (j == n->len) return ENCODE_INT(i);
    } return ENCODE_INT(-1);
}

RuntimeValue rt_string_substr(RuntimeValue str, RuntimeValue start) {
    RuntimeString *s = decode_string(str); if (!s) return NIL_VALUE;
    int64_t a = DECODE_INT(start); if (a < 0) a = 0;
    if ((uint64_t)a >= s->len) return rt_string_from_cstr("");
    return rt_string_slice(str, start, ENCODE_INT(s->len));
}

RuntimeValue rt_string_split(RuntimeValue str, RuntimeValue delim) {
    const char *sp = (const char *)0, *dp = (const char *)0;
    uint64_t sl = 0, dl = 0;
    RuntimeValue arr = rt_array_new((RuntimeValue)4);
    if (!_rt_str_view(str, &sp, &sl) || sl == 0) return arr;
    if (!_rt_str_view(delim, &dp, &dl) || dl == 0) {
        for (uint64_t i = 0; i < sl; i++) {
            RuntimeValue ch = rt_string_new((RuntimeValue)(uintptr_t)&sp[i], 1);
            arr = rt_array_push(arr, ch);
        } return arr;
    }
    if (dl > sl) {
        RuntimeValue whole = IS_HEAP(str) ? text_shared(str) : rt_string_new((RuntimeValue)(uintptr_t)sp, (RuntimeValue)sl);
        return rt_array_push(arr, whole);
    }
    uint64_t start = 0;
    for (uint64_t i = 0; i <= sl - dl; ) {
        uint64_t j; for (j = 0; j < dl; j++) { if (sp[i+j] != dp[j]) break; }
        if (j == dl) {
            RuntimeValue part = rt_string_new((RuntimeValue)(uintptr_t)(sp + start), (RuntimeValue)(i - start));
            arr = rt_array_push(arr, part); i += dl; start = i;
        } else { i++; }
    }
    RuntimeValue rest = rt_string_new((RuntimeValue)(uintptr_t)(sp + start), (RuntimeValue)(sl - start));
    arr = rt_array_push(arr, rest); return arr;
}

static int is_whitespace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

RuntimeValue rt_string_trim(RuntimeValue str) {
    const char *sp = (const char *)0; uint64_t sl = 0;
    if (!_rt_str_view(str, &sp, &sl) || sl == 0) return text_shared(str);
    uint64_t start = 0; while (start < sl && is_whitespace(sp[start])) start++;
    uint64_t end = sl; while (end > start && is_whitespace(sp[end-1])) end--;
    return rt_string_new((RuntimeValue)(uintptr_t)(sp + start), (RuntimeValue)(end - start));
}
RuntimeValue rt_string_trim_start(RuntimeValue str) {
    const char *sp = (const char *)0; uint64_t sl = 0;
    if (!_rt_str_view(str, &sp, &sl) || sl == 0) return text_shared(str);
    uint64_t start = 0; while (start < sl && is_whitespace(sp[start])) start++;
    return rt_string_new((RuntimeValue)(uintptr_t)(sp + start), (RuntimeValue)(sl - start));
}
RuntimeValue rt_string_trim_end(RuntimeValue str) {
    const char *sp = (const char *)0; uint64_t sl = 0;
    if (!_rt_str_view(str, &sp, &sl) || sl == 0) return text_shared(str);
    uint64_t end = sl; while (end > 0 && is_whitespace(sp[end-1])) end--;
    return rt_string_new((RuntimeValue)(uintptr_t)sp, (RuntimeValue)end);
}

RuntimeValue rt_string_to_upper(RuntimeValue str) {
    const char *sp = (const char *)0; uint64_t sl = 0;
    if (!_rt_str_view(str, &sp, &sl)) return text_shared(str);
    RuntimeString *r = (RuntimeString *)malloc(sizeof(RuntimeString) + sl + 1);
    if (!r) return text_shared(str); r->hdr.type = HEAP_STRING; r->hdr.size = (uint32_t)(sizeof(RuntimeString) + sl + 1); r->len = (uint32_t)sl;
    for (uint64_t i = 0; i < sl; i++) { char c = sp[i]; r->data[i] = (c >= 'a' && c <= 'z') ? (char)(c-32) : c; }
    r->data[sl] = '\0'; return ENCODE_PTR(r);
}
RuntimeValue rt_string_to_lower(RuntimeValue str) {
    const char *sp = (const char *)0; uint64_t sl = 0;
    if (!_rt_str_view(str, &sp, &sl)) return text_shared(str);
    RuntimeString *r = (RuntimeString *)malloc(sizeof(RuntimeString) + sl + 1);
    if (!r) return text_shared(str); r->hdr.type = HEAP_STRING; r->hdr.size = (uint32_t)(sizeof(RuntimeString) + sl + 1); r->len = (uint32_t)sl;
    for (uint64_t i = 0; i < sl; i++) { char c = sp[i]; r->data[i] = (c >= 'A' && c <= 'Z') ? (char)(c+32) : c; }
    r->data[sl] = '\0'; return ENCODE_PTR(r);
}

RuntimeValue rt_string_replace_all(RuntimeValue str, RuntimeValue old_val, RuntimeValue new_val) {
    const char *sp = (const char *)0, *op = (const char *)0, *np = (const char *)0;
    uint64_t sl = 0, ol = 0, nl = 0;
    if (!_rt_str_view(str, &sp, &sl) || !_rt_str_view(old_val, &op, &ol) || ol == 0) return text_shared(str);
    if (!_rt_str_view(new_val, &np, &nl)) { np = ""; nl = 0; }
    uint64_t count = 0;
    for (uint64_t i = 0; i + ol <= sl; ) {
        uint64_t j; for (j = 0; j < ol; j++) { if (sp[i+j] != op[j]) break; }
        if (j == ol) { count++; i += ol; } else { i++; }
    }
    if (count == 0) return IS_HEAP(str) ? text_shared(str) : rt_string_new((RuntimeValue)(uintptr_t)sp, (RuntimeValue)sl);
    uint64_t rem_len = sl - count * ol;
    if (nl > 0 && count > (0x0FFFFFFFULL - rem_len) / nl) return text_shared(str);
    uint64_t result_len = rem_len + count * nl;
    if (result_len > 0x0FFFFFFFULL) return text_shared(str);
    RuntimeString *r = (RuntimeString *)malloc(sizeof(RuntimeString) + (size_t)result_len + 1);
    if (!r) return text_shared(str); r->hdr.type = HEAP_STRING; r->hdr.size = (uint32_t)(sizeof(RuntimeString) + result_len + 1); r->len = result_len;
    uint64_t out = 0;
    for (uint64_t i = 0; i < sl; ) {
        if (i + ol <= sl) {
            uint64_t j; for (j = 0; j < ol; j++) { if (sp[i+j] != op[j]) break; }
            if (j == ol) { if (nl > 0) { __builtin_memcpy(r->data + out, np, nl); out += nl; } i += ol; continue; }
        }
        r->data[out++] = sp[i++];
    }
    r->data[result_len] = '\0'; return ENCODE_PTR(r);
}

RuntimeValue rt_string_replace(RuntimeValue str, RuntimeValue old_val, RuntimeValue new_val) {
    /* Simple's text.replace(old, new) replaces ALL occurrences (core_string.spl:2065). */
    return rt_string_replace_all(str, old_val, new_val);
}

RuntimeValue rt_string_repeat(RuntimeValue str, RuntimeValue count_val) {
    RuntimeString *s = decode_string(str); if (!s || s->len == 0) return text_shared(str);
    int64_t count = count_val; /* raw, as compiled code passes it */ if (count <= 0) return rt_string_from_cstr(""); if (count == 1) return text_shared(str);
    if ((uint64_t)count > sizeof(_heap) / s->len) rt_heap_exhausted((size_t)-1);
    size_t result_len = s->len * (size_t)count;
    RuntimeString *r = (RuntimeString *)malloc(sizeof(RuntimeString) + result_len + 1);
    if (!r) return text_shared(str); r->hdr.type = HEAP_STRING; r->hdr.size = (uint32_t)(sizeof(RuntimeString) + result_len + 1); r->len = result_len;
    for (int64_t i = 0; i < count; i++) __builtin_memcpy(r->data + i * s->len, s->data, s->len);
    r->data[result_len] = '\0'; return ENCODE_PTR(r);
}

RuntimeValue rt_string_pad_start(RuntimeValue str, RuntimeValue width_val) {
    RuntimeString *s = decode_string(str); if (!s) return text_shared(str);
    int64_t width = DECODE_INT(width_val); if (width <= 0 || (uint32_t)width <= s->len) return text_shared(str);
    uint32_t pad = (uint32_t)width - s->len;
    RuntimeString *r = (RuntimeString *)malloc(sizeof(RuntimeString) + (uint32_t)width + 1);
    if (!r) return text_shared(str); r->hdr.type = HEAP_STRING; r->hdr.size = (uint32_t)(sizeof(RuntimeString) + (uint32_t)width + 1); r->len = (uint32_t)width;
    __builtin_memset(r->data, ' ', pad); __builtin_memcpy(r->data + pad, s->data, s->len);
    r->data[(uint32_t)width] = '\0'; return ENCODE_PTR(r);
}

RuntimeValue rt_string_pad_end(RuntimeValue str, RuntimeValue width_val) {
    RuntimeString *s = decode_string(str); if (!s) return text_shared(str);
    int64_t width = DECODE_INT(width_val); if (width <= 0 || (uint32_t)width <= s->len) return text_shared(str);
    uint32_t pad = (uint32_t)width - s->len;
    RuntimeString *r = (RuntimeString *)malloc(sizeof(RuntimeString) + (uint32_t)width + 1);
    if (!r) return text_shared(str); r->hdr.type = HEAP_STRING; r->hdr.size = (uint32_t)(sizeof(RuntimeString) + (uint32_t)width + 1); r->len = (uint32_t)width;
    __builtin_memcpy(r->data, s->data, s->len); __builtin_memset(r->data + s->len, ' ', pad);
    r->data[(uint32_t)width] = '\0'; return ENCODE_PTR(r);
}

RuntimeValue rt_string_reverse(RuntimeValue str) {
    RuntimeString *s = decode_string(str); if (!s || s->len <= 1) return text_shared(str);
    RuntimeString *r = (RuntimeString *)malloc(sizeof(RuntimeString) + s->len + 1);
    if (!r) return text_shared(str); r->hdr.type = HEAP_STRING; r->hdr.size = (uint32_t)(sizeof(RuntimeString) + s->len + 1); r->len = s->len;
    for (uint32_t i = 0; i < s->len; i++) r->data[i] = s->data[s->len - 1 - i];
    r->data[s->len] = '\0'; return ENCODE_PTR(r);
}

RuntimeValue rt_string_chars(RuntimeValue str) {
    const char *p = (const char *)0; uint64_t n = 0;
    if (!_rt_str_view(str, &p, &n)) return rt_array_new((RuntimeValue)0);
    RuntimeValue arr = rt_array_new((RuntimeValue)n);
    for (uint64_t i = 0; i < n;) {
        uint8_t lead = (uint8_t)p[i];
        uint64_t width = 1;
        if (lead >= 0xC2 && lead <= 0xDF && i + 2 <= n) width = 2;
        else if (lead >= 0xE0 && lead <= 0xEF && i + 3 <= n) width = 3;
        else if (lead >= 0xF0 && lead <= 0xF4 && i + 4 <= n) width = 4;
        arr = rt_array_push(arr, rt_string_new((RuntimeValue)(uintptr_t)&p[i], (RuntimeValue)width));
        i += width;
    }
    return arr;
}

RuntimeValue rt_string_bytes(RuntimeValue str) {
    const char *p; uint64_t n;
    if (!_rt_str_view(str, &p, &n)) return rt_array_new((RuntimeValue)0);
    RuntimeValue arr = rt_array_new((RuntimeValue)n);
    for (uint64_t i = 0; i < n; i++) arr = rt_array_push(arr, ENCODE_INT((int64_t)(unsigned char)p[i]));
    return arr;
}

RuntimeValue rt_string_to_byte_array(RuntimeValue str) { return rt_string_bytes(str); }

RuntimeValue rt_string_is_empty(RuntimeValue str) {
    const char *p = (const char *)0; uint64_t n = 0;
    if (!_rt_str_view(str, &p, &n)) return 1;
    return n == 0 ? 1 : 0;
}

RuntimeValue rt_string_compare(RuntimeValue a, RuntimeValue b) {
    RuntimeString *sa = decode_string(a); RuntimeString *sb = decode_string(b);
    if (!sa && !sb) return ENCODE_INT(0); if (!sa) return ENCODE_INT(-1); if (!sb) return ENCODE_INT(1);
    uint32_t min_len = sa->len < sb->len ? sa->len : sb->len;
    for (uint32_t i = 0; i < min_len; i++) { if (sa->data[i] != sb->data[i]) return ENCODE_INT((int64_t)(unsigned char)sa->data[i] - (int64_t)(unsigned char)sb->data[i]); }
    if (sa->len < sb->len) return ENCODE_INT(-1); if (sa->len > sb->len) return ENCODE_INT(1); return ENCODE_INT(0);
}

RuntimeValue rt_string_format(RuntimeValue fmt, RuntimeValue val) {
    RuntimeValue val_str = rt_value_to_string(val);
    if (!IS_HEAP(fmt)) return val_str;
    return rt_string_concat(fmt, val_str);
}

RuntimeValue rt_value_format_string(RuntimeValue val, RuntimeValue fmt_ptr_rv, RuntimeValue fmt_len_rv) {
    const char *spec = (const char *)(uintptr_t)fmt_ptr_rv;
    int64_t spec_len = fmt_len_rv;
    if (!spec || spec_len <= 0) return rt_value_to_string(val);
    /* Simple fallback: just convert to string */
    return rt_value_to_string(val);
}

/* Every element is an 8 byte slot, also of a [u8]: the span functions rely on it. */
static RuntimeArray *_arm64_array_alloc(size_t cap) {
    if (cap > sizeof(_heap) / sizeof(RuntimeValue)) rt_heap_exhausted((size_t)-1);
#ifdef SIMPLEOS_ARM64_HOSTED_ARRAY_ABI
    RuntimeArray *a = (RuntimeArray *)malloc(sizeof(RuntimeArray));
    if (!a) return (RuntimeArray *)0;
    RuntimeValue *items = (RuntimeValue *)0;
    if (cap > 0) {
        items = (RuntimeValue *)malloc(cap * sizeof(RuntimeValue));
        if (!items) {
            free(a);
            return (RuntimeArray *)0;
        }
    }
    a->hdr.type = HEAP_ARRAY;
    a->hdr.size = (uint32_t)sizeof(RuntimeArray);
    a->len = 0;
    a->cap = (uint64_t)cap;
    a->items = items;
    return a;
#else
    size_t alloc_bytes = sizeof(RuntimeArray) + cap * sizeof(RuntimeValue);
    RuntimeArray *a = (RuntimeArray *)malloc(alloc_bytes);
    if (!a) return (RuntimeArray *)0;
    a->hdr.type = HEAP_ARRAY;
    a->hdr.size = (uint32_t)alloc_bytes;
    a->len = 0;
    a->cap = (uint32_t)cap;
    return a;
#endif
}

RuntimeValue rt_array_new(RuntimeValue cap_val) {
    /* Freestanding extern ABI passes integer args RAW (see the mmio note
     * above): cap_val is a plain i64. */
    int64_t cap = (int64_t)cap_val;
    if (cap < 0) rt_heap_exhausted((size_t)-1);
    if (cap < 64) cap = 64;
    if (cap > 0x100000) cap = 0x100000;
    g_array_ctor_caller_lr = (uintptr_t)__builtin_return_address(0);
    RuntimeArray *a = _arm64_array_alloc((size_t)cap);
    if (!a) return NIL_VALUE;
    for (int64_t i = 0; i < cap; i++) a->items[i] = NIL_VALUE;
    return ENCODE_PTR(a);
}

RuntimeValue rt_array_push(RuntimeValue arr, RuntimeValue val) {
    if (!IS_HEAP(arr)) return NIL_VALUE;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!arm64_heap_contains(a, sizeof(RuntimeArray)) || a->hdr.type != HEAP_ARRAY) return NIL_VALUE;
    if (a->len >= a->cap) {
        uint64_t old_cap = (uint64_t)a->cap;
        uint64_t new_cap = old_cap ? old_cap * 2ULL : 64ULL;
        size_t new_bytes = (size_t)new_cap * sizeof(RuntimeValue);
        if (new_bytes >= 256u * 1024u) {
            serial_puts("[heap] push-grow new_bytes=");
            serial_put_dec((int64_t)new_bytes);
            serial_puts(" lr=0x");
            serial_puthex((uint64_t)(uintptr_t)__builtin_return_address(0));
            serial_puts("\r\n");
        }
#ifdef SIMPLEOS_ARM64_HOSTED_ARRAY_ABI
        RuntimeValue *old_items = a->items;
        RuntimeValue *new_items = (RuntimeValue *)malloc(new_bytes);
        if (!new_items) return ENCODE_PTR(a);
        if (old_items && old_cap > 0) {
            memcpy(new_items, old_items, (size_t)old_cap * sizeof(RuntimeValue));
        }
        for (uint64_t i = old_cap; i < new_cap; i++) new_items[i] = NIL_VALUE;
        a->items = new_items;
        a->cap = new_cap;
        if (old_items) free(old_items);
#else
        size_t new_size = sizeof(RuntimeArray) + new_bytes;
        RuntimeArray *grown = (RuntimeArray *)realloc(a, new_size);
        if (!grown) return ENCODE_PTR(a);
        grown->hdr.size = (uint32_t)new_size;
        grown->cap = (uint32_t)new_cap;
        for (uint64_t i = old_cap; i < new_cap; i++) grown->items[i] = NIL_VALUE;
        a = grown;
#endif
    }
    a->items[a->len] = val;
    a->len++;
    return ENCODE_PTR(a);
}

RuntimeValue rt_array_new_with_cap(RuntimeValue cap_val) {
    /* Same RAW-integer ABI contract as rt_array_new: cap_val is a plain i64,
     * not a tagged RuntimeValue. */
    int64_t cap = (int64_t)cap_val;
    if (cap < 0) rt_heap_exhausted((size_t)-1);
    if (cap == 0) cap = 1;
    if (cap > 0x100000) cap = 0x100000;
    size_t alloc_size = (size_t)cap * sizeof(RuntimeValue);
    if (alloc_size >= 256u * 1024u) {
        serial_puts("[heap] new_with_cap cap=");
        serial_put_dec((int64_t)cap);
        serial_puts(" bytes=");
        serial_put_dec((int64_t)alloc_size);
        serial_puts(" lr=0x");
        serial_puthex((uint64_t)(uintptr_t)__builtin_return_address(0));
        serial_puts("\r\n");
    }
    g_array_ctor_caller_lr = (uintptr_t)__builtin_return_address(0);
    RuntimeArray *a = _arm64_array_alloc((size_t)cap);
    if (!a) return NIL_VALUE;
    for (int64_t i = 0; i < cap; i++) a->items[i] = NIL_VALUE;
    return ENCODE_PTR(a);
}

RuntimeValue rt_arm_array_new_with_cap_raw(RuntimeValue raw_cap_val)
{
    uint64_t cap = (uint64_t)raw_cap_val;
    if (cap == 0ULL) cap = 1ULL;
    if (cap > 0x100000ULL) cap = 0x100000ULL;
    RuntimeArray *a = _arm64_array_alloc((size_t)cap);
    if (!a) return NIL_VALUE;
    for (uint64_t i = 0; i < cap; i++) a->items[i] = NIL_VALUE;
    return ENCODE_PTR(a);
}

RuntimeValue rt_arm_array_new_fat_cluster(void)
{
    return rt_arm_array_new_with_cap_raw((RuntimeValue)(128ULL * 512ULL));
}

RuntimeValue rt_array_pop(RuntimeValue arr) {
    if (!IS_HEAP(arr)) return NIL_VALUE; RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!a || a->hdr.type != HEAP_ARRAY || !_arm64_arr_has_items(a) || a->len == 0) return NIL_VALUE;
    a->len--; RuntimeValue val = a->items[a->len]; a->items[a->len] = NIL_VALUE; return val;
}

RuntimeValue rt_array_get(RuntimeValue arr, RuntimeValue idx) {
    if (!IS_HEAP(arr)) return NIL_VALUE; RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!a || a->hdr.type != HEAP_ARRAY || !_arm64_arr_has_items(a)) return NIL_VALUE;
    int64_t i = (int64_t)idx; if (i < 0) i += (int64_t)a->len;
    if (i < 0 || (uint64_t)i >= a->len) return NIL_VALUE;
    return a->items[i];
}

RuntimeValue rt_array_set(RuntimeValue arr, RuntimeValue idx, RuntimeValue val) {
    if (!IS_HEAP(arr)) return NIL_VALUE; RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!a || a->hdr.type != HEAP_ARRAY || !_arm64_arr_has_items(a)) return NIL_VALUE;
    int64_t i = (int64_t)idx; if (i < 0) i += (int64_t)a->len;
    if (i < 0 || (uint64_t)i >= a->len) return NIL_VALUE;
    a->items[i] = val; return val;
}

RuntimeValue rt_array_len(RuntimeValue arr) {
    if (!IS_HEAP(arr)) return 0; RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!a || a->hdr.type != HEAP_ARRAY) return 0; return (RuntimeValue)a->len;
}

RuntimeValue rt_array_slice(RuntimeValue arr, RuntimeValue start, RuntimeValue end) {
    if (!IS_HEAP(arr)) return NIL_VALUE; RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!a || a->hdr.type != HEAP_ARRAY || !_arm64_arr_has_items(a)) return NIL_VALUE;
    int64_t s = (int64_t)start; int64_t e = (int64_t)end;
    if (s < 0) s = 0; if (e > (int64_t)a->len) e = (int64_t)a->len;
    if (s >= e) return rt_array_new((RuntimeValue)1);
    size_t count = (size_t)(e - s);
    RuntimeArray *dst = _arm64_array_alloc(count);
    if (!dst) return NIL_VALUE;
    memcpy(dst->items, a->items + (size_t)s, count * sizeof(RuntimeValue));
#ifdef SIMPLEOS_ARM64_HOSTED_ARRAY_ABI
    dst->len = (uint64_t)count;
#else
    dst->len = (uint32_t)count;
#endif
    return ENCODE_PTR(dst);
}

RuntimeValue rt_array_contains(RuntimeValue arr, RuntimeValue val) {
    if (!IS_HEAP(arr)) return 0; RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!a || a->hdr.type != HEAP_ARRAY) return 0;
    for (uint32_t i = 0; i < a->len; i++) { if (rt_native_eq(a->items[i], val)) return 1; } return 0;
}

RuntimeValue rt_array_index_of(RuntimeValue arr, RuntimeValue val) {
    if (!IS_HEAP(arr)) return ENCODE_INT(-1); RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!a || a->hdr.type != HEAP_ARRAY) return ENCODE_INT(-1);
    for (uint32_t i = 0; i < a->len; i++) { if (rt_native_eq(a->items[i], val)) return ENCODE_INT(i); } return ENCODE_INT(-1);
}

RuntimeValue rt_array_last_index_of(RuntimeValue arr, RuntimeValue val) {
    if (!IS_HEAP(arr)) return ENCODE_INT(-1); RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!a || a->hdr.type != HEAP_ARRAY) return ENCODE_INT(-1);
    for (int64_t i = (int64_t)a->len - 1; i >= 0; i--) { if (rt_native_eq(a->items[i], val)) return ENCODE_INT(i); } return ENCODE_INT(-1);
}

RuntimeValue rt_array_remove(RuntimeValue arr, RuntimeValue idx) {
    if (!IS_HEAP(arr)) return NIL_VALUE; RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!a || a->hdr.type != HEAP_ARRAY || !_arm64_arr_has_items(a)) return NIL_VALUE;
    int64_t i = (int64_t)idx; if (i < 0 || (uint64_t)i >= a->len) return NIL_VALUE;
    RuntimeValue removed = a->items[i];
    for (uint32_t j = (uint32_t)i; j + 1 < a->len; j++) a->items[j] = a->items[j+1];
    a->len--; a->items[a->len] = NIL_VALUE; return removed;
}

#define TEXT_JOIN_PART(array, i) rt_value_to_string((array)->items[i])
#include "../../common/boot/baremetal_text_join.h"
RuntimeValue rt_array_join(RuntimeValue arr, RuntimeValue sep)
{
    return text_join(arr, sep);
}

RuntimeValue rt_array_concat(RuntimeValue arr_a, RuntimeValue arr_b) {
    RuntimeArray *a = IS_HEAP(arr_a) ? (RuntimeArray *)DECODE_PTR(arr_a) : (RuntimeArray *)0;
    RuntimeArray *b = IS_HEAP(arr_b) ? (RuntimeArray *)DECODE_PTR(arr_b) : (RuntimeArray *)0;
    uint64_t la = (a && a->hdr.type == HEAP_ARRAY && _arm64_arr_has_items(a)) ? (uint64_t)a->len : 0ULL;
    uint64_t lb = (b && b->hdr.type == HEAP_ARRAY && _arm64_arr_has_items(b)) ? (uint64_t)b->len : 0ULL;
    size_t max_elems = sizeof(_heap) / sizeof(RuntimeValue);
    if (la > (uint64_t)max_elems || lb > (uint64_t)max_elems - la) {
        rt_heap_exhausted((size_t)-1);
    }
    uint64_t total = la + lb;
    if (total == 0ULL) return rt_array_new((RuntimeValue)1);
    RuntimeArray *dst = _arm64_array_alloc((size_t)total);
    if (!dst) return NIL_VALUE;
    if (la > 0ULL) memcpy(dst->items, a->items, (size_t)la * sizeof(RuntimeValue));
    if (lb > 0ULL) memcpy(dst->items + (size_t)la, b->items, (size_t)lb * sizeof(RuntimeValue));
#ifdef SIMPLEOS_ARM64_HOSTED_ARRAY_ABI
    dst->len = total;
#else
    dst->len = (uint32_t)total;
#endif
    return ENCODE_PTR(dst);
}

RuntimeValue rt_array_clear(RuntimeValue arr) {
    if (!IS_HEAP(arr)) return arr; RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!a || a->hdr.type != HEAP_ARRAY) return arr;
    for (uint32_t i = 0; i < a->len; i++) a->items[i] = NIL_VALUE; a->len = 0; return arr;
}

RuntimeValue rt_array_clone(RuntimeValue arr) {
    if (!IS_HEAP(arr)) return NIL_VALUE; RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!arm64_heap_contains(a, sizeof(RuntimeArray)) || a->hdr.type != HEAP_ARRAY ||
        !_arm64_arr_has_items(a) || a->len > a->cap) return NIL_VALUE;
    size_t cap = (size_t)(a->cap ? a->cap : 1);
    RuntimeArray *dst = _arm64_array_alloc(cap);
    if (!dst) return NIL_VALUE;
    size_t len = (size_t)a->len;
    if (len > 0) memcpy(dst->items, a->items, len * sizeof(RuntimeValue));
    for (size_t i = len; i < cap; i++) dst->items[i] = NIL_VALUE;
#ifdef SIMPLEOS_ARM64_HOSTED_ARRAY_ABI
    dst->len = (uint64_t)len;
#else
    dst->len = (uint32_t)len;
#endif
    return ENCODE_PTR(dst);
}

RuntimeValue rt_array_copy(RuntimeValue arr)
{
    if (!IS_HEAP(arr)) return NIL_VALUE;
    RuntimeArray *src = (RuntimeArray *)DECODE_PTR(arr);
    if (!arm64_heap_contains(src, sizeof(*src)) || src->hdr.type != HEAP_ARRAY ||
        src->len > src->cap || src->cap > 0x100000ULL) return NIL_VALUE;
    RuntimeValue result = rt_array_new((RuntimeValue)(src->cap ? src->cap : 1));
    if (!IS_HEAP(result)) return NIL_VALUE;
    RuntimeArray *dst = (RuntimeArray *)DECODE_PTR(result);
    for (uint64_t i = 0; i < (uint64_t)src->len; ++i) dst->items[i] = src->items[i];
    dst->len = src->len;
    return result;
}

static RuntimeEnum g_arm64_option_none_nil = { { HEAP_ENUM, (uint32_t)sizeof(RuntimeEnum) }, 1u, 1u, NIL_VALUE };
static RuntimeEnum g_arm64_option_none_zero = { { HEAP_ENUM, (uint32_t)sizeof(RuntimeEnum) }, 1u, 1u, 0 };

RuntimeValue rt_enum_new(RuntimeValue enum_id_rv, RuntimeValue disc_rv, RuntimeValue payload)
{
    uint32_t eid = (uint32_t)(int32_t)enum_id_rv;
    uint32_t disc = (uint32_t)(int32_t)disc_rv;
    /* Option::None is immutable; return a static singleton so hot polling
     * loops (virtio_input_poll / poll_host_event) allocate zero bytes idle. */
    if (eid == 1u && disc == 1u) {
        if (payload == NIL_VALUE) return ENCODE_PTR(&g_arm64_option_none_nil);
        if (payload == 0) return ENCODE_PTR(&g_arm64_option_none_zero);
    }
    RuntimeEnum *e = (RuntimeEnum *)malloc(sizeof(RuntimeEnum));
    if (!e) return NIL_VALUE;
    e->hdr.type = HEAP_ENUM;
    e->hdr.size = (uint32_t)sizeof(RuntimeEnum);
    e->enum_id = eid;
    e->discriminant = disc;
    e->payload = payload;
    return ENCODE_PTR(e);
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

RuntimeValue rt_is_none(RuntimeValue value)
{
    if (IS_NIL(value)) return 1;
    if (!IS_HEAP(value)) return 0;
    RuntimeEnum *e = (RuntimeEnum *)DECODE_PTR(value);
    if (!e || e->hdr.type != HEAP_ENUM) return 0;
    if (e->enum_id == 1u) {
        if (e->discriminant == 1u || e->discriminant == 2371748697u) return 1;
        if (e->discriminant == 0u || e->discriminant == 4053299545u) return 0;
    }
    return IS_NIL(e->payload) ? 1 : 0;
}

RuntimeValue rt_is_some(RuntimeValue value)
{
    return rt_is_none(value) ? 0 : 1;
}

static RuntimeMap *decode_map(RuntimeValue v) {
    if (!IS_HEAP(v)) return (RuntimeMap *)0;
    RuntimeMap *m = (RuntimeMap *)DECODE_PTR(v);
    if (!m || m->hdr.type != HEAP_MAP) return (RuntimeMap *)0; return m;
}

static int32_t map_find_key(RuntimeMap *m, RuntimeValue key) {
    for (uint32_t i = 0; i < m->len; i++) { if (rt_native_eq(m->keys[i], key)) return (int32_t)i; } return -1;
}

static void map_grow(RuntimeMap *m) {
    uint32_t new_cap = m->cap * 2; if (new_cap < 16) new_cap = 16;
    RuntimeValue *nk = (RuntimeValue *)malloc(new_cap * sizeof(RuntimeValue));
    RuntimeValue *nv = (RuntimeValue *)malloc(new_cap * sizeof(RuntimeValue));
    if (!nk || !nv) return;
    for (uint32_t i = 0; i < m->len; i++) { nk[i] = m->keys[i]; nv[i] = m->values[i]; }
    for (uint32_t i = m->len; i < new_cap; i++) { nk[i] = NIL_VALUE; nv[i] = NIL_VALUE; }
    m->keys = nk; m->values = nv; m->cap = new_cap;
}

RuntimeValue rt_map_new(void) {
    uint32_t cap = 16;
    RuntimeMap *m = (RuntimeMap *)malloc(sizeof(RuntimeMap)); if (!m) return NIL_VALUE;
    m->hdr.type = HEAP_MAP; m->hdr.size = (uint32_t)sizeof(RuntimeMap); m->len = 0; m->cap = cap;
    m->keys = (RuntimeValue *)malloc(cap * sizeof(RuntimeValue));
    m->values = (RuntimeValue *)malloc(cap * sizeof(RuntimeValue));
    if (!m->keys || !m->values) return NIL_VALUE;
    for (uint32_t i = 0; i < cap; i++) { m->keys[i] = NIL_VALUE; m->values[i] = NIL_VALUE; }
    return ENCODE_PTR(m);
}

RuntimeValue rt_map_set(RuntimeValue map, RuntimeValue key, RuntimeValue value) {
    RuntimeMap *m = decode_map(map); if (!m) return NIL_VALUE;
    int32_t idx = map_find_key(m, key);
    if (idx >= 0) { m->values[idx] = value; return map; }
    if (m->len >= m->cap) map_grow(m);
    if (m->len >= m->cap) return map;
    m->keys[m->len] = key; m->values[m->len] = value; m->len++; return map;
}

RuntimeValue rt_map_get(RuntimeValue map, RuntimeValue key) {
    RuntimeMap *m = decode_map(map); if (!m) return NIL_VALUE;
    int32_t idx = map_find_key(m, key); if (idx >= 0) return m->values[idx]; return NIL_VALUE;
}

RuntimeValue rt_map_has(RuntimeValue map, RuntimeValue key) {
    RuntimeMap *m = decode_map(map); if (!m) return 0; return map_find_key(m, key) >= 0 ? 1 : 0;
}

RuntimeValue rt_map_remove(RuntimeValue map, RuntimeValue key) {
    RuntimeMap *m = decode_map(map); if (!m) return NIL_VALUE;
    int32_t idx = map_find_key(m, key); if (idx < 0) return NIL_VALUE;
    RuntimeValue removed = m->values[idx];
    for (uint32_t i = (uint32_t)idx; i + 1 < m->len; i++) { m->keys[i] = m->keys[i+1]; m->values[i] = m->values[i+1]; }
    m->len--; m->keys[m->len] = NIL_VALUE; m->values[m->len] = NIL_VALUE; return removed;
}

RuntimeValue rt_map_keys(RuntimeValue map) {
    RuntimeMap *m = decode_map(map); if (!m) return NIL_VALUE;
    RuntimeValue arr = rt_array_new((RuntimeValue)(m->len > 0 ? m->len : 1));
    for (uint32_t i = 0; i < m->len; i++) arr = rt_array_push(arr, m->keys[i]); return arr;
}

RuntimeValue rt_map_values(RuntimeValue map) {
    RuntimeMap *m = decode_map(map); if (!m) return NIL_VALUE;
    RuntimeValue arr = rt_array_new((RuntimeValue)(m->len > 0 ? m->len : 1));
    for (uint32_t i = 0; i < m->len; i++) arr = rt_array_push(arr, m->values[i]); return arr;
}

RuntimeValue rt_map_entries(RuntimeValue map) {
    RuntimeMap *m = decode_map(map); if (!m) return NIL_VALUE;
    RuntimeValue arr = rt_array_new((RuntimeValue)(m->len > 0 ? m->len : 1));
    for (uint32_t i = 0; i < m->len; i++) {
        RuntimeValue pair = rt_array_new((RuntimeValue)2);
        pair = rt_array_push(pair, m->keys[i]); pair = rt_array_push(pair, m->values[i]);
        arr = rt_array_push(arr, pair);
    } return arr;
}

RuntimeValue rt_map_len(RuntimeValue map) { RuntimeMap *m = decode_map(map); if (!m) return ENCODE_INT(0); return ENCODE_INT(m->len); }

RuntimeValue rt_map_clear(RuntimeValue map) {
    RuntimeMap *m = decode_map(map); if (!m) return NIL_VALUE;
    for (uint32_t i = 0; i < m->len; i++) { m->keys[i] = NIL_VALUE; m->values[i] = NIL_VALUE; } m->len = 0; return map;
}

RuntimeValue rt_map_clone(RuntimeValue map) {
    RuntimeMap *m = decode_map(map); if (!m) return NIL_VALUE;
    RuntimeValue new_map = rt_map_new(); RuntimeMap *nm = decode_map(new_map); if (!nm) return NIL_VALUE;
    for (uint32_t i = 0; i < m->len; i++) rt_map_set(new_map, m->keys[i], m->values[i]);
    return new_map;
}

RuntimeValue rt_map_merge(RuntimeValue map_a, RuntimeValue map_b) {
    RuntimeValue result = rt_map_clone(map_a); RuntimeMap *mb = decode_map(map_b); if (!mb) return result;
    for (uint32_t i = 0; i < mb->len; i++) result = rt_map_set(result, mb->keys[i], mb->values[i]);
    return result;
}

RuntimeValue rt_map_for_each(RuntimeValue map, RuntimeValue callback) { (void)map; (void)callback; return NIL_VALUE; }

RuntimeValue rt_dict_new(void) { return rt_map_new(); }
RuntimeValue rt_dict_get(RuntimeValue d, RuntimeValue k) { return rt_map_get(d, k); }
RuntimeValue rt_dict_set(RuntimeValue d, RuntimeValue k, RuntimeValue v) { return rt_map_set(d, k, v); }
RuntimeValue rt_dict_len(RuntimeValue d) {
    RuntimeMap *m = decode_map(d);
    return m ? (RuntimeValue)m->len : 0;
}
RuntimeValue rt_dict_keys(RuntimeValue d) { return rt_map_keys(d); }
RuntimeValue rt_dict_values(RuntimeValue d) { return rt_map_values(d); }
RuntimeValue rt_dict_clear(RuntimeValue d) { return rt_map_clear(d); }
int8_t rt_dict_contains(int64_t d, int64_t k) { return (int8_t)(rt_map_has((RuntimeValue)d, (RuntimeValue)k) != 0 ? 1 : 0); }
int8_t rt_dict_remove(int64_t d, int64_t k) {
    RuntimeMap *m = decode_map((RuntimeValue)d);
    if (!m) return 0;
    if (map_find_key(m, (RuntimeValue)k) < 0) return 0;
    (void)rt_map_remove((RuntimeValue)d, (RuntimeValue)k);
    return 1;
}
RuntimeValue rt_array_first(RuntimeValue a) {
    if (!IS_HEAP(a)) return NIL_VALUE;
    RuntimeArray *arr = (RuntimeArray *)DECODE_PTR(a);
    if (!arr || arr->hdr.type != HEAP_ARRAY || arr->len == 0) return NIL_VALUE;
    return arr->items[0];
}
RuntimeValue rt_array_last(RuntimeValue a) {
    if (!IS_HEAP(a)) return NIL_VALUE;
    RuntimeArray *arr = (RuntimeArray *)DECODE_PTR(a);
    if (!arr || arr->hdr.type != HEAP_ARRAY || arr->len == 0) return NIL_VALUE;
    return arr->items[arr->len - 1];
}
RuntimeValue rt_array_repeat(RuntimeValue v, RuntimeValue n)
{
    /* [value; count] lowering (mir/lower/lowering_expr_collection.rs
     * lower_array_repeat_expr): both args arrive as RAW i64 (freestanding
     * integer ABI, Blocker-4 contract). Elements are stored tagged exactly
     * like the element-wise push paths (rt_typed_bytes_u8_push stores
     * ENCODE_INT(byte)); heap element values (text, boxed u32/u64) pass
     * through unchanged. The NIL stub this replaces silently broke every
     * [0u8; n] consumer: the EL0 file syscalls' user_copyin_bytes dst array
     * was NIL, so rt_array_data_ptr_text yielded 0 and
     * rt_arm64_user_copyin returned EFAULT — stat(id 34) failed -14. */
    int64_t count = (int64_t)n;
    if (count < 0) count = 0;
    /* Callers pass an already-tagged RuntimeValue element (e.g., rt_value_int_wide,
     * FALSE_VALUE=0x13, TRUE_VALUE=0x0b, or heap pointer); store verbatim. */
    RuntimeValue elem = v;
    g_array_ctor_caller_lr = (uintptr_t)__builtin_return_address(0);
    RuntimeArray *a = _arm64_array_alloc((size_t)count);
    if (!a) return NIL_VALUE;
    a->len = (uint32_t)count;
    for (int64_t i = 0; i < count; i++) a->items[i] = elem;
    return ENCODE_PTR(a);
}
RuntimeValue rt_simd_str_search(RuntimeValue haystack, RuntimeValue needle);
RuntimeValue rt_simd_str_last_index_of(RuntimeValue haystack, RuntimeValue needle);
int64_t rt_array_join_any(int64_t arr, int64_t sep);
int64_t rt_string_to_int_lenient(int64_t value);
RuntimeValue rt_string_find(RuntimeValue s, RuntimeValue sub) { return rt_simd_str_search(s, sub); }
RuntimeValue rt_string_rfind(RuntimeValue s, RuntimeValue sub) { return rt_simd_str_last_index_of(s, sub); }
RuntimeValue rt_string_join(RuntimeValue a, RuntimeValue sep) { return (RuntimeValue)rt_array_join_any((int64_t)a, (int64_t)sep); }
RuntimeValue rt_string_to_int(RuntimeValue s) { return (RuntimeValue)rt_string_to_int_lenient((int64_t)s); }
RuntimeValue rt_option_map(RuntimeValue o, RuntimeValue f) { (void)o; (void)f; return NIL_VALUE; }
RuntimeValue rt_file_read_text(RuntimeValue p) { (void)p; return NIL_VALUE; }
RuntimeValue rt_file_read_text_rv(RuntimeValue p) { (void)p; return NIL_VALUE; }
RuntimeValue rt_file_write_text(RuntimeValue a, RuntimeValue b) { (void)a;(void)b; return NIL_VALUE; }
RuntimeValue rt_file_append_text(RuntimeValue a, RuntimeValue b) { (void)a;(void)b; return NIL_VALUE; }
RuntimeValue rt_file_open(RuntimeValue a, RuntimeValue b) { (void)a;(void)b; return NIL_VALUE; }
RuntimeValue rt_file_close(RuntimeValue a) { (void)a; return NIL_VALUE; }
RuntimeValue rt_file_remove(RuntimeValue a) { (void)a; return NIL_VALUE; }
RuntimeValue rt_file_find(RuntimeValue a, RuntimeValue b) { (void)a;(void)b; return NIL_VALUE; }
RuntimeValue rt_file_get_size(RuntimeValue a) { (void)a; return ENCODE_INT(0); }
RuntimeValue rt_file_canonicalize(RuntimeValue a) { (void)a; return NIL_VALUE; }
RuntimeValue rt_file_hash(RuntimeValue a) { (void)a; return NIL_VALUE; }
RuntimeValue rt_file_read_lines(RuntimeValue a) { (void)a; return NIL_VALUE; }
RuntimeValue rt_write_file(RuntimeValue a, RuntimeValue b) { (void)a;(void)b; return NIL_VALUE; }
RuntimeValue rt_cli_file_exists(RuntimeValue a) { (void)a; return ENCODE_INT(0); }
RuntimeValue rt_process_execute(RuntimeValue a, RuntimeValue b) { (void)a;(void)b; return NIL_VALUE; }
RuntimeValue rt_process_exists(RuntimeValue a) { (void)a; return ENCODE_INT(0); }
RuntimeValue rt_process_is_running(RuntimeValue a) { (void)a; return ENCODE_INT(0); }
RuntimeValue rt_process_run_with_limits(RuntimeValue a, RuntimeValue b, RuntimeValue c, RuntimeValue d) { (void)a;(void)b;(void)c;(void)d; return NIL_VALUE; }
RuntimeValue rt_process_spawn_async(RuntimeValue a, RuntimeValue b) { (void)a;(void)b; return NIL_VALUE; }
RuntimeValue rt_cli_print(RuntimeValue v) { rt_print(v); return NIL_VALUE; }
RuntimeValue rt_cli_println(RuntimeValue v) { rt_print(v); serial_puts("\r\n"); return NIL_VALUE; }
RuntimeValue rt_cli_eprint(RuntimeValue v) { rt_print(v); return NIL_VALUE; }
RuntimeValue rt_cli_eprintln(RuntimeValue v) { rt_print(v); serial_puts("\r\n"); return NIL_VALUE; }
RuntimeValue rt_eprint_value(RuntimeValue v) { rt_print(v); return NIL_VALUE; }
RuntimeValue rt_eprintln_value(RuntimeValue v) { rt_print(v); serial_puts("\r\n"); return NIL_VALUE; }
RuntimeValue rt_cstring_to_text(RuntimeValue p) { (void)p; return NIL_VALUE; }
RuntimeValue rt_profiler_is_active(void) { return ENCODE_INT(0); }

RuntimeValue rt_value_compare(RuntimeValue a, RuntimeValue b) {
    int64_t va = (int64_t)a; int64_t vb = (int64_t)b;
    if (va < vb) return ENCODE_INT(-1); if (va > vb) return ENCODE_INT(1); return ENCODE_INT(0);
}

RuntimeValue rt_profiler_record_call(RuntimeValue a, RuntimeValue b) { (void)a;(void)b; return NIL_VALUE; }
RuntimeValue rt_profiler_record_return(RuntimeValue a) { (void)a; return NIL_VALUE; }

const char *rt_interp_cstr(RuntimeValue v);
RuntimeValue serial_println(RuntimeValue val) {
    const char *s = rt_interp_cstr(val);
    if (s) {
        serial_puts(s);
    } else {
        rt_print(val);
    }
    serial_puts("\r\n");
    return NIL_VALUE;
}

/* Exit-probe vector: 16 slots, each skips the faulting instruction and
 * erets. Installed by rt_qemu_exit_success so the exit can PROBE the SMC
 * PSCI SYSTEM_OFF path — under KVM the SMC is serviced and the VM powers
 * off (never returns); under TCG the SMC takes an in-guest synchronous
 * exception (QEMU's TCG does not service PSCI there), the skip vector
 * advances ELR past the SMC, and execution falls through to the
 * semihosting HLT, which QEMU's translator hooks. Placed in .text so any
 * linker script that keeps .text collects it; 2KB-aligned for VBAR_EL1. */
__asm__(
    ".balign 2048\n\t"
    ".globl rt_exit_probe_vectors\n\t"
    "rt_exit_probe_vectors:\n\t"
    ".rept 16\n\t"
    "  mrs x17, elr_el1\n\t"
    "  add x17, x17, #4\n\t"
    "  msr elr_el1, x17\n\t"
    "  eret\n\t"
    ".balign 128\n\t"
    ".endr\n\t"
);
extern uint8_t rt_exit_probe_vectors[];

RuntimeValue rt_qemu_exit_success(void) {
    /* Accelerator-agnostic exit. Neither CurrentEL nor any guest-readable
     * register distinguishes TCG from KVM (both run this guest at EL1), and
     * the two accelerators need opposite instructions:
     *   KVM: SMC PSCI SYSTEM_OFF is serviced and powers the VM off; the
     *        semihosting HLT vectors into the guest ("FAULT @", ESR EC=0)
     *        and parks until the host-side timeout kills QEMU.
     *   TCG: QEMU's translator hooks the HLT; a bare SMC faults (EC=0).
     * So: mask interrupts, install the skip-probe vector, try SMC first
     * (KVM never comes back), then HLT (TCG never comes back). If neither
     * is intercepted the skips chain into the WFE loop below. */
    uint64_t vec = (uint64_t)(uintptr_t)rt_exit_probe_vectors;
    __asm__ volatile("msr daifset, #0xF" ::: "memory");
    __asm__ volatile("msr vbar_el1, %0\n\tisb" :: "r"(vec) : "memory");
    __asm__ volatile(
        "movz x0, #0x0008\n\t"
        "movk x0, #0x8400, lsl #16\n\t"
        "smc #0\n\t"
        ::: "x0", "memory"
    );
    __asm__ volatile(
        "mrs x1, sctlr_el1\n\t"
        "bic x1, x1, #1\n\t"
        "msr sctlr_el1, x1\n\t"
        "isb\n\t"
        "mov x0, #0x18\n\t"
        "hlt #0xF000\n\t"
        ::: "x0", "x1", "memory"
    );
    for (;;) __asm__ volatile("wfe");
    return NIL_VALUE;
}

#define S0(n) RuntimeValue n(void) { \
    serial_puts("FATAL: unimplemented rt function: " #n "\n"); \
    for(;;) __asm__ volatile("wfe"); \
    return 0; \
}
#define S1(n) RuntimeValue n(RuntimeValue a) { \
    (void)a; \
    serial_puts("FATAL: unimplemented rt function: " #n "\n"); \
    for(;;) __asm__ volatile("wfe"); \
    return 0; \
}
#define S2(n) RuntimeValue n(RuntimeValue a, RuntimeValue b) { \
    (void)a; (void)b; \
    serial_puts("FATAL: unimplemented rt function: " #n "\n"); \
    for(;;) __asm__ volatile("wfe"); \
    return 0; \
}
#define S3(n) RuntimeValue n(RuntimeValue a, RuntimeValue b, RuntimeValue c) { \
    (void)a; (void)b; (void)c; \
    serial_puts("FATAL: unimplemented rt function: " #n "\n"); \
    for(;;) __asm__ volatile("wfe"); \
    return 0; \
}
#define S4(n) RuntimeValue n(RuntimeValue a, RuntimeValue b, RuntimeValue c, RuntimeValue d) { \
    (void)a; (void)b; (void)c; (void)d; \
    serial_puts("FATAL: unimplemented rt function: " #n "\n"); \
    for(;;) __asm__ volatile("wfe"); \
    return 0; \
}
#define S5(n) RuntimeValue n(RuntimeValue a, RuntimeValue b, RuntimeValue c, RuntimeValue d, RuntimeValue e) { \
    (void)a; (void)b; (void)c; (void)d; (void)e; \
    serial_puts("FATAL: unimplemented rt function: " #n "\n"); \
    for(;;) __asm__ volatile("wfe"); \
    return 0; \
}

S1(rt_to_float)

RuntimeValue rt_array_reverse(RuntimeValue a) {
    if (!IS_HEAP(a)) return a;
    RuntimeArray *arr = (RuntimeArray *)DECODE_PTR(a);
    if (!arr || arr->hdr.type != HEAP_ARRAY || arr->len <= 1) return a;
    for (uint64_t i = 0; i < arr->len / 2; i++) {
        RuntimeValue tmp = arr->items[i];
        arr->items[i] = arr->items[arr->len - 1 - i];
        arr->items[arr->len - 1 - i] = tmp;
    }
    return a;
}
RuntimeValue rt_array_sort(RuntimeValue a) {
    if (!IS_HEAP(a)) return a;
    RuntimeArray *arr = (RuntimeArray *)DECODE_PTR(a);
    if (!arr || arr->hdr.type != HEAP_ARRAY || arr->len <= 1) return a;
    for (uint64_t i = 1; i < arr->len; i++) {
        RuntimeValue key = arr->items[i];
        int64_t kv = IS_INT(key) ? DECODE_INT(key) : (int64_t)key;
        uint64_t j = i;
        while (j > 0) {
            int64_t pv = IS_INT(arr->items[j - 1]) ? DECODE_INT(arr->items[j - 1]) : (int64_t)arr->items[j - 1];
            if (pv <= kv) break;
            arr->items[j] = arr->items[j - 1];
            j--;
        }
        arr->items[j] = key;
    }
    return a;
}
S3(rt_array_insert)
S2(rt_array_sort_by)
S2(rt_array_map)
S2(rt_array_filter)
S3(rt_array_reduce)
S2(rt_array_for_each)
S2(rt_array_find)
S2(rt_array_find_index)
S2(rt_array_every)
S2(rt_array_some)
S1(rt_array_flatten)
RuntimeValue rt_array_fill(RuntimeValue a, RuntimeValue v) {
    if (!IS_HEAP(a)) return a;
    RuntimeArray *arr = (RuntimeArray *)DECODE_PTR(a);
    if (!arr || arr->hdr.type != HEAP_ARRAY) return a;
    for (uint64_t i = 0; i < arr->len; i++) arr->items[i] = v;
    return a;
}
S2(rt_array_zip)
S1(rt_array_uniq)
S1(rt_array_compact)

RuntimeValue rt_file_read(RuntimeValue path) { (void)path; return rt_string_from_cstr(""); }
S2(rt_file_write)
RuntimeValue rt_file_exists(RuntimeValue path) { (void)path; return 0; }
S1(rt_file_delete)
S2(rt_file_append)
RuntimeValue rt_file_size(RuntimeValue path) { (void)path; return 0; }
S2(rt_file_copy)
S2(rt_file_move)
S2(rt_file_rename)
RuntimeValue rt_file_is_dir(RuntimeValue path) { (void)path; return 0; }
RuntimeValue rt_file_is_file(RuntimeValue path) { (void)path; return 0; }
RuntimeValue rt_file_read_bytes(RuntimeValue path) { (void)path; return rt_array_new((RuntimeValue)1); }
S2(rt_file_write_bytes)
S1(rt_file_stat)
RuntimeValue rt_file_realpath(RuntimeValue path) { return path; }

RuntimeValue rt_dir_list(RuntimeValue path) { (void)path; return rt_array_new((RuntimeValue)1); }
S1(rt_dir_create)
S1(rt_dir_create_all)
RuntimeValue rt_dir_exists(RuntimeValue path) { (void)path; return 0; }
S1(rt_dir_remove)
S1(rt_dir_remove_all)
RuntimeValue rt_dir_cwd(void) { return rt_string_from_cstr("/"); }
S1(rt_dir_chdir)
RuntimeValue rt_dir_home(void) { return rt_string_from_cstr("/"); }
RuntimeValue rt_dir_temp(void) { return rt_string_from_cstr("/tmp"); }

S2(rt_process_run)
S3(rt_process_run_timeout)
S1(rt_process_spawn)
S1(rt_process_kill)
S1(rt_process_wait)
RuntimeValue rt_process_pid(void) { return 1; }
RuntimeValue rt_cli_get_args(RuntimeValue a) { (void)a; return rt_array_new((RuntimeValue)1); }
RuntimeValue rt_cli_args(void) { return rt_array_new((RuntimeValue)1); }
/* rt_exit_code — no parent process yet, always reports 0 (no prior exit). */
RuntimeValue rt_exit_code(void) { return ENCODE_INT(0); }
/* rt_exit — matches hosted signature `extern "C" fn rt_exit(code: i32) -> !`
 * (src/compiler_rust/runtime/src/value/ffi/env_process.rs). Simple code
 * passes a raw i32 (not a tagged RuntimeValue). Disable all interrupts,
 * print an exit marker to the PL011 UART, then spin on wfi so QEMU can
 * detect the halt via its GIC idle-detection path. */
__attribute__((noreturn))
void rt_exit(int32_t code) {
    __asm__ volatile("msr daifset, #0xf"); /* mask all DAIF interrupts */
    int64_t c = (int64_t)code;
    serial_puts("[exit] rt_exit(");
    serial_put_dec(c);
    serial_puts(") -- halting\r\n");
    /* PSCI SYSTEM_OFF (SMC64 #0x84000008) — powers off the QEMU virt machine.
     * If the firmware does not support PSCI the smc is a no-op and we fall
     * through to the wfi loop, which is the correct safe-halt behaviour. */
    __asm__ volatile(
        "mov x0, #0x84000000\n"
        "movk x0, #0x0008\n"
        "smc #0\n"
        ::: "x0", "memory"
    );
    for (;;) { __asm__ volatile("wfi"); }
}
/* Freestanding in-memory environment table (32 slots). */
#define BAREMETAL_ENV_MAX 32
static RuntimeValue g_bm_env_keys[BAREMETAL_ENV_MAX];
static RuntimeValue g_bm_env_vals[BAREMETAL_ENV_MAX];
static uint32_t g_bm_env_len = 0;

int64_t rt_text_eq_any(int64_t left, int64_t right);
RuntimeValue rt_env_get(RuntimeValue key) {
    for (uint32_t i = 0; i < g_bm_env_len; i++) {
        if (rt_text_eq_any((int64_t)g_bm_env_keys[i], (int64_t)key)) return g_bm_env_vals[i];
    }
    return rt_string_from_cstr("");
}
RuntimeValue rt_env_set(RuntimeValue key, RuntimeValue val) {
    for (uint32_t i = 0; i < g_bm_env_len; i++) {
        if (rt_text_eq_any((int64_t)g_bm_env_keys[i], (int64_t)key)) {
            g_bm_env_vals[i] = val;
            return 1;
        }
    }
    if (g_bm_env_len < BAREMETAL_ENV_MAX) {
        g_bm_env_keys[g_bm_env_len] = key;
        g_bm_env_vals[g_bm_env_len] = val;
        g_bm_env_len++;
        return 1;
    }
    return 0;
}
RuntimeValue rt_env_all(void) { return rt_map_new(); }

/* --- std.sys.args FFI: present-but-empty on ARM64 until Phase 2 wires
 * argv through syscall 13. Returning 0 / "" / [] keeps std.sys.args.args()
 * callable from baremetal code without unresolved-symbol link errors.
 * Signatures match the Simple-side extern declarations at
 *   src/compiler_rust/lib/std/src/sys/args.spl:6-8
 *   rt_args_count() -> i32       (raw i32, not RuntimeValue)
 *   rt_args_get(i32) -> text     (raw i32 index, heap-tagged text)
 *   rt_args_all()  -> List<text> (heap-tagged array). */
int32_t      rt_args_count(void)          { return 0; }
RuntimeValue rt_args_get(int32_t index)   { (void)index; return rt_string_from_cstr(""); }
RuntimeValue rt_args_all(void)            { return rt_array_new(ENCODE_INT(0)); }

/* --- std.io stdout/stderr: emit Simple-string bytes to PL011 UART.
 * On SimpleOS the UART is the shared stdout/stderr sink (no tty/pty layer
 * yet); both names route to the same physical path. This replaces the
 * missing stubs so std.io.Stdout / std.io.Stderr and
 * host/sys_simple.rt_stdout_write callers actually produce output.
 * Signature matches hosted: RuntimeValue rt_stdout_write(RuntimeValue data). */
static RuntimeValue rt_serial_write_value(RuntimeValue data) {
    if (IS_HEAP(data)) {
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
RuntimeValue rt_stdout_write(RuntimeValue data) { return rt_serial_write_value(data); }
RuntimeValue rt_stdout_flush(RuntimeValue a)    { (void)a; return NIL_VALUE; }
RuntimeValue rt_stderr_write(RuntimeValue data) { return rt_serial_write_value(data); }
RuntimeValue rt_stderr_flush(RuntimeValue a)    { (void)a; return NIL_VALUE; }
RuntimeValue rt_stdin_read(RuntimeValue a)      { (void)a; return rt_string_from_cstr(""); }
RuntimeValue rt_stdin_read_byte(RuntimeValue a, RuntimeValue b) { (void)a; (void)b; return ENCODE_INT(-1); }
RuntimeValue rt_stdin_read_char(RuntimeValue a) { (void)a; return rt_string_from_cstr(""); }
RuntimeValue rt_stdin_read_line(RuntimeValue a, RuntimeValue b) { (void)a; (void)b; return rt_string_from_cstr(""); }
RuntimeValue rt_terminal_clear(RuntimeValue a)  { (void)a; return NIL_VALUE; }
RuntimeValue rt_terminal_set_cursor(RuntimeValue a, RuntimeValue b, RuntimeValue c) { (void)a; (void)b; (void)c; return NIL_VALUE; }

double rt_math_abs(double x) {
    return x < 0.0 ? -x : x;
}
double rt_math_floor(double x) {
#if defined(__aarch64__)
    double r;
    __asm__("frintm %d0, %d1" : "=w"(r) : "w"(x));
    return r;
#else
    int64_t i = (int64_t)x;
    return (double)(x < (double)i ? i - 1 : i);
#endif
}
double rt_math_ceil(double x) {
#if defined(__aarch64__)
    double r;
    __asm__("frintp %d0, %d1" : "=w"(r) : "w"(x));
    return r;
#else
    int64_t i = (int64_t)x;
    return (double)(x > (double)i ? i + 1 : i);
#endif
}
double rt_math_round(double x) {
#if defined(__aarch64__)
    double r;
    __asm__("frinta %d0, %d1" : "=w"(r) : "w"(x));
    return r;
#else
    return x >= 0.0 ? rt_math_floor(x + 0.5) : rt_math_ceil(x - 0.5);
#endif
}
double rt_math_sqrt(double x) {
    if (x <= 0.0) return x == 0.0 ? 0.0 : (0.0 / 0.0);
#if defined(__aarch64__)
    double r;
    __asm__("fsqrt %d0, %d1" : "=w"(r) : "w"(x));
    return r;
#else
    double g = x;
    for (int i = 0; i < 32; i++) g = 0.5 * (g + x / g);
    return g;
#endif
}
double rt_math_min(double a, double b) { return a < b ? a : b; }
double rt_math_max(double a, double b) { return a > b ? a : b; }
double rt_math_pi(void) { return 3.14159265358979323846; }
double rt_math_e(void)  { return 2.71828182845904523536; }
double rt_math_inf(void) { return 1.0e308 * 10.0; }
double rt_math_nan(void) { return 0.0 / 0.0; }
static uint64_t g_bm_rand_state = 0x9e3779b97f4a7c15ULL;
double rt_math_random(void) {
    g_bm_rand_state = g_bm_rand_state * 6364136223846793005ULL + 1442695040888963407ULL;
    return (double)(g_bm_rand_state >> 11) * (1.0 / 9007199254740992.0);
}
double rt_math_sin(double x) {
    const double PI = 3.14159265358979323846;
    const double TWO_PI = 6.28318530717958647692;
    x = x - rt_math_floor((x + PI) / TWO_PI) * TWO_PI;
    if (x > PI * 0.5) x = PI - x;
    else if (x < -PI * 0.5) x = -PI - x;
    double x2 = x * x;
    double term = x;
    double sum = x;
    for (int k = 1; k <= 9; k++) {
        term = -term * x2 / (double)((2 * k) * (2 * k + 1));
        sum += term;
    }
    return sum;
}
double rt_math_cos(double x) {
    return rt_math_sin(x + 1.57079632679489661923);
}
double rt_math_tan(double x) {
    double c = rt_math_cos(x);
    return c == 0.0 ? 0.0 : rt_math_sin(x) / c;
}
double rt_math_exp(double x) {
    if (x > 709.0) return rt_math_inf();
    if (x < -709.0) return 0.0;
    const double LN2 = 0.69314718055994530942;
    int64_t k = (int64_t)rt_math_round(x / LN2);
    double r = x - (double)k * LN2;
    double term = 1.0, sum = 1.0;
    for (int i = 1; i <= 16; i++) {
        term *= r / (double)i;
        sum += term;
    }
    if (k > 0) { for (int64_t i = 0; i < k; i++) sum *= 2.0; }
    else if (k < 0) { for (int64_t i = 0; i < -k; i++) sum *= 0.5; }
    return sum;
}
double rt_math_log(double x) {
    if (x <= 0.0) return x == 0.0 ? -rt_math_inf() : rt_math_nan();
    const double LN2 = 0.69314718055994530942;
    int64_t k = 0;
    while (x >= 2.0) { x *= 0.5; k++; }
    while (x < 1.0)  { x *= 2.0; k--; }
    double y = (x - 1.0) / (x + 1.0);
    double y2 = y * y;
    double term = y;
    double sum = y;
    for (int i = 3; i <= 25; i += 2) {
        term *= y2;
        sum += term / (double)i;
    }
    return 2.0 * sum + (double)k * LN2;
}
double rt_math_log2(double x) { return rt_math_log(x) * 1.44269504088896340736; }
double rt_math_log10(double x) { return rt_math_log(x) * 0.43429448190325182765; }
double rt_math_pow(double a, double b) {
    if (b == 0.0) return 1.0;
    if (a == 0.0) return 0.0;
    if (a < 0.0) {
        int64_t bi = (int64_t)b;
        if ((double)bi == b) {
            double r = rt_math_exp(b * rt_math_log(-a));
            return (bi & 1) ? -r : r;
        }
        return rt_math_nan();
    }
    return rt_math_exp(b * rt_math_log(a));
}
double rt_math_atan(double x) {
    const double HALF_PI = 1.57079632679489661923;
    int neg = x < 0.0;
    if (neg) x = -x;
    int inv = x > 1.0;
    if (inv) x = 1.0 / x;
    double x2 = x * x;
    double term = x, sum = x;
    for (int i = 1; i <= 15; i++) {
        term = -term * x2;
        sum += term / (double)(2 * i + 1);
    }
    if (inv) sum = HALF_PI - sum;
    return neg ? -sum : sum;
}
double rt_math_atan2(double y, double x) {
    const double PI = 3.14159265358979323846;
    if (x > 0.0) return rt_math_atan(y / x);
    if (x < 0.0) return rt_math_atan(y / x) + (y >= 0.0 ? PI : -PI);
    return y > 0.0 ? PI * 0.5 : (y < 0.0 ? -PI * 0.5 : 0.0);
}
double rt_math_asin(double x) {
    if (x < -1.0 || x > 1.0) return rt_math_nan();
    return rt_math_atan2(x, rt_math_sqrt(1.0 - x * x));
}
double rt_math_acos(double x) {
    if (x < -1.0 || x > 1.0) return rt_math_nan();
    return 1.57079632679489661923 - rt_math_asin(x);
}
_Bool rt_math_is_nan(double x) { return x != x; }
_Bool rt_math_is_inf(double x) {
    double inf = 1.0e308 * 10.0;
    return x == inf || x == -inf;
}
_Bool rt_math_is_finite(double x) {
    return !rt_math_is_nan(x) && !rt_math_is_inf(x);
}

RuntimeValue rt_port_outb(RuntimeValue p, RuntimeValue v) { (void)p; (void)v; return NIL_VALUE; }
RuntimeValue rt_port_outw(RuntimeValue p, RuntimeValue v) { (void)p; (void)v; return NIL_VALUE; }
RuntimeValue rt_port_outl(RuntimeValue p, RuntimeValue v) { (void)p; (void)v; return NIL_VALUE; }
RuntimeValue rt_port_inb(RuntimeValue p) { (void)p; return ENCODE_INT(0); }
RuntimeValue rt_port_inw(RuntimeValue p) { (void)p; return ENCODE_INT(0); }
RuntimeValue rt_port_inl(RuntimeValue p) { (void)p; return ENCODE_INT(0); }
RuntimeValue rt_port_io_wait(void) { return NIL_VALUE; }

RuntimeValue rt_hlt(void) { __asm__ volatile("wfe"); return NIL_VALUE; }
RuntimeValue rt_sti(void) { __asm__ volatile("msr daifclr, #0xF"); return NIL_VALUE; }
RuntimeValue rt_cli(void) { __asm__ volatile("msr daifset, #0xF"); return NIL_VALUE; }
S1(rt_lgdt) S1(rt_lidt) S1(rt_ltr)
/* Drop the cached translation of one plain address, in every address space and
 * on every processor. Bits 47:44 of the operand are a level hint, not address. */
RuntimeValue rt_invlpg(RuntimeValue a)
{
    uint64_t page = ((uint64_t)a >> 12) & 0xFFFFFFFFFFFULL;
    __asm__ volatile("dsb ishst\ntlbi vaae1is, %0\ndsb ish\nisb" : : "r"(page) : "memory");
    return NIL_VALUE;
}
S0(rt_read_cr0) S1(rt_write_cr0) S1(rt_read_cr2) S1(rt_read_cr3) S1(rt_write_cr3)
S0(rt_read_cr4) S1(rt_write_cr4) S1(rt_read_msr) S2(rt_write_msr) S0(rt_cpuid) S0(rt_rdtsc)

/* Shared modules can retain x86 address-space calls in a target closure.
 * Reaching one on ARM is an architecture violation, not a successful zero. */
uint64_t rt_read_cr3_raw(void)
{
    serial_puts("[arm64-runtime] forbidden x86 CR3 read\r\n");
    for (;;) __asm__ volatile("wfe");
}

void rt_write_cr3_raw(uint64_t value)
{
    (void)value;
    serial_puts("[arm64-runtime] forbidden x86 CR3 write\r\n");
    for (;;) __asm__ volatile("wfe");
}

S2(rt_register_isr) S1(rt_send_eoi) S0(rt_get_interrupt_flag)

S0(rt_time_now_nanos) S0(rt_time_monotonic)
S1(rt_sleep_ms) S1(rt_timer_create) S1(rt_timer_cancel)

S2(rt_net_connect) S1(rt_net_listen) S2(rt_net_send) S1(rt_net_recv) S1(rt_net_close)
S2(rt_net_bind) S1(rt_net_accept) S2(rt_net_set_timeout) S1(rt_net_get_addr)

S2(rt_http_get) S3(rt_http_post) S3(rt_http_put) S3(rt_http_patch)
S2(rt_http_delete) S2(rt_http_request) S3(rt_http_request_full) S2(rt_http_set_header)

S1(rt_json_parse) S1(rt_json_stringify) S2(rt_json_get) S3(rt_json_set)
S1(rt_json_keys) S1(rt_json_values) S1(rt_json_is_object) S1(rt_json_is_array)

S2(ffi_regex_is_match) S2(ffi_regex_find) S2(ffi_regex_find_all)
S2(ffi_regex_replace) S3(ffi_regex_replace_all) S1(ffi_regex_compile)

S1(rt_bdd_describe_start) S1(rt_bdd_describe_end) S2(rt_bdd_it_start) S1(rt_bdd_it_end)
S1(rt_expect) S2(rt_expect_eq) S2(rt_expect_ne) S2(rt_expect_gt) S2(rt_expect_lt)
S1(rt_expect_nil) S1(rt_expect_not_nil) S1(rt_expect_true) S1(rt_expect_false)
S2(rt_expect_contains) S2(rt_expect_throws)
S0(rt_bdd_suite_start) S0(rt_bdd_suite_end) S0(rt_bdd_report)

RuntimeValue rt_hash(RuntimeValue val) {
    uint64_t h = 14695981039346656037ULL;
    if (IS_INT(val)) { int64_t n = DECODE_INT(val); for (int i = 0; i < 8; i++) { h ^= (uint8_t)(n & 0xFF); h *= 1099511628211ULL; n >>= 8; } }
    else if (IS_HEAP(val)) { HeapHeader *hdr = (HeapHeader *)DECODE_PTR(val);
        if (hdr && hdr->type == HEAP_STRING) { RuntimeString *s = (RuntimeString *)hdr; for (uint32_t i = 0; i < s->len; i++) { h ^= (uint8_t)s->data[i]; h *= 1099511628211ULL; } }
        else { uint64_t p = (uint64_t)(uintptr_t)hdr; for (int i = 0; i < 8; i++) { h ^= (uint8_t)(p & 0xFF); h *= 1099511628211ULL; p >>= 8; } }
    }
    return ENCODE_INT((int64_t)(h >> 3));
}
RuntimeValue rt_hash_combine(RuntimeValue h1, RuntimeValue h2) {
    int64_t a = DECODE_INT(h1); int64_t b = DECODE_INT(h2);
    uint64_t combined = (uint64_t)a ^ ((uint64_t)b + 0x9e3779b97f4a7c15ULL + ((uint64_t)a << 6) + ((uint64_t)a >> 2));
    return ENCODE_INT((int64_t)(combined >> 3));
}

RuntimeValue rt_debug_print(RuntimeValue val) { serial_puts("[DEBUG] "); rt_print_value(val); serial_putchar('\r'); serial_putchar('\n'); return NIL_VALUE; }
RuntimeValue rt_debug_dump(RuntimeValue val) {
    serial_puts("[DUMP] raw="); serial_put_hex((uint64_t)val); serial_puts(" tag="); serial_put_dec((int64_t)((uint64_t)val & TAG_MASK));
    if (IS_INT(val)) { serial_puts(" int="); serial_put_dec(DECODE_INT(val)); }
    else if (IS_HEAP(val)) { HeapHeader *h = (HeapHeader *)DECODE_PTR(val); serial_puts(" heap_type="); serial_put_dec(h ? (int64_t)h->type : -1); }
    serial_putchar('\r'); serial_putchar('\n'); return NIL_VALUE;
}
RuntimeValue rt_debug_break(void) { serial_puts("[BREAK] debug break\r\n"); return NIL_VALUE; }

RuntimeValue rt_function_not_found(RuntimeValue name_ptr, RuntimeValue name_len) {
    serial_puts("[WARN] unresolved fn: ");
    if (name_ptr) { const char *p = (const char *)(uintptr_t)name_ptr; int64_t len = (int64_t)name_len;
        for (int64_t i = 0; i < len && i < 128; i++) serial_putchar(p[i]); }
    serial_puts("\r\n"); return NIL_VALUE;
}

RuntimeValue rt_assert(RuntimeValue cond) {
    if (IS_INT(cond) && DECODE_INT(cond)) return NIL_VALUE;
    if (IS_HEAP(cond)) return NIL_VALUE;
    serial_puts("[ASSERT] assertion failed\r\n"); for (;;) __asm__ volatile("wfe"); return NIL_VALUE;
}

RuntimeValue rt_assert_eq(RuntimeValue a, RuntimeValue b) {
    if (rt_native_eq(a, b)) return NIL_VALUE;
    serial_puts("[ASSERT_EQ] "); rt_print_value(a); serial_puts(" != "); rt_print_value(b); serial_puts("\r\n");
    for (;;) __asm__ volatile("wfe"); return NIL_VALUE;
}

RuntimeValue rt_assert_ne(RuntimeValue a, RuntimeValue b) {
    if (!rt_native_eq(a, b)) return NIL_VALUE;
    serial_puts("[ASSERT_NE] values are equal: "); rt_print_value(a); serial_puts("\r\n");
    for (;;) __asm__ volatile("wfe"); return NIL_VALUE;
}

RuntimeValue rt_abort(RuntimeValue msg) {
    serial_puts("[ABORT] "); rt_print_value(msg); serial_puts("\r\n");
    for (;;) __asm__ volatile("wfe"); return NIL_VALUE;
}

RuntimeValue rt_gc_collect(void) { return NIL_VALUE; }
RuntimeValue rt_gc_disable(void) { return NIL_VALUE; }
RuntimeValue rt_gc_enable(void) { return NIL_VALUE; }
RuntimeValue rt_gc_stats(void) { return NIL_VALUE; }

S1(rt_thread_create) S1(rt_thread_join)
RuntimeValue rt_thread_yield(void) { return NIL_VALUE; }
RuntimeValue rt_thread_current(void) { return ENCODE_INT(0); }
int64_t rt_time_now_ms(void) { return (int64_t)rt_time_now_unix_micros() / 1000; }
void rt_thread_sleep(int64_t millis)
{
    if (millis <= 0) return;
    int64_t start = (int64_t)rt_time_now_unix_micros();   /* whole ms could end 1 ms early */
    while (((int64_t)rt_time_now_unix_micros() - start) / 1000 < millis) __asm__ volatile("yield");
}

/* Boxed RuntimeValue mutex (was a FATAL S-stub: module inits -- e.g. the
 * scheduler_types identity allocator and friends -- create these before
 * spl_start). Spinlock + wfe/sev: correct on the 4-vCPU guest and for the
 * single-threaded init phase. Contract per
 * src/lib/nogc_sync_mut/concurrent/mutex.spl: lock returns the protected
 * value (nil = stale/foreign handle), try_lock returns nil when contended,
 * unlock stores new_value and returns 1 (0 = invalid handle). */
typedef struct { uint64_t locked; RuntimeValue value; } Arm64RtMutex;

RuntimeValue rt_mutex_new(RuntimeValue initial) {
    Arm64RtMutex *m = (Arm64RtMutex *)calloc(1, sizeof(Arm64RtMutex));
    if (!m) return NIL_VALUE;
    m->locked = 0;
    m->value = initial;
    return ENCODE_PTR(m);
}

RuntimeValue rt_mutex_lock(RuntimeValue handle) {
    if (!IS_HEAP(handle)) return NIL_VALUE;
    Arm64RtMutex *m = (Arm64RtMutex *)DECODE_PTR(handle);
    if (!m) return NIL_VALUE;
    while (__atomic_exchange_n(&m->locked, 1, __ATOMIC_ACQUIRE) != 0)
        __asm__ volatile("wfe");
    return m->value;
}

RuntimeValue rt_mutex_try_lock(RuntimeValue handle) {
    if (!IS_HEAP(handle)) return NIL_VALUE;
    Arm64RtMutex *m = (Arm64RtMutex *)DECODE_PTR(handle);
    if (!m) return NIL_VALUE;
    if (__atomic_exchange_n(&m->locked, 1, __ATOMIC_ACQUIRE) != 0)
        return NIL_VALUE;
    return m->value;
}

RuntimeValue rt_mutex_unlock(RuntimeValue handle, RuntimeValue new_value) {
    if (!IS_HEAP(handle)) return ENCODE_INT(0);
    Arm64RtMutex *m = (Arm64RtMutex *)DECODE_PTR(handle);
    if (!m) return ENCODE_INT(0);
    m->value = new_value;
    __atomic_store_n(&m->locked, 0, __ATOMIC_RELEASE);
    __asm__ volatile("sev");
    return ENCODE_INT(1);
}
S0(rt_condvar_new) S1(rt_condvar_wait) S1(rt_condvar_notify) S1(rt_condvar_notify_all)

S0(rt_channel_new) S2(rt_channel_send) S1(rt_channel_recv) S1(rt_channel_try_recv) S1(rt_channel_close)

S1(rt_async_spawn) S1(rt_async_await)
RuntimeValue rt_async_yield(void) { return NIL_VALUE; }
S2(rt_async_select)

S1(rt_base64_encode) S1(rt_base64_decode) S1(rt_hex_encode) S1(rt_hex_decode)
S1(rt_utf8_encode) S1(rt_utf8_decode) S1(rt_url_encode) S1(rt_url_decode)

S1(rt_sha256) S1(rt_sha512) S1(rt_md5) S2(rt_hmac_sha256)

S1(rt_object_new) S2(rt_object_get) S3(rt_object_set) S2(rt_object_has) S2(rt_object_delete)
S1(rt_object_keys) S1(rt_object_values) S1(rt_object_freeze) S1(rt_object_clone)

S1(rt_error_new) S1(rt_error_message) S1(rt_error_code) S1(rt_error_stack)
S2(rt_result_ok) S2(rt_result_err) S1(rt_result_is_ok) S1(rt_result_is_err)
S1(rt_result_unwrap) S2(rt_result_unwrap_or)

S1(rt_weak_ref) S1(rt_weak_deref) S2(rt_closure_call) S1(rt_closure_bind)
/* list.remove(i) and dict.remove(k) of a receiver whose kind the compiler does
 * not know. The index is tagged. */
RuntimeValue rt_collection_remove(RuntimeValue receiver, RuntimeValue key)
{
    if (IS_HEAP(receiver) && ((HeapHeader *)DECODE_PTR(receiver))->type == HEAP_ARRAY)
        return IS_INT(key) ? rt_array_remove(receiver, DECODE_INT(key)) : NIL_VALUE;
    return rt_dict_remove(receiver, key);
}

/* MMIO — use RAW addresses (not DECODE_INT) to match x86_64 convention.
 * Simple code passes MMIO addresses as raw u64 values. */
RuntimeValue rt_mmio_read_u8(RuntimeValue addr) { return (RuntimeValue)(uint64_t)*(volatile uint8_t *)(uintptr_t)(uint64_t)addr; }
RuntimeValue rt_mmio_read_u16(RuntimeValue addr) { return (RuntimeValue)(uint64_t)*(volatile uint16_t *)(uintptr_t)(uint64_t)addr; }
RuntimeValue rt_mmio_read_u32(RuntimeValue addr) {
    uint64_t raw = (uint64_t)addr;
    if ((raw >= 0x0A000000ULL && raw <= 0x0A004000ULL) ||
        (raw >= 0x14000000ULL && raw <= 0x14008000ULL)) {
        serial_puts("[mmio32] addr=");
        serial_put_hex(raw);
        serial_puts("\r\n");
    }
    return (RuntimeValue)(uint64_t)*(volatile uint32_t *)(uintptr_t)raw;
}
RuntimeValue rt_mmio_read_u64(RuntimeValue addr) { return (RuntimeValue)*(volatile uint64_t *)(uintptr_t)(uint64_t)addr; }
RuntimeValue rt_mmio_write_u8(RuntimeValue addr, RuntimeValue val) { *(volatile uint8_t *)(uintptr_t)(uint64_t)addr = (uint8_t)(uint64_t)val; return NIL_VALUE; }
RuntimeValue rt_mmio_write_u16(RuntimeValue addr, RuntimeValue val) { *(volatile uint16_t *)(uintptr_t)(uint64_t)addr = (uint16_t)(uint64_t)val; return NIL_VALUE; }
RuntimeValue rt_mmio_write_u32(RuntimeValue addr, RuntimeValue val) { *(volatile uint32_t *)(uintptr_t)(uint64_t)addr = (uint32_t)(uint64_t)val; return NIL_VALUE; }
RuntimeValue rt_mmio_write_u64(RuntimeValue addr, RuntimeValue val) { *(volatile uint64_t *)(uintptr_t)(uint64_t)addr = (uint64_t)val; return NIL_VALUE; }

#define SIMPLEOS_ARM_VIRTIO_BLK_MMIO_BASE_DEFAULT 0x0A003E00ULL
static uint8_t g_arm_virtq_storage[8192] __attribute__((aligned(4096)));
static uint8_t g_arm_virtio_blk_dma_storage[1024] __attribute__((aligned(512)));
static uint16_t g_arm_virtq_last_used_idx = 0;
static uint64_t g_arm_virtio_blk_mmio_base = SIMPLEOS_ARM_VIRTIO_BLK_MMIO_BASE_DEFAULT;
static uint32_t g_arm_virtio_blk_debug_reads = 0;
static uint64_t g_arm_fat32_bps = 0;
static uint64_t g_arm_fat32_spc = 0;
static uint64_t g_arm_fat32_reserved = 0;
static uint64_t g_arm_fat32_fats = 0;
static uint64_t g_arm_fat32_fat_size = 0;
static uint64_t g_arm_fat32_root_cluster = 0;

RuntimeValue rt_arm_array_get_byte_u32(RuntimeValue arr, RuntimeValue idx_val);

RuntimeValue rt_arm_virtq_base(void)
{
    return (RuntimeValue)(uint64_t)(uintptr_t)g_arm_virtq_storage;
}

RuntimeValue rt_arm_virtio_blk_queue_base(void)
{
    return (RuntimeValue)(uint64_t)(uintptr_t)g_arm_virtq_storage;
}

RuntimeValue rt_arm_virtio_blk_dma_base(void)
{
    return (RuntimeValue)(uint64_t)(uintptr_t)g_arm_virtio_blk_dma_storage;
}

RuntimeValue rt_arm_virtio_blk_set_mmio_base(RuntimeValue base_val)
{
    g_arm_virtio_blk_mmio_base = (uint64_t)base_val;
    return NIL_VALUE;
}

/* The offsets of the three parts of the queue assume this many entries. */
#define ARM_BLK_QUEUE_SIZE 128U

RuntimeValue rt_arm_virtio_blk_configure_queue(RuntimeValue version_val)
{
    uint32_t version = (uint32_t)(uint64_t)version_val;
    uint64_t queue = (uint64_t)(uintptr_t)g_arm_virtq_storage;
    volatile uint32_t *mmio = (volatile uint32_t *)(uintptr_t)g_arm_virtio_blk_mmio_base;
    mmio[0x030U / 4U] = 0U;
    mmio[0x038U / 4U] = ARM_BLK_QUEUE_SIZE;
    if (version == 1U) {
        mmio[0x028U / 4U] = 4096U;
        mmio[0x03cU / 4U] = 4096U;
        mmio[0x040U / 4U] = (uint32_t)(queue >> 12);
    } else {
        mmio[0x080U / 4U] = (uint32_t)(queue & 0xffffffffULL);
        mmio[0x084U / 4U] = (uint32_t)(queue >> 32);
        mmio[0x090U / 4U] = (uint32_t)((queue + 2048ULL) & 0xffffffffULL);
        mmio[0x094U / 4U] = (uint32_t)((queue + 2048ULL) >> 32);
        mmio[0x0a0U / 4U] = (uint32_t)((queue + 4096ULL) & 0xffffffffULL);
        mmio[0x0a4U / 4U] = (uint32_t)((queue + 4096ULL) >> 32);
        mmio[0x044U / 4U] = 1U;
    }
    __asm__ volatile("dsb sy" ::: "memory");
    return NIL_VALUE;
}

RuntimeValue rt_arm_virtio_blk_mmio_read_u32(RuntimeValue off)
{
    uint64_t decoded = (uint64_t)off;
    return (RuntimeValue)(uint64_t)*(volatile uint32_t *)(uintptr_t)(g_arm_virtio_blk_mmio_base + decoded);
}
RuntimeValue rt_arm_virtio_blk_mmio_read_u64(RuntimeValue off)
{
    uint64_t decoded = (uint64_t)off;
    return (RuntimeValue)*(volatile uint64_t *)(uintptr_t)(g_arm_virtio_blk_mmio_base + decoded);
}
RuntimeValue rt_arm_virtio_blk_mmio_write_u32(RuntimeValue off, RuntimeValue val)
{
    uint64_t decoded = (uint64_t)off;
    uint32_t raw_val = (uint32_t)(uint64_t)val;
    *(volatile uint32_t *)(uintptr_t)(g_arm_virtio_blk_mmio_base + decoded) = raw_val;
    __asm__ volatile("dsb sy" ::: "memory");
    return NIL_VALUE;
}

RuntimeValue rt_wfe(void) { __asm__ volatile("wfe"); return NIL_VALUE; }
RuntimeValue rt_wfi(void) { __asm__ volatile("wfi"); return NIL_VALUE; }
RuntimeValue rt_sev(void) { __asm__ volatile("sev"); return NIL_VALUE; }
RuntimeValue rt_isb(void) { __asm__ volatile("isb"); return NIL_VALUE; }
RuntimeValue rt_dsb(void) { __asm__ volatile("dsb sy"); return NIL_VALUE; }
RuntimeValue rt_dmb(void) { __asm__ volatile("dmb sy"); return NIL_VALUE; }
RuntimeValue rt_enable_interrupts(void) { __asm__ volatile("msr daifclr, #0xF"); return NIL_VALUE; }
RuntimeValue rt_disable_interrupts(void) { __asm__ volatile("msr daifset, #0xF"); return NIL_VALUE; }
S1(rt_read_sysreg) S2(rt_write_sysreg)

uint64_t g_fb_addr = 0;
uint64_t g_fb_w = 0;
uint64_t g_fb_h = 768;
static volatile uint64_t g_gui_simd_fill_hits = 0;
static volatile uint64_t g_gui_simd_fill_chunks = 0;
static volatile uint64_t g_gui_simd_fill_tail_pixels = 0;
static volatile uint64_t g_gui_simd_fill_scalar_parity_checks = 0;
static volatile uint64_t g_gui_simd_fill_scalar_parity_failures = 0;

RuntimeValue rt_arm64_cpu_yield(void)
{
#if defined(__aarch64__)
    __asm__ volatile("yield" ::: "memory");
#endif
    return 0;
}

RuntimeValue rt_arm64_heap_used_bytes(void)
{
    return (RuntimeValue)_heap_state.live_bytes;
}

RuntimeValue rt_string_new_literal(RuntimeValue data, RuntimeValue len_val);

int64_t rt_arm64_ramfb_scanout_checksum(uint64_t fb_addr, uint32_t width, uint32_t height, uint32_t stride)
{
    if (fb_addr == 0ULL || width == 0u || height == 0u) return 0;
    uint64_t row_bytes = (uint64_t)width * 4ULL;
    if ((uint64_t)stride < row_bytes || (stride & 3u) != 0u) return 0;
    uint64_t last_row_off = (uint64_t)(height - 1u) * (uint64_t)stride;
    if (last_row_off > 0x7FFFFFFFULL - row_bytes) return 0;
    uint64_t sum = 0;
    for (uint32_t row = 0; row < height; row++) {
        const volatile uint32_t *p = (const volatile uint32_t *)(uintptr_t)(fb_addr + (uint64_t)row * (uint64_t)stride);
        for (uint32_t col = 0; col < width; col++) {
            sum += (uint64_t)(p[col] & 0x7FFFFFFFu);
        }
        sum %= 2147483647ULL;
    }
    return sum == 0ULL ? 1 : (int64_t)sum;
}

static inline void _arm64_release_ring_array(RuntimeArray *a)
{
    if (!a) return;
#ifdef SIMPLEOS_ARM64_HOSTED_ARRAY_ABI
    if (a->items) {
        free(a->items);
        a->items = (RuntimeValue *)0;
    }
    a->len = 0;
    a->cap = 0;
#else
    a->hdr.type = 0;
    a->len = 0;
    a->cap = 0;
    free(a);
#endif
}

RuntimeValue rt_arm64_baremetal_read_pixels_with_source(RuntimeValue self_rv)
{
    /* Fast direct-RAM readback for BaremetalBackend.read_pixels_with_source:
     * copies w*h pixels from g_fb_addr in a single pass (~2 ms vs ~4500 ms
     * in Simple), computes the exact engine2d_pixel_checksum simultaneously,
     * and bounds live un-freed readbacks to a 4-slot ring so callers that
     * discard Engine2DReadback never leak 6.3 MiB per frame. */
    uintptr_t self_addr = (uintptr_t)((self_rv & 7ULL) == 1ULL ? (self_rv & ~7ULL) : self_rv);
    int32_t w = *(const int32_t *)(self_addr + 8u);
    int32_t h = *(const int32_t *)(self_addr + 16u);
    int64_t total = (int64_t)w * (int64_t)h;
    if (w <= 0 || h <= 0 || total <= 0 || !g_fb_addr ||
        (uint32_t)w > g_fb_w || (uint32_t)h > g_fb_h) {
        RuntimeValue empty = rt_array_new((RuntimeValue)0);
        RuntimeValue src_none = rt_string_new_literal((RuntimeValue)(uintptr_t)"not_requested", 13);
        int64_t *rb = (int64_t *)rt_alloc(48);
        rb[0] = (int64_t)empty; rb[1] = (int64_t)src_none;
        rb[2] = 0; rb[3] = 0; rb[4] = 0; rb[5] = 0;
        return (RuntimeValue)(uintptr_t)rb;
    }
    static RuntimeArray *g_rb_ring[4] = { 0, 0, 0, 0 };
    static uint32_t g_rb_ring_pos = 0;
    uint32_t slot = g_rb_ring_pos++ & 3u;
    if (g_rb_ring[slot]) {
        _arm64_release_ring_array(g_rb_ring[slot]);
        g_rb_ring[slot] = (RuntimeArray *)0;
    }
    RuntimeArray *arr = _arm64_array_alloc((size_t)total);
    if (!arr) return NIL_VALUE;
    arr->len = (uint32_t)total;
    if ((size_t)total * sizeof(RuntimeValue) >= LARGE_ALLOC_MIN) {
        g_rb_ring[slot] = arr;
    }
    const volatile uint32_t *fb = (const volatile uint32_t *)(uintptr_t)g_fb_addr;
    uint64_t sum = 0;
    RuntimeValue *out = arr->items;
    if ((uint32_t)w == g_fb_w) {
        for (int64_t i = 0; i < total; i++) {
            uint32_t px = fb[i];
            out[i] = ENCODE_INT(px);
            sum += (uint64_t)px;
        }
    } else {
        int64_t dst_i = 0;
        for (int32_t y = 0; y < h; y++) {
            const volatile uint32_t *row = fb + (uint64_t)y * g_fb_w;
            for (int32_t x = 0; x < w; x++) {
                uint32_t px = row[x];
                out[dst_i++] = ENCODE_INT(px);
                sum += (uint64_t)px;
            }
        }
    }
    int64_t checksum = (int64_t)(sum % 2147483647ULL);
    RuntimeValue src_fb = rt_string_new_literal((RuntimeValue)(uintptr_t)"framebuffer_surface", 19);
    int64_t *rb = (int64_t *)rt_alloc(48);
    rb[0] = (int64_t)ENCODE_PTR(arr);
    rb[1] = (int64_t)src_fb;
    rb[2] = 0;
    rb[3] = 0;
    rb[4] = total;
    rb[5] = checksum;
    return (RuntimeValue)(uintptr_t)rb;
}

RuntimeValue rt_arm64_baremetal_read_pixels_region(RuntimeValue self_rv, int32_t rx, int32_t ry, int32_t rw, int32_t rh)
{
    /* Direct cropped sub-rectangle readback from g_fb_addr: eliminates the
     * default RenderBackend.read_pixels_region's 6.3 MiB full-screen copy
     * and bounds live un-freed region arrays to an 8-slot recycled ring. */
    uintptr_t self_addr = (uintptr_t)((self_rv & 7ULL) == 1ULL ? (self_rv & ~7ULL) : self_rv);
    int32_t fb_w = *(const int32_t *)(self_addr + 8u);
    int32_t fb_h = *(const int32_t *)(self_addr + 16u);
    if (fb_w <= 0 || fb_h <= 0 || rw <= 0 || rh <= 0 || !g_fb_addr) {
        return rt_array_new((RuntimeValue)0);
    }
    if ((uint32_t)fb_w > g_fb_w) fb_w = (int32_t)g_fb_w;
    if ((uint32_t)fb_h > g_fb_h) fb_h = (int32_t)g_fb_h;
    int64_t total = (int64_t)rw * (int64_t)rh;
    if (total <= 0 || total > 0x1000000) return rt_array_new((RuntimeValue)0);
    static RuntimeArray *g_reg_ring[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
    static uint32_t g_reg_ring_pos = 0;
    uint32_t slot = g_reg_ring_pos++ & 7u;
    if (g_reg_ring[slot]) {
        _arm64_release_ring_array(g_reg_ring[slot]);
        g_reg_ring[slot] = (RuntimeArray *)0;
    }
    RuntimeArray *arr = _arm64_array_alloc((size_t)total);
    if (!arr) return rt_array_new((RuntimeValue)0);
    arr->len = (uint32_t)total;
    if ((size_t)total * sizeof(RuntimeValue) >= LARGE_ALLOC_MIN) {
        g_reg_ring[slot] = arr;
    }
    const volatile uint32_t *fb = (const volatile uint32_t *)(uintptr_t)g_fb_addr;
    RuntimeValue *out = arr->items;
    for (int32_t dy = 0; dy < rh; dy++) {
        int32_t sy = ry + dy;
        RuntimeValue *dst_row = out + (int64_t)dy * (int64_t)rw;
        if (sy < 0 || sy >= fb_h) {
            for (int32_t dx = 0; dx < rw; dx++) dst_row[dx] = 0;
            continue;
        }
        const volatile uint32_t *src_row = fb + (uint64_t)sy * g_fb_w;
        for (int32_t dx = 0; dx < rw; dx++) {
            int32_t sx = rx + dx;
            dst_row[dx] = (sx >= 0 && sx < fb_w && (uint32_t)sx < g_fb_w)
                ? ENCODE_INT(src_row[sx]) : 0;
        }
    }
    return ENCODE_PTR(arr);
}

RuntimeValue rt_arm64_heap_alloc_count(void)
{
    return (RuntimeValue)g_heap_alloc_count;
}

RuntimeValue rt_time_now_monotonic_ms(void)
{
#if defined(__aarch64__)
    uint64_t cnt = 0, freq = 0;
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(cnt));
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(freq));
    if (freq > 0) {
        return (RuntimeValue)((cnt * 1000ULL) / freq);
    }
#endif
    return 0;
}

const char *rt_interp_cstr(RuntimeValue v)
{
    RuntimeString *s = decode_string(v);
    if (s) return s->data;
    if (_rt_is_non_string_heap_obj(v)) return NULL;
    if (!_arm64_is_mapped_cstr_ptr((uintptr_t)v)) return NULL;
    return (const char *)(uintptr_t)v;
}

RuntimeValue rt_gui_set_fb_size(RuntimeValue addr, RuntimeValue w, RuntimeValue h)
{
    g_fb_addr = (uint64_t)addr;
    g_fb_w = (uint64_t)w;
    g_fb_h = (uint64_t)h ? (uint64_t)h : 768ULL;
    serial_puts("[GUI] set_fb addr=");
    serial_put_hex(g_fb_addr);
    serial_puts(" w=");
    serial_put_dec((int64_t)g_fb_w);
    serial_puts(" h=");
    serial_put_dec((int64_t)g_fb_h);
    serial_puts("\r\n");
    return 0;
}

RuntimeValue rt_gui_set_fb(RuntimeValue addr, RuntimeValue w)
{
    return rt_gui_set_fb_size(addr, w, g_fb_h ? g_fb_h : 768ULL);
}

RuntimeValue rt_gui_hline(RuntimeValue y_val, RuntimeValue x_val, RuntimeValue count_val, RuntimeValue color_val)
{
    if (!g_fb_addr || !g_fb_w) return 0;
    int64_t y = (int64_t)y_val;
    int64_t x = (int64_t)x_val;
    int64_t n = (int64_t)count_val;
    uint32_t c = (uint32_t)(uint64_t)color_val;
    if (y < 0 || (uint64_t)y >= g_fb_h || n <= 0) return 0;
    if (x < 0) { n += x; x = 0; }
    if (n <= 0 || (uint64_t)x >= g_fb_w) return 0;
    if ((uint64_t)x + (uint64_t)n > g_fb_w) n = (int64_t)(g_fb_w - (uint64_t)x);
    volatile uint32_t *dst = (volatile uint32_t *)(uintptr_t)g_fb_addr + (uint64_t)y * g_fb_w + (uint64_t)x;
    if (n > 0 && (((uintptr_t)dst) & 7ULL) != 0ULL) {
        *dst++ = c;
        n--;
    }
    if (n >= 2) {
        uint64_t pair = (uint64_t)c | ((uint64_t)c << 32);
        volatile uint64_t *dst64 = (volatile uint64_t *)dst;
        while (n >= 2) {
            *dst64++ = pair;
            n -= 2;
        }
        dst = (volatile uint32_t *)dst64;
    }
    if (n > 0) {
        *dst = c;
    }
    return 1;
}

RuntimeValue rt_gui_blend_span4(RuntimeValue xy, RuntimeValue src, RuntimeValue src_offset, RuntimeValue count) { (void)xy;(void)src;(void)src_offset;(void)count; return 0; }

static inline uint32_t _arm64_unbox_pixel(RuntimeValue slot)
{
    /* `[u32]` slots are tagged, as in the hosted, x86_64 and riscv64
     * runtimes: compiled code pushes rt_value_u64(v). Never store raw words. */
    return (uint32_t)(uint64_t)rt_value_as_u64(slot);
}

#include "../../common/pixel_blend.h"

static inline uint32_t _arm64_blend_pixel(uint32_t sp, uint32_t dp)
{
    return simpleos_blend_pixel(sp, dp, 0);
}

RuntimeValue rt_gui_blend_span8(RuntimeValue framebuffer_addr, RuntimeValue width,
                                RuntimeValue height, RuntimeValue pitch,
                                RuntimeValue xy, RuntimeValue src,
                                RuntimeValue src_offset, RuntimeValue count)
{
    uint64_t fb_addr = (uint64_t)framebuffer_addr;
    uint32_t fb_w = (uint32_t)(uint64_t)width;
    uint32_t fb_h = (uint32_t)(uint64_t)height;
    uint32_t fb_pitch = (uint32_t)(uint64_t)pitch;
    uint32_t x = (uint32_t)((uint64_t)xy >> 32);
    uint32_t y = (uint32_t)(uint64_t)xy;
    int64_t off = (int64_t)src_offset;
    int64_t n = (int64_t)count;
    if (!fb_addr || !g_fb_addr || fb_addr != g_fb_addr) return 0;
    if (!fb_w || !fb_h || fb_pitch < fb_w * 4u || (fb_pitch & 3u) != 0u) return 0;
    if (fb_h > g_fb_h) g_fb_h = fb_h;
    if (x >= fb_w || y >= fb_h || off < 0 || n <= 0) return 0;
    if ((uint64_t)n > (uint64_t)(fb_w - x)) return 0;
    if (!IS_HEAP(src)) return 0;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(src);
    if (!a || a->hdr.type != HEAP_ARRAY) return 0;
    if ((uint64_t)off > a->len || (uint64_t)n > a->len - (uint64_t)off) return 0;
    volatile uint32_t *dst = (volatile uint32_t *)(uintptr_t)(fb_addr + (uint64_t)y * fb_pitch + (uint64_t)x * 4ULL);
    const RuntimeValue *items = a->items + off;
    for (int64_t i = 0; i < n; i++) {
        uint32_t sp = _arm64_unbox_pixel(items[i]);
        uint32_t sa = sp >> 24;
        if (sa == 0u) continue;
        if (sa == 255u) {
            dst[i] = sp;
            continue;
        }
        uint32_t dp = dst[i];
        dst[i] = _arm64_blend_pixel(sp, dp);
    }
    return 1;
}

RuntimeValue rt_gui_blend_rect8(RuntimeValue framebuffer_addr, RuntimeValue xy, RuntimeValue wh, RuntimeValue color)
{
    return simpleos_blend_scanout_rect(g_fb_addr, g_fb_w, g_fb_h, g_fb_w * 4u,
        (uint64_t)framebuffer_addr, (uint64_t)xy, (uint64_t)wh, (uint32_t)(uint64_t)color);
}

int64_t rt_simpleos_socket_connect_bytes(uint64_t fd, int64_t sockaddr) { (void)fd; (void)sockaddr; return -38; }
int64_t rt_simpleos_socket_send_bytes(uint64_t fd, int64_t data) { (void)fd; (void)data; return -38; }
int64_t rt_simpleos_socket_recv_bytes(uint64_t fd, int64_t out, uint64_t max_len) { (void)fd; (void)out; (void)max_len; return -38; }

/*
 * Read-only execution receipts for the compositor evidence adapter.  These
 * values are written only by rt_gui_fill4's runtime-owned kernel; callers
 * cannot manufacture a hit by selecting the NEON dispatch path.
 */
RuntimeValue rt_gui_simd_fill_hits(void) { return (RuntimeValue)g_gui_simd_fill_hits; }
RuntimeValue rt_gui_simd_fill_chunks(void) { return (RuntimeValue)g_gui_simd_fill_chunks; }
RuntimeValue rt_gui_simd_fill_tail_pixels(void) { return (RuntimeValue)g_gui_simd_fill_tail_pixels; }
RuntimeValue rt_gui_simd_fill_scalar_parity(void)
{
    return g_gui_simd_fill_scalar_parity_checks > 0
        && g_gui_simd_fill_scalar_parity_failures == 0;
}
RuntimeValue rt_gui_simd_fill_enabled(void)
{
#if defined(__aarch64__)
    return 1;
#else
    return 0;
#endif
}

static void rt_gui_scalar_fill4(uint32_t dst[4], uint32_t color)
{
    for (uint32_t i = 0; i < 4u; i++)
        dst[i] = color;
}

RuntimeValue rt_gui_fill4(RuntimeValue xy, RuntimeValue wh, RuntimeValue color, RuntimeValue u)
{
    if (!g_fb_addr || !g_fb_w) { (void)xy;(void)wh;(void)color;(void)u; return 0; }
    uint32_t px = (uint32_t)((uint64_t)xy >> 32);
    uint32_t py = (uint32_t)((uint64_t)xy & 0xFFFFFFFF);
    uint32_t pw = (uint32_t)((uint64_t)wh >> 32);
    uint32_t ph = (uint32_t)((uint64_t)wh & 0xFFFFFFFF);
    uint32_t c = (uint32_t)(uint64_t)color;
    volatile uint32_t *fb = (volatile uint32_t *)(uintptr_t)g_fb_addr;
    uint64_t x_limit64 = (uint64_t)px + (uint64_t)pw;
    uint64_t y_limit64 = (uint64_t)py + (uint64_t)ph;
    uint32_t x_limit = x_limit64 < g_fb_w ? (uint32_t)x_limit64 : (uint32_t)g_fb_w;
    uint32_t y_limit = y_limit64 < g_fb_h ? (uint32_t)y_limit64 : (uint32_t)g_fb_h;
    uint64_t call_chunks = 0;
    uint64_t call_tail = 0;

    if (px >= x_limit || py >= y_limit) return 0;
    for (uint32_t row = py; row < y_limit; row++) {
        volatile uint32_t *dst = fb + (uint64_t)row * g_fb_w + px;
        uint32_t remaining = x_limit - px;
#if defined(__aarch64__)
        if (remaining >= 4u) {
            if (g_gui_simd_fill_scalar_parity_checks == 0) {
                uint32_t scalar_reference[4];
                rt_gui_scalar_fill4(scalar_reference, c);
                __asm__ volatile(
                    "dup v0.4s, %w1\n\t"
                    "st1 {v0.4s}, [%0]"
                    :
                    : "r" (dst), "r" (c)
                    : "v0", "memory");
                for (uint32_t i = 0; i < 4u; i++) {
                    if (dst[i] != scalar_reference[i])
                        g_gui_simd_fill_scalar_parity_failures++;
                }
                g_gui_simd_fill_scalar_parity_checks++;
                dst += 4;
                remaining -= 4u;
                call_chunks++;
            }
            if (remaining >= 4u) {
                uint32_t chunks = remaining >> 2;
                volatile uint32_t *p = dst;
                uint32_t n = chunks;
                __asm__ volatile(
                    "dup v0.4s, %w2\n\t"
                    "1:\n\t"
                    "st1 {v0.4s}, [%0], #16\n\t"
                    "subs %w1, %w1, #1\n\t"
                    "b.ne 1b\n\t"
                    : "+r" (p), "+r" (n)
                    : "r" (c)
                    : "v0", "cc", "memory");
                dst = p;
                remaining -= chunks << 2;
                call_chunks += chunks;
            }
        }
#endif
        while (remaining > 0u) {
            *dst++ = c;
            remaining--;
            call_tail++;
        }
    }
    if (call_chunks > 0) {
        g_gui_simd_fill_hits++;
        g_gui_simd_fill_chunks += call_chunks;
    }
    g_gui_simd_fill_tail_pixels += call_tail;
    return 0;
}

RuntimeValue rt_gui_render_desktop(RuntimeValue u1, RuntimeValue u2) { (void)u1;(void)u2; return 0; }

/*
 * ARM64 QEMU virt VirtIO-input transport (restored from 88aac2ffe28~1)
 */
#define ARM64_VIRTIO_MMIO_BASE        0x0a000000ULL
#define ARM64_VIRTIO_MMIO_STRIDE      0x200ULL
#define ARM64_VIRTIO_MMIO_SLOTS       32U
#define ARM64_VIRTIO_MAGIC            0x74726976U
#define ARM64_VIRTIO_INPUT_DEVICE_ID  18U
#define ARM64_VIRTIO_QUEUE_SIZE       32U
#define ARM64_VIRTIO_DMA_WINDOW_BEGIN 0x40000000ULL
#define ARM64_VIRTIO_DMA_WINDOW_END   0x80000000ULL

#define VINPUT_MMIO_MAGIC             0x000U
#define VINPUT_MMIO_VERSION           0x004U
#define VINPUT_MMIO_DEVICE_ID         0x008U
#define VINPUT_MMIO_DEVICE_FEATURES   0x010U
#define VINPUT_MMIO_DEVICE_FEATURES_SEL 0x014U
#define VINPUT_MMIO_DRIVER_FEATURES   0x020U
#define VINPUT_MMIO_DRIVER_FEATURES_SEL 0x024U
#define VINPUT_MMIO_QUEUE_SEL         0x030U
#define VINPUT_MMIO_QUEUE_NUM_MAX     0x034U
#define VINPUT_MMIO_QUEUE_NUM         0x038U
#define VINPUT_MMIO_QUEUE_READY       0x044U
#define VINPUT_MMIO_QUEUE_NOTIFY      0x050U
#define VINPUT_MMIO_INTERRUPT_STATUS  0x060U
#define VINPUT_MMIO_INTERRUPT_ACK     0x064U
#define VINPUT_MMIO_STATUS            0x070U
#define VINPUT_MMIO_QUEUE_DESC_LOW    0x080U
#define VINPUT_MMIO_QUEUE_DESC_HIGH   0x084U
#define VINPUT_MMIO_QUEUE_AVAIL_LOW   0x090U
#define VINPUT_MMIO_QUEUE_AVAIL_HIGH  0x094U
#define VINPUT_MMIO_QUEUE_USED_LOW    0x0a0U
#define VINPUT_MMIO_QUEUE_USED_HIGH   0x0a4U

#define VINPUT_STATUS_ACKNOWLEDGE     1U
#define VINPUT_STATUS_DRIVER          2U
#define VINPUT_STATUS_DRIVER_OK       4U
#define VINPUT_STATUS_FEATURES_OK     8U
#define VINPUT_STATUS_DEVICE_NEEDS_RESET 64U
#define VINPUT_STATUS_FAILED          128U
#define VINPUT_DESC_F_WRITE           2U

#define VIRTIO_INPUT_CFG_EV_BITS      0x11U
#define VINPUT_EV_KEY                 0x01U
#define VINPUT_EV_REL                 0x02U
#define VINPUT_REL_X                  0x00U
#define VINPUT_REL_Y                  0x01U
#define VINPUT_KEY_A                  30U
#define VINPUT_BTN_LEFT               0x110U

struct arm64_vinput_virtq_desc {
    uint64_t addr;
    uint32_t len;
    uint16_t flags;
    uint16_t next;
};

struct arm64_vinput_virtq_avail {
    uint16_t flags;
    uint16_t idx;
    uint16_t ring[ARM64_VIRTIO_QUEUE_SIZE];
};

struct arm64_vinput_virtq_used_elem {
    uint32_t id;
    uint32_t len;
};

struct arm64_vinput_virtq_used {
    uint16_t flags;
    uint16_t idx;
    struct arm64_vinput_virtq_used_elem ring[ARM64_VIRTIO_QUEUE_SIZE];
};

struct arm64_virtio_input_event {
    uint16_t type;
    uint16_t code;
    uint32_t value;
};

struct arm64_virtio_input_device {
    uint64_t base;
    uint16_t last_used_idx;
    uint16_t next_avail_idx;
    uint8_t kind;
    uint8_t ready;
    struct arm64_vinput_virtq_desc desc[ARM64_VIRTIO_QUEUE_SIZE];
    struct arm64_vinput_virtq_avail avail;
    struct arm64_vinput_virtq_used used;
    struct arm64_virtio_input_event events[ARM64_VIRTIO_QUEUE_SIZE];
} __attribute__((aligned(4096)));

static struct arm64_virtio_input_device g_arm64_virtio_input_devices[2]
    __attribute__((aligned(4096)));
static uint32_t g_arm64_virtio_input_ready_mask = 0;
static uint16_t g_arm64_virtio_input_type = 0;
static uint16_t g_arm64_virtio_input_code = 0;
static uint32_t g_arm64_virtio_input_value = 0;
static uint32_t g_arm64_virtio_input_device_kind = 0;
static uint32_t g_arm64_virtio_input_irq_status = 0;

static inline volatile uint32_t *arm64_virtio_reg32(uint64_t base, uint32_t off)
{
    return (volatile uint32_t *)(uintptr_t)(base + (uint64_t)off);
}

static inline void arm64_virtio_fence(void)
{
    __asm__ volatile("dmb sy" ::: "memory");
}

static inline void arm64_virtio_dma_acquire(void)
{
    __asm__ volatile("dmb oshld" ::: "memory");
}

static inline void arm64_virtio_dma_release(void)
{
    __asm__ volatile("dmb oshst" ::: "memory");
}

static void arm64_virtio_input_mark_failed(volatile uint32_t *mmio)
{
    uint32_t status = mmio[VINPUT_MMIO_STATUS / 4U];
    mmio[VINPUT_MMIO_STATUS / 4U] = arm64_virtio_status_fail(status, VINPUT_STATUS_FAILED);
}

static int arm64_virtio_input_wait_reset(volatile uint32_t *mmio)
{
    for (uint32_t poll = 0; poll < ARM64_VIRTIO_RESET_POLLS; ++poll) {
        if (mmio[VINPUT_MMIO_STATUS / 4U] == 0U) return 1;
    }
    arm64_virtio_input_mark_failed(mmio);
    return 0;
}

static int arm64_virtio_input_has_bit(uint64_t base, uint8_t event_type, uint16_t bit)
{
    volatile uint8_t *cfg = (volatile uint8_t *)(uintptr_t)(base + 0x100ULL);
    cfg[0] = VIRTIO_INPUT_CFG_EV_BITS;
    cfg[1] = event_type;
    arm64_virtio_fence();
    uint8_t bytes = cfg[2];
    uint32_t byte_index = (uint32_t)bit / 8U;
    if (bytes == 0U || byte_index >= bytes || byte_index >= 128U) return 0;
    return (cfg[8U + byte_index] & (uint8_t)(1U << ((uint32_t)bit & 7U))) != 0U;
}

static uint8_t arm64_virtio_input_kind(uint64_t base)
{
    int has_rel_x = arm64_virtio_input_has_bit(base, VINPUT_EV_REL, VINPUT_REL_X);
    int has_rel_y = arm64_virtio_input_has_bit(base, VINPUT_EV_REL, VINPUT_REL_Y);
    int has_left = arm64_virtio_input_has_bit(base, VINPUT_EV_KEY, VINPUT_BTN_LEFT);
    if (has_rel_x && has_rel_y && has_left) return 2U; /* relative pointer */
    if (arm64_virtio_input_has_bit(base, VINPUT_EV_KEY, VINPUT_KEY_A)) return 1U; /* keyboard */
    return 0U;
}

static int arm64_virtio_input_start_device(struct arm64_virtio_input_device *dev,
                                           uint64_t base, uint8_t kind)
{
    volatile uint32_t *mmio = (volatile uint32_t *)(uintptr_t)base;
    if (mmio[VINPUT_MMIO_MAGIC / 4U] != ARM64_VIRTIO_MAGIC ||
        mmio[VINPUT_MMIO_VERSION / 4U] != 2U ||
        mmio[VINPUT_MMIO_DEVICE_ID / 4U] != ARM64_VIRTIO_INPUT_DEVICE_ID) return 0;

    mmio[VINPUT_MMIO_STATUS / 4U] = 0U;
    arm64_virtio_fence();
    if (!arm64_virtio_input_wait_reset(mmio)) return 0;
    uint32_t status = arm64_virtio_status_add(0U, VINPUT_STATUS_ACKNOWLEDGE);
    mmio[VINPUT_MMIO_STATUS / 4U] = status;
    status = arm64_virtio_status_add(mmio[VINPUT_MMIO_STATUS / 4U], VINPUT_STATUS_DRIVER);
    mmio[VINPUT_MMIO_STATUS / 4U] = status;
    mmio[VINPUT_MMIO_DEVICE_FEATURES_SEL / 4U] = 1U;
    uint32_t features_hi = mmio[VINPUT_MMIO_DEVICE_FEATURES / 4U];
    if ((features_hi & 1U) == 0U) {
        arm64_virtio_input_mark_failed(mmio);
        return 0;
    }
    mmio[VINPUT_MMIO_DRIVER_FEATURES_SEL / 4U] = 0U;
    mmio[VINPUT_MMIO_DRIVER_FEATURES / 4U] = 0U;
    mmio[VINPUT_MMIO_DRIVER_FEATURES_SEL / 4U] = 1U;
    mmio[VINPUT_MMIO_DRIVER_FEATURES / 4U] = 1U; /* VIRTIO_F_VERSION_1 */
    status = arm64_virtio_status_add(mmio[VINPUT_MMIO_STATUS / 4U], VINPUT_STATUS_FEATURES_OK);
    mmio[VINPUT_MMIO_STATUS / 4U] = status;
    status = mmio[VINPUT_MMIO_STATUS / 4U];
    if ((status & VINPUT_STATUS_FEATURES_OK) == 0U ||
        arm64_virtio_status_rejected(
            status, VINPUT_STATUS_FAILED, VINPUT_STATUS_DEVICE_NEEDS_RESET)) {
        arm64_virtio_input_mark_failed(mmio);
        return 0;
    }

    mmio[VINPUT_MMIO_QUEUE_SEL / 4U] = 0U;
    if (mmio[VINPUT_MMIO_QUEUE_READY / 4U] != 0U) {
        arm64_virtio_input_mark_failed(mmio);
        return 0;
    }
    uint32_t max_queue = mmio[VINPUT_MMIO_QUEUE_NUM_MAX / 4U];
    uint64_t desc_addr = (uint64_t)(uintptr_t)&dev->desc[0];
    uint64_t avail_addr = (uint64_t)(uintptr_t)&dev->avail;
    uint64_t used_addr = (uint64_t)(uintptr_t)&dev->used;
    uint64_t event_addr = (uint64_t)(uintptr_t)&dev->events[0];
    if (!arm64_virtio_queue_shape_valid(
            ARM64_VIRTIO_QUEUE_SIZE, max_queue,
            desc_addr, sizeof(dev->desc),
            avail_addr, sizeof(dev->avail),
            used_addr, sizeof(dev->used),
            event_addr, sizeof(dev->events),
            ARM64_VIRTIO_DMA_WINDOW_BEGIN, ARM64_VIRTIO_DMA_WINDOW_END)) {
        arm64_virtio_input_mark_failed(mmio);
        return 0;
    }
    __builtin_memset(dev, 0, sizeof(*dev));
    dev->base = base;
    dev->kind = kind;
    for (uint32_t i = 0; i < ARM64_VIRTIO_QUEUE_SIZE; ++i) {
        dev->desc[i].addr = (uint64_t)(uintptr_t)&dev->events[i];
        dev->desc[i].len = sizeof(struct arm64_virtio_input_event);
        dev->desc[i].flags = VINPUT_DESC_F_WRITE;
        dev->desc[i].next = 0U;
        dev->avail.ring[i] = (uint16_t)i;
    }
    dev->avail.idx = ARM64_VIRTIO_QUEUE_SIZE;
    dev->next_avail_idx = ARM64_VIRTIO_QUEUE_SIZE;
    arm64_virtio_fence();
    mmio[VINPUT_MMIO_QUEUE_NUM / 4U] = ARM64_VIRTIO_QUEUE_SIZE;
    mmio[VINPUT_MMIO_QUEUE_DESC_LOW / 4U] = (uint32_t)desc_addr;
    mmio[VINPUT_MMIO_QUEUE_DESC_HIGH / 4U] = (uint32_t)(desc_addr >> 32);
    mmio[VINPUT_MMIO_QUEUE_AVAIL_LOW / 4U] = (uint32_t)avail_addr;
    mmio[VINPUT_MMIO_QUEUE_AVAIL_HIGH / 4U] = (uint32_t)(avail_addr >> 32);
    mmio[VINPUT_MMIO_QUEUE_USED_LOW / 4U] = (uint32_t)used_addr;
    mmio[VINPUT_MMIO_QUEUE_USED_HIGH / 4U] = (uint32_t)(used_addr >> 32);
    mmio[VINPUT_MMIO_QUEUE_READY / 4U] = 1U;
    if (mmio[VINPUT_MMIO_QUEUE_READY / 4U] != 1U) {
        arm64_virtio_input_mark_failed(mmio);
        return 0;
    }
    status = arm64_virtio_status_add(mmio[VINPUT_MMIO_STATUS / 4U], VINPUT_STATUS_DRIVER_OK);
    mmio[VINPUT_MMIO_STATUS / 4U] = status;
    status = mmio[VINPUT_MMIO_STATUS / 4U];
    if ((status & VINPUT_STATUS_DRIVER_OK) == 0U ||
        arm64_virtio_status_rejected(
            status, VINPUT_STATUS_FAILED, VINPUT_STATUS_DEVICE_NEEDS_RESET)) {
        arm64_virtio_input_mark_failed(mmio);
        return 0;
    }
    arm64_virtio_fence();
    mmio[VINPUT_MMIO_QUEUE_NOTIFY / 4U] = 0U;
    dev->ready = 1U;
    return 1;
}

RuntimeValue rt_arm64_virtio_input_init(void)
{
    __builtin_memset(g_arm64_virtio_input_devices, 0, sizeof(g_arm64_virtio_input_devices));
    g_arm64_virtio_input_ready_mask = 0U;
    for (uint32_t slot = 0; slot < ARM64_VIRTIO_MMIO_SLOTS; ++slot) {
        uint64_t base = ARM64_VIRTIO_MMIO_BASE + (uint64_t)slot * ARM64_VIRTIO_MMIO_STRIDE;
        if (*arm64_virtio_reg32(base, VINPUT_MMIO_MAGIC) != ARM64_VIRTIO_MAGIC ||
            *arm64_virtio_reg32(base, VINPUT_MMIO_DEVICE_ID) != ARM64_VIRTIO_INPUT_DEVICE_ID) continue;
        uint8_t kind = arm64_virtio_input_kind(base);
        uint32_t mask = kind == 1U ? 1U : (kind == 2U ? 2U : 0U);
        if (mask == 0U || (g_arm64_virtio_input_ready_mask & mask) != 0U) continue;
        struct arm64_virtio_input_device *dev = &g_arm64_virtio_input_devices[kind - 1U];
        if (arm64_virtio_input_start_device(dev, base, kind)) {
            g_arm64_virtio_input_ready_mask |= mask;
            serial_puts("[virtio-input] ready kind=");
            serial_puts(kind == 1U ? "keyboard base=" : "pointer base=");
            serial_put_hex(base);
            serial_puts("\r\n");
        }
    }
    return (RuntimeValue)g_arm64_virtio_input_ready_mask;
}

static int arm64_virtio_input_poll_device(struct arm64_virtio_input_device *dev)
{
    if (!dev->ready) return 0;
    uint16_t used_idx = ARM64_DMA_READ_ONCE(dev->used.idx);
    if (used_idx == dev->last_used_idx) return 0;
    arm64_virtio_dma_acquire();
    uint16_t used_slot = dev->last_used_idx % ARM64_VIRTIO_QUEUE_SIZE;
    uint32_t used_id = ARM64_DMA_READ_ONCE(dev->used.ring[used_slot].id);
    uint32_t used_len = ARM64_DMA_READ_ONCE(dev->used.ring[used_slot].len);
    dev->last_used_idx++;
    if (used_id >= ARM64_VIRTIO_QUEUE_SIZE ||
        !arm64_virtio_event_length_valid(used_len, sizeof(struct arm64_virtio_input_event))) {
        arm64_virtio_input_mark_failed((volatile uint32_t *)(uintptr_t)dev->base);
        dev->ready = 0U;
        return 0;
    }
    uint16_t event_type = ARM64_DMA_READ_ONCE(dev->events[used_id].type);
    uint16_t event_code = ARM64_DMA_READ_ONCE(dev->events[used_id].code);
    uint32_t event_value = ARM64_DMA_READ_ONCE(dev->events[used_id].value);
    uint16_t slot = dev->next_avail_idx % ARM64_VIRTIO_QUEUE_SIZE;
    ARM64_DMA_WRITE_ONCE(dev->avail.ring[slot], (uint16_t)used_id);
    dev->next_avail_idx++;
    arm64_virtio_dma_release();
    ARM64_DMA_WRITE_ONCE(dev->avail.idx, dev->next_avail_idx);
    arm64_virtio_fence();
    *(volatile uint32_t *)(uintptr_t)(dev->base + VINPUT_MMIO_QUEUE_NOTIFY) = 0U;
    uint32_t irq = *(volatile uint32_t *)(uintptr_t)(dev->base + VINPUT_MMIO_INTERRUPT_STATUS);
    if (irq != 0U) *(volatile uint32_t *)(uintptr_t)(dev->base + VINPUT_MMIO_INTERRUPT_ACK) = irq;
    g_arm64_virtio_input_type = event_type;
    g_arm64_virtio_input_code = event_code;
    g_arm64_virtio_input_value = event_value;
    g_arm64_virtio_input_device_kind = dev->kind;
    g_arm64_virtio_input_irq_status = irq;
    return 1;
}

RuntimeValue rt_arm64_virtio_input_poll(void)
{
    if (arm64_virtio_input_poll_device(&g_arm64_virtio_input_devices[0])) return 1;
    if (arm64_virtio_input_poll_device(&g_arm64_virtio_input_devices[1])) return 1;
    return 0;
}

RuntimeValue rt_arm64_virtio_input_event_type(void) { return (RuntimeValue)g_arm64_virtio_input_type; }
RuntimeValue rt_arm64_virtio_input_event_code(void) { return (RuntimeValue)g_arm64_virtio_input_code; }
RuntimeValue rt_arm64_virtio_input_event_value(void) { return (RuntimeValue)g_arm64_virtio_input_value; }
RuntimeValue rt_arm64_virtio_input_event_device_kind(void) { return (RuntimeValue)g_arm64_virtio_input_device_kind; }
RuntimeValue rt_arm64_virtio_input_event_irq_status(void) { return (RuntimeValue)g_arm64_virtio_input_irq_status; }

RuntimeValue rt_memory_barrier(void)
{
    __asm__ volatile("dsb sy" ::: "memory");
    return NIL_VALUE;
}

static void arm64_clean_dcache_range(uint64_t addr, uint64_t size)
{
    uint64_t line = addr & ~63ULL;
    uint64_t end = (addr + size + 63ULL) & ~63ULL;
    while (line < end) {
        __asm__ volatile("dc cvac, %0" :: "r"(line) : "memory");
        line += 64ULL;
    }
    __asm__ volatile("dsb sy" ::: "memory");
}

static void arm64_invalidate_dcache_range(uint64_t addr, uint64_t size)
{
    uint64_t line = addr & ~63ULL;
    uint64_t end = (addr + size + 63ULL) & ~63ULL;
    while (line < end) {
        __asm__ volatile("dc ivac, %0" :: "r"(line) : "memory");
        line += 64ULL;
    }
    __asm__ volatile("dsb sy" ::: "memory");
}

/*
 * ARM64 QEMU virt VirtIO-MMIO network transport.
 *
 * This capsule owns only device discovery, the two bounded virtqueues, DMA
 * buffers, and completion. Ethernet/IP/TCP and socket state remain in the
 * shared Simple NetstackService. Queue state is parent-owned and every TX
 * scoped loan is completed before return; RX copies into the caller buffer.
 */
#define ARM64_VIRTIO_NET_DEVICE_ID 1U
#define ARM64_NET_QUEUE_SIZE 8U
#define ARM64_NET_BUFFER_SIZE 2048U
/* Modern VirtIO 1.0 (VIRTIO_F_VERSION_1) virtio_net_hdr_v1 is 12 bytes (adds u16 num_buffers). */
#define ARM64_NET_HEADER_SIZE 12U
#define ARM64_NET_CONFIG_BASE 0x100U
#define ARM64_NET_F_MAC 5U
#define ARM64_NET_F_STATUS 16U
#define ARM64_NET_POLL_LIMIT 1000000U
#define ARM64_VIRTIO_MMIO_BASE 0x0a000000ULL
#define ARM64_VIRTIO_MMIO_STRIDE 0x200ULL
#define ARM64_VIRTIO_MMIO_SLOTS 32U
#define ARM64_VIRTIO_MAGIC 0x74726976U

/* VirtIO MMIO v2 register offsets.  Keep this transport-local: the ARM64
 * boot runtime is freestanding and cannot borrow the hosted PCI definitions. */
#define VMMIO_MAGIC_VALUE       0x000U
#define VMMIO_MAGIC             VMMIO_MAGIC_VALUE
#define VMMIO_VERSION           0x004U
#define VMMIO_DEVICE_ID         0x008U
#define VMMIO_DEVICE_FEATURES   0x010U
#define VMMIO_DEVICE_FEATURES_SEL 0x014U
#define VMMIO_DRIVER_FEATURES   0x020U
#define VMMIO_DRIVER_FEATURES_SEL 0x024U
#define VMMIO_QUEUE_SEL         0x030U
#define VMMIO_QUEUE_NUM_MAX     0x034U
#define VMMIO_QUEUE_NUM         0x038U
#define VMMIO_QUEUE_READY       0x044U
#define VMMIO_QUEUE_NOTIFY      0x050U
#define VMMIO_INTERRUPT_STATUS  0x060U
#define VMMIO_INTERRUPT_ACK     0x064U
#define VMMIO_STATUS            0x070U
#define VMMIO_QUEUE_DESC_LOW    0x080U
#define VMMIO_QUEUE_AVAIL_LOW   0x090U
#define VMMIO_QUEUE_USED_LOW    0x0a0U

#define VIRTIO_STATUS_ACKNOWLEDGE 1U
#define VIRTIO_STATUS_DRIVER      2U
#define VIRTIO_STATUS_DRIVER_OK   4U
#define VIRTIO_STATUS_FEATURES_OK 8U
#define VIRTIO_STATUS_FAILED      128U
#define VIRTQ_DESC_F_WRITE        2U

struct arm64_virtq_desc {
    uint64_t addr;
    uint32_t len;
    uint16_t flags;
    uint16_t next;
};

struct arm64_virtq_used_elem {
    uint32_t id;
    uint32_t len;
};

struct arm64_net_avail {
    uint16_t flags;
    uint16_t idx;
    uint16_t ring[ARM64_NET_QUEUE_SIZE];
};

struct arm64_net_used {
    uint16_t flags;
    uint16_t idx;
    struct arm64_virtq_used_elem ring[ARM64_NET_QUEUE_SIZE];
};

#include "arm64_virtio_net_queue_state.h"

static struct arm64_virtq_desc g_arm64_net_rx_desc[ARM64_NET_QUEUE_SIZE]
    __attribute__((aligned(4096)));
static struct arm64_net_avail g_arm64_net_rx_avail __attribute__((aligned(4096)));
static struct arm64_net_used g_arm64_net_rx_used __attribute__((aligned(4096)));
static uint8_t g_arm64_net_rx_buf[ARM64_NET_QUEUE_SIZE][ARM64_NET_BUFFER_SIZE]
    __attribute__((aligned(4096)));
static struct arm64_virtq_desc g_arm64_net_tx_desc[ARM64_NET_QUEUE_SIZE]
    __attribute__((aligned(4096)));
static struct arm64_net_avail g_arm64_net_tx_avail __attribute__((aligned(4096)));
static struct arm64_net_used g_arm64_net_tx_used __attribute__((aligned(4096)));
static uint8_t g_arm64_net_tx_buf[ARM64_NET_QUEUE_SIZE][ARM64_NET_BUFFER_SIZE]
    __attribute__((aligned(4096)));
static uint64_t g_arm64_net_base;
static uint16_t g_arm64_net_rx_last_used;
static uint16_t g_arm64_net_tx_last_used;
static uint8_t g_arm64_net_rx_posted[ARM64_NET_QUEUE_SIZE];
static uint8_t g_arm64_net_tx_posted[ARM64_NET_QUEUE_SIZE];
static uint8_t g_arm64_net_mac[6];
static uint64_t g_arm64_net_tx_completions;
static uint64_t g_arm64_net_rx_frames;
static uint8_t g_arm64_net_ready;

static void arm64_net_zero(void *ptr, uint64_t len)
{
    uint8_t *bytes = (uint8_t *)ptr;
    for (uint64_t i = 0; i < len; ++i) bytes[i] = 0;
}

static void arm64_net_write_addr(volatile uint32_t *mmio, uint32_t low_off,
                                 uint64_t addr)
{
    mmio[low_off / 4U] = (uint32_t)addr;
    mmio[(low_off + 4U) / 4U] = (uint32_t)(addr >> 32);
}

static int arm64_net_setup_queue(volatile uint32_t *mmio, uint32_t queue,
                                 struct arm64_virtq_desc *desc,
                                 struct arm64_net_avail *avail,
                                 struct arm64_net_used *used)
{
    mmio[VMMIO_QUEUE_SEL / 4U] = queue;
    if (mmio[VMMIO_QUEUE_READY / 4U] != 0U ||
        mmio[VMMIO_QUEUE_NUM_MAX / 4U] < ARM64_NET_QUEUE_SIZE) return 0;
    mmio[VMMIO_QUEUE_NUM / 4U] = ARM64_NET_QUEUE_SIZE;
    arm64_net_write_addr(mmio, VMMIO_QUEUE_DESC_LOW, (uint64_t)(uintptr_t)desc);
    arm64_net_write_addr(mmio, VMMIO_QUEUE_AVAIL_LOW, (uint64_t)(uintptr_t)avail);
    arm64_net_write_addr(mmio, VMMIO_QUEUE_USED_LOW, (uint64_t)(uintptr_t)used);
    mmio[VMMIO_QUEUE_READY / 4U] = 1U;
    return mmio[VMMIO_QUEUE_READY / 4U] == 1U;
}

RuntimeValue rt_arm64_virtio_net_init(void)
{
    g_arm64_net_ready = 0U;
    g_arm64_net_base = 0ULL;
    for (uint32_t slot = 0; slot < ARM64_VIRTIO_MMIO_SLOTS; ++slot) {
        uint64_t base = ARM64_VIRTIO_MMIO_BASE + (uint64_t)slot * ARM64_VIRTIO_MMIO_STRIDE;
        volatile uint32_t *candidate = (volatile uint32_t *)(uintptr_t)base;
        if (candidate[VMMIO_MAGIC / 4U] == ARM64_VIRTIO_MAGIC &&
            candidate[VMMIO_VERSION / 4U] == 2U &&
            candidate[VMMIO_DEVICE_ID / 4U] == ARM64_VIRTIO_NET_DEVICE_ID) {
            g_arm64_net_base = base;
            break;
        }
    }
    if (!g_arm64_net_base) return -19; /* ENODEV */

    volatile uint32_t *mmio = (volatile uint32_t *)(uintptr_t)g_arm64_net_base;
    mmio[VMMIO_STATUS / 4U] = 0U;
    mmio[VMMIO_STATUS / 4U] = VIRTIO_STATUS_ACKNOWLEDGE | VIRTIO_STATUS_DRIVER;
    mmio[VMMIO_DEVICE_FEATURES_SEL / 4U] = 1U;
    uint32_t features_high = mmio[VMMIO_DEVICE_FEATURES / 4U];
    if ((features_high & 1U) == 0U) return -95; /* VirtIO 1 required. */
    mmio[VMMIO_DRIVER_FEATURES_SEL / 4U] = 1U;
    mmio[VMMIO_DRIVER_FEATURES / 4U] = 1U;
    mmio[VMMIO_DEVICE_FEATURES_SEL / 4U] = 0U;
    uint32_t features_low = mmio[VMMIO_DEVICE_FEATURES / 4U];
    uint32_t accepted_low = features_low & ((1U << ARM64_NET_F_MAC) |
                                             (1U << ARM64_NET_F_STATUS));
    mmio[VMMIO_DRIVER_FEATURES_SEL / 4U] = 0U;
    mmio[VMMIO_DRIVER_FEATURES / 4U] = accepted_low;
    uint32_t status = VIRTIO_STATUS_ACKNOWLEDGE | VIRTIO_STATUS_DRIVER |
                      VIRTIO_STATUS_FEATURES_OK;
    mmio[VMMIO_STATUS / 4U] = status;
    if ((mmio[VMMIO_STATUS / 4U] & VIRTIO_STATUS_FEATURES_OK) == 0U) return -95;

    arm64_net_zero(g_arm64_net_rx_desc, sizeof(g_arm64_net_rx_desc));
    arm64_net_zero(&g_arm64_net_rx_avail, sizeof(g_arm64_net_rx_avail));
    arm64_net_zero(&g_arm64_net_rx_used, sizeof(g_arm64_net_rx_used));
    arm64_net_zero(g_arm64_net_tx_desc, sizeof(g_arm64_net_tx_desc));
    arm64_net_zero(g_arm64_net_tx_posted, sizeof(g_arm64_net_tx_posted));
    arm64_net_zero(&g_arm64_net_tx_avail, sizeof(g_arm64_net_tx_avail));
    arm64_net_zero(&g_arm64_net_tx_used, sizeof(g_arm64_net_tx_used));
    if (!arm64_net_setup_queue(mmio, 0U, g_arm64_net_rx_desc,
                               &g_arm64_net_rx_avail, &g_arm64_net_rx_used) ||
        !arm64_net_setup_queue(mmio, 1U, g_arm64_net_tx_desc,
                               &g_arm64_net_tx_avail, &g_arm64_net_tx_used)) {
        mmio[VMMIO_STATUS / 4U] = status | VIRTIO_STATUS_FAILED;
        return -5;
    }

    for (uint16_t i = 0; i < ARM64_NET_QUEUE_SIZE; ++i) {
        g_arm64_net_rx_desc[i].addr = (uint64_t)(uintptr_t)g_arm64_net_rx_buf[i];
        g_arm64_net_rx_desc[i].len = ARM64_NET_BUFFER_SIZE;
        g_arm64_net_rx_desc[i].flags = VIRTQ_DESC_F_WRITE;
        g_arm64_net_rx_avail.ring[i] = i;
        g_arm64_net_rx_posted[i] = 1U;
    }
    g_arm64_net_rx_avail.idx = ARM64_NET_QUEUE_SIZE;
    g_arm64_net_rx_last_used = 0U;
    g_arm64_net_tx_last_used = 0U;
    g_arm64_net_tx_completions = 0ULL;
    g_arm64_net_rx_frames = 0ULL;
    arm64_clean_dcache_range((uint64_t)(uintptr_t)g_arm64_net_rx_desc,
                             sizeof(g_arm64_net_rx_desc));
    arm64_clean_dcache_range((uint64_t)(uintptr_t)&g_arm64_net_rx_avail,
                             sizeof(g_arm64_net_rx_avail));
    arm64_invalidate_dcache_range((uint64_t)(uintptr_t)&g_arm64_net_rx_used,
                                  sizeof(g_arm64_net_rx_used));

    if ((accepted_low & (1U << ARM64_NET_F_MAC)) != 0U) {
        volatile uint8_t *config = (volatile uint8_t *)(uintptr_t)
            (g_arm64_net_base + ARM64_NET_CONFIG_BASE);
        for (uint32_t i = 0; i < 6U; ++i) g_arm64_net_mac[i] = config[i];
    } else {
        uint8_t fallback[6] = {0x52U, 0x54U, 0x00U, 0x12U, 0x34U, 0x56U};
        for (uint32_t i = 0; i < 6U; ++i) g_arm64_net_mac[i] = fallback[i];
    }
    mmio[VMMIO_STATUS / 4U] = status | VIRTIO_STATUS_DRIVER_OK;
    mmio[VMMIO_QUEUE_NOTIFY / 4U] = 0U;
    g_arm64_net_ready = 1U;
    serial_puts("[arm64-net] virtio-mmio ready rxq=8 txq=8\r\n");
    return 0;
}

static RuntimeArray *_arm64_net_resolve_array(RuntimeValue addr_or_encoded)
{
    uint64_t raw = (uint64_t)addr_or_encoded;
    if (IS_HEAP(raw)) {
        RuntimeArray *a = (RuntimeArray *)DECODE_PTR(raw);
        if (arm64_heap_contains(a, sizeof(RuntimeArray)) &&
            a->hdr.type == HEAP_ARRAY && _arm64_arr_has_items(a)) {
            return a;
        }
    }
    if (IS_INT(raw)) {
        uint64_t unshifted = (uint64_t)DECODE_INT(raw);
        if (IS_HEAP(unshifted)) {
            RuntimeArray *a = (RuntimeArray *)DECODE_PTR(unshifted);
            if (arm64_heap_contains(a, sizeof(RuntimeArray)) &&
                a->hdr.type == HEAP_ARRAY && _arm64_arr_has_items(a)) {
                return a;
            }
        }
    }
    return (RuntimeArray *)0;
}

RuntimeValue rt_arm64_virtio_net_send(RuntimeValue data_addr, RuntimeValue len_value)
{
    uint64_t len = (uint64_t)len_value;
    if (!g_arm64_net_ready) return -19;
    if (!data_addr || len == 0ULL || len > 1514ULL) return -22;
    volatile uint32_t *mmio = (volatile uint32_t *)(uintptr_t)g_arm64_net_base;
    arm64_invalidate_dcache_range((uint64_t)(uintptr_t)&g_arm64_net_tx_used,
                                  sizeof(g_arm64_net_tx_used));
    if (arm64_net_tx_reap_used(&g_arm64_net_tx_used, &g_arm64_net_tx_last_used,
                               g_arm64_net_tx_posted, &g_arm64_net_tx_completions,
                               ARM64_NET_QUEUE_SIZE) < 0) {
        mmio[VMMIO_STATUS / 4U] |= VIRTIO_STATUS_FAILED;
        g_arm64_net_ready = 0U;
        return -5;
    }
    uint16_t slot = arm64_net_tx_find_free(g_arm64_net_tx_posted);
    if (slot == ARM64_NET_QUEUE_SIZE) return -11; /* EAGAIN: queue owned */
    uint8_t *dst = g_arm64_net_tx_buf[slot];
    arm64_net_zero(dst, ARM64_NET_HEADER_SIZE);
    RuntimeArray *src_arr = _arm64_net_resolve_array(data_addr);
    if (src_arr) {
        if (len > (uint64_t)src_arr->len) return -22;
        for (uint64_t i = 0; i < len; ++i) {
            RuntimeValue item = src_arr->items[i];
            dst[ARM64_NET_HEADER_SIZE + i] = (uint8_t)(IS_INT(item) ? DECODE_INT(item) : (int64_t)item);
        }
    } else {
        uint64_t raw = (uint64_t)data_addr;
        if (raw < 0x10000ULL || raw >= 0x100000000ULL) return -22;
        const uint8_t *src = (const uint8_t *)(uintptr_t)raw;
        for (uint64_t i = 0; i < len; ++i) dst[ARM64_NET_HEADER_SIZE + i] = src[i];
    }
    g_arm64_net_tx_desc[slot].addr = (uint64_t)(uintptr_t)dst;
    g_arm64_net_tx_desc[slot].len = (uint32_t)(ARM64_NET_HEADER_SIZE + len);
    g_arm64_net_tx_desc[slot].flags = 0U;
    /* The producer cursor and reusable descriptor identity are independent:
     * timed-out sends retain descriptors until their device completion. */
    arm64_net_tx_publish(&g_arm64_net_tx_avail, slot);
    g_arm64_net_tx_posted[slot] = 1U;
    arm64_clean_dcache_range((uint64_t)(uintptr_t)dst, ARM64_NET_HEADER_SIZE + len);
    arm64_clean_dcache_range((uint64_t)(uintptr_t)&g_arm64_net_tx_desc[slot],
                             sizeof(g_arm64_net_tx_desc[slot]));
    arm64_clean_dcache_range((uint64_t)(uintptr_t)&g_arm64_net_tx_avail,
                             sizeof(g_arm64_net_tx_avail));
    mmio[VMMIO_QUEUE_NOTIFY / 4U] = 1U;
    uint32_t polls = 0U;
    while (polls++ < ARM64_NET_POLL_LIMIT) {
        arm64_invalidate_dcache_range((uint64_t)(uintptr_t)&g_arm64_net_tx_used,
                                      sizeof(g_arm64_net_tx_used));
        int reaped = arm64_net_tx_reap_used(&g_arm64_net_tx_used,
                                            &g_arm64_net_tx_last_used,
                                            g_arm64_net_tx_posted,
                                            &g_arm64_net_tx_completions, slot);
        if (reaped < 0) {
            mmio[VMMIO_STATUS / 4U] |= VIRTIO_STATUS_FAILED;
            g_arm64_net_ready = 0U;
            return -5;
        }
        uint32_t irq = mmio[VMMIO_INTERRUPT_STATUS / 4U];
        if (irq) mmio[VMMIO_INTERRUPT_ACK / 4U] = irq;
        if (reaped > 0) return (RuntimeValue)len;
    }
    return -110;
}

static void arm64_net_repost_rx(uint16_t desc_id)
{
    if (desc_id >= ARM64_NET_QUEUE_SIZE) return;
    volatile uint32_t *mmio = (volatile uint32_t *)(uintptr_t)g_arm64_net_base;
    uint16_t avail_slot = (uint16_t)(g_arm64_net_rx_avail.idx % ARM64_NET_QUEUE_SIZE);
    g_arm64_net_rx_avail.ring[avail_slot] = desc_id;
    g_arm64_net_rx_avail.idx++;
    g_arm64_net_rx_posted[desc_id] = 1U;
    arm64_clean_dcache_range((uint64_t)(uintptr_t)&g_arm64_net_rx_avail,
                             sizeof(g_arm64_net_rx_avail));
    mmio[VMMIO_QUEUE_NOTIFY / 4U] = 0U;
    uint32_t irq = mmio[VMMIO_INTERRUPT_STATUS / 4U];
    if (irq) mmio[VMMIO_INTERRUPT_ACK / 4U] = irq;
}

RuntimeValue rt_arm64_virtio_net_recv(RuntimeValue out_addr, RuntimeValue max_value)
{
    uint64_t max = (uint64_t)max_value;
    if (!g_arm64_net_ready) return -19;
    if (!out_addr || max == 0ULL) return -22;
    arm64_invalidate_dcache_range((uint64_t)(uintptr_t)&g_arm64_net_rx_used,
                                  sizeof(g_arm64_net_rx_used));
    if (g_arm64_net_rx_used.idx == g_arm64_net_rx_last_used) return 0;
    uint16_t used_slot = (uint16_t)(g_arm64_net_rx_last_used % ARM64_NET_QUEUE_SIZE);
    struct arm64_virtq_used_elem elem = g_arm64_net_rx_used.ring[used_slot];
    g_arm64_net_rx_last_used++;
    if (elem.id >= ARM64_NET_QUEUE_SIZE || !g_arm64_net_rx_posted[elem.id]) {
        /* No trustworthy consumed descriptor identity: fail the device rather
         * than guessing and double-posting a DMA buffer. */
        volatile uint32_t *mmio = (volatile uint32_t *)(uintptr_t)g_arm64_net_base;
        mmio[VMMIO_STATUS / 4U] |= VIRTIO_STATUS_FAILED;
        g_arm64_net_ready = 0U;
        return -5;
    }
    g_arm64_net_rx_posted[elem.id] = 0U;
    if (elem.len <= ARM64_NET_HEADER_SIZE || elem.len > ARM64_NET_BUFFER_SIZE) {
        arm64_net_repost_rx((uint16_t)elem.id);
        return -5;
    }
    uint64_t frame_len = (uint64_t)elem.len - ARM64_NET_HEADER_SIZE;
    if (frame_len > max) {
        arm64_net_repost_rx((uint16_t)elem.id);
        return -90;
    }
    arm64_invalidate_dcache_range((uint64_t)(uintptr_t)g_arm64_net_rx_buf[elem.id],
                                  elem.len);
    RuntimeArray *dst_arr = _arm64_net_resolve_array(out_addr);
    if (dst_arr) {
        if (frame_len > (uint64_t)dst_arr->cap) {
            arm64_net_repost_rx((uint16_t)elem.id);
            return -90;
        }
        for (uint64_t i = 0; i < frame_len; ++i) {
            dst_arr->items[i] = ENCODE_INT((uint64_t)g_arm64_net_rx_buf[elem.id][ARM64_NET_HEADER_SIZE + i]);
        }
        if ((uint64_t)dst_arr->len < frame_len) dst_arr->len = (uint32_t)frame_len;
    } else {
        uint64_t raw = (uint64_t)out_addr;
        if (raw < 0x10000ULL || raw >= 0x100000000ULL) {
            arm64_net_repost_rx((uint16_t)elem.id);
            return -22;
        }
        uint8_t *out = (uint8_t *)(uintptr_t)raw;
        for (uint64_t i = 0; i < frame_len; ++i)
            out[i] = g_arm64_net_rx_buf[elem.id][ARM64_NET_HEADER_SIZE + i];
    }
    arm64_net_repost_rx((uint16_t)elem.id);
    g_arm64_net_rx_frames++;
    return (RuntimeValue)frame_len;
}

RuntimeValue rt_arm64_virtio_net_mac_octet(RuntimeValue index)
{
    return (uint64_t)index < 6ULL ? g_arm64_net_mac[(uint64_t)index] : 0;
}
RuntimeValue rt_arm64_virtio_net_ready(void) { return g_arm64_net_ready; }
RuntimeValue rt_arm64_virtio_net_tx_completions(void) { return g_arm64_net_tx_completions; }
RuntimeValue rt_arm64_virtio_net_rx_frames(void) { return g_arm64_net_rx_frames; }

RuntimeValue rt_arm64_dcache_clean_range(RuntimeValue addr, RuntimeValue size)
{
    arm64_clean_dcache_range((uint64_t)addr, (uint64_t)size);
    return NIL_VALUE;
}

RuntimeValue rt_arm64_dcache_invalidate_range(RuntimeValue addr, RuntimeValue size)
{
    arm64_invalidate_dcache_range((uint64_t)addr, (uint64_t)size);
    return NIL_VALUE;
}

static void arm64_sync_icache_range(uint64_t addr, uint64_t size)
{
    uint64_t line = addr & ~63ULL;
    uint64_t end = (addr + size + 63ULL) & ~63ULL;
    while (line < end) {
        __asm__ volatile("dc cvau, %0" :: "r"(line) : "memory");
        line += 64ULL;
    }
    __asm__ volatile("dsb ish" ::: "memory");
    line = addr & ~63ULL;
    while (line < end) {
        __asm__ volatile("ic ivau, %0" :: "r"(line) : "memory");
        line += 64ULL;
    }
    __asm__ volatile("dsb ish\nisb" ::: "memory");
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

RuntimeValue rt_virtq_desc_write(RuntimeValue base, RuntimeValue index, RuntimeValue addr_lo,
                                 RuntimeValue addr_hi, RuntimeValue len,
                                 RuntimeValue flags, RuntimeValue next)
{
    (void)base;
    volatile uint8_t *desc = (volatile uint8_t *)(uintptr_t)((uint64_t)(uintptr_t)g_arm_virtq_storage + ((uint64_t)index * 16ULL));
    write_le32_volatile(desc + 0, (uint32_t)(uint64_t)addr_lo);
    write_le32_volatile(desc + 4, (uint32_t)(uint64_t)addr_hi);
    write_le32_volatile(desc + 8, (uint32_t)(uint64_t)len);
    write_le16_volatile(desc + 12, (uint16_t)(uint64_t)flags);
    write_le16_volatile(desc + 14, (uint16_t)(uint64_t)next);
    arm64_clean_dcache_range((uint64_t)(uintptr_t)desc, 16ULL);
    return NIL_VALUE;
}

RuntimeValue rt_dma_bytes_to_array(RuntimeValue addr, RuntimeValue len_val)
{
    uint8_t *src = (uint8_t *)(uintptr_t)(uint64_t)addr;
    uint64_t len = (uint64_t)len_val;
    if (len == 0 || len > 0x100000) return rt_array_new(64);
    arm64_invalidate_dcache_range((uint64_t)(uintptr_t)src, len);
    RuntimeArray *a = _arm64_array_alloc((size_t)len);
    if (!a) return NIL_VALUE;
    a->len = (uint32_t)len;
    for (uint64_t i = 0; i < len; i++) {
        a->items[i] = ENCODE_INT(src[i]);
    }
    return ENCODE_PTR(a);
}

RuntimeValue rt_arm_virtio_blk_sector_bytes(void)
{
    uint64_t data_addr = (uint64_t)(uintptr_t)g_arm_virtio_blk_dma_storage + 16ULL;
    return rt_dma_bytes_to_array((RuntimeValue)data_addr, (RuntimeValue)512ULL);
}

RuntimeValue rt_arm_virtq_used_idx(void)
{
    uint64_t used_addr = (uint64_t)(uintptr_t)g_arm_virtq_storage + 4096ULL;
    arm64_invalidate_dcache_range(used_addr, 64ULL);
    return (RuntimeValue)(uint64_t)*(volatile uint16_t *)(uintptr_t)(used_addr + 2ULL);
}

RuntimeValue rt_arm_virtq_reset(void)
{
    volatile uint8_t *queue = (volatile uint8_t *)(uintptr_t)g_arm_virtq_storage;
    for (uint64_t i = 0; i < 8192ULL; i++) {
        queue[i] = 0;
    }
    arm64_clean_dcache_range((uint64_t)(uintptr_t)g_arm_virtq_storage, 8192ULL);
    __asm__ volatile("dmb sy" ::: "memory");
    return NIL_VALUE;
}

RuntimeValue rt_arm_virtq_push_avail(RuntimeValue desc_idx)
{
    uint64_t avail_addr = (uint64_t)(uintptr_t)g_arm_virtq_storage + 2048ULL;
    uint64_t used_addr = (uint64_t)(uintptr_t)g_arm_virtq_storage + 4096ULL;
    arm64_invalidate_dcache_range(used_addr, 64ULL);
    g_arm_virtq_last_used_idx = *(volatile uint16_t *)(uintptr_t)(used_addr + 2ULL);
    volatile uint16_t *avail_idx = (volatile uint16_t *)(uintptr_t)(avail_addr + 2ULL);
    uint16_t idx = *avail_idx;
    volatile uint16_t *slot = (volatile uint16_t *)(uintptr_t)(avail_addr + 4ULL + ((idx % 128U) * 2U));
    *slot = (uint16_t)(uint64_t)desc_idx;
    __asm__ volatile("dsb sy" ::: "memory");
    *avail_idx = (uint16_t)(idx + 1U);
    __asm__ volatile("dsb sy" ::: "memory");
    arm64_clean_dcache_range(avail_addr, 512ULL);
    return NIL_VALUE;
}

RuntimeValue rt_arm_virtio_blk_wait_completion(RuntimeValue timeout_val)
{
    uint64_t used_addr = (uint64_t)(uintptr_t)g_arm_virtq_storage + 4096ULL;
    uint64_t timeout = IS_INT(timeout_val) ? (uint64_t)DECODE_INT(timeout_val) : (uint64_t)timeout_val;
    if (timeout < 50000000ULL) timeout = 50000000ULL;
    for (uint64_t i = 0; i < timeout; i++) {
        arm64_invalidate_dcache_range(used_addr, 64ULL);
        uint16_t used_idx = *(volatile uint16_t *)(uintptr_t)(used_addr + 2ULL);
        if (used_idx != g_arm_virtq_last_used_idx) {
            g_arm_virtq_last_used_idx = used_idx;
            return (RuntimeValue)1;
        }
    }
    arm64_invalidate_dcache_range(used_addr, 64ULL);
    uint16_t used_idx = *(volatile uint16_t *)(uintptr_t)(used_addr + 2ULL);
    if (used_idx != g_arm_virtq_last_used_idx) {
        g_arm_virtq_last_used_idx = used_idx;
        return (RuntimeValue)1;
    }
    return (RuntimeValue)0;
}

RuntimeValue rt_arm_virtio_blk_status_u8(void)
{
    uint64_t dma_addr = (uint64_t)(uintptr_t)g_arm_virtio_blk_dma_storage;
    arm64_invalidate_dcache_range(dma_addr, 1024ULL);
    return (RuntimeValue)(uint64_t)*(volatile uint8_t *)(uintptr_t)(dma_addr + 528ULL);
}

RuntimeValue rt_arm_virtio_blk_prepare_read(RuntimeValue lba_val)
{
    uint64_t lba = IS_INT(lba_val) ? (uint64_t)DECODE_INT(lba_val) : (uint64_t)lba_val;
    uint64_t dma_addr = (uint64_t)(uintptr_t)g_arm_virtio_blk_dma_storage;
    volatile uint8_t *dma = (volatile uint8_t *)(uintptr_t)dma_addr;
    for (uint64_t i = 0; i < 1024ULL; i++) {
        dma[i] = 0;
    }
    *(volatile uint32_t *)(uintptr_t)(dma_addr + 0ULL) = 0U;
    *(volatile uint32_t *)(uintptr_t)(dma_addr + 4ULL) = 0U;
    *(volatile uint32_t *)(uintptr_t)(dma_addr + 8ULL) = (uint32_t)(lba & 0xffffffffULL);
    *(volatile uint32_t *)(uintptr_t)(dma_addr + 12ULL) = (uint32_t)(lba >> 32);
    *(volatile uint8_t *)(uintptr_t)(dma_addr + 528ULL) = 0xffU;
    __asm__ volatile("dsb sy" ::: "memory");
    arm64_clean_dcache_range(dma_addr, 1024ULL);
    return NIL_VALUE;
}

/* The disk can still write to the buffer of a request it did not finish in
 * time, so the buffer is not used again. */
static int g_arm_virtio_blk_stuck;

RuntimeValue rt_arm_virtio_blk_read_sector_direct(RuntimeValue lba_val)
{
    if (g_arm_virtio_blk_stuck) return (RuntimeValue)0xffffffffULL;
    uint64_t lba = (uint64_t)lba_val;
    uint64_t dma_addr = (uint64_t)(uintptr_t)g_arm_virtio_blk_dma_storage;
    uint64_t queue_addr = (uint64_t)(uintptr_t)g_arm_virtq_storage;
    volatile uint8_t *dma = (volatile uint8_t *)(uintptr_t)dma_addr;
    volatile uint8_t *desc0 = (volatile uint8_t *)(uintptr_t)queue_addr;
    volatile uint32_t *mmio = (volatile uint32_t *)(uintptr_t)g_arm_virtio_blk_mmio_base;
    volatile uint16_t *avail_idx = (volatile uint16_t *)(uintptr_t)(queue_addr + 2048ULL + 2ULL);
    volatile uint16_t *avail_slot;
    uint16_t idx;
    uint8_t status;

    if (g_arm_virtio_blk_debug_reads < 4U) {
        serial_puts("[virtio-read] lba=");
        serial_put_dec((int64_t)lba);
        serial_puts(" q=");
        serial_put_hex(queue_addr);
        serial_puts(" dma=");
        serial_put_hex(dma_addr);
        serial_puts("\r\n");
    }

    for (uint64_t i = 0; i < 1024ULL; i++) dma[i] = 0;
    *(volatile uint32_t *)(uintptr_t)(dma_addr + 0ULL) = 0U;
    *(volatile uint32_t *)(uintptr_t)(dma_addr + 4ULL) = 0U;
    *(volatile uint32_t *)(uintptr_t)(dma_addr + 8ULL) = (uint32_t)(lba & 0xffffffffULL);
    *(volatile uint32_t *)(uintptr_t)(dma_addr + 12ULL) = (uint32_t)(lba >> 32);
    *(volatile uint8_t *)(uintptr_t)(dma_addr + 528ULL) = 0xffU;

    write_le32_volatile(desc0 + 0, (uint32_t)(dma_addr & 0xffffffffULL));
    write_le32_volatile(desc0 + 4, (uint32_t)(dma_addr >> 32));
    write_le32_volatile(desc0 + 8, 16U);
    write_le16_volatile(desc0 + 12, 1U);
    write_le16_volatile(desc0 + 14, 1U);
    write_le32_volatile(desc0 + 16, (uint32_t)((dma_addr + 16ULL) & 0xffffffffULL));
    write_le32_volatile(desc0 + 20, (uint32_t)((dma_addr + 16ULL) >> 32));
    write_le32_volatile(desc0 + 24, 512U);
    write_le16_volatile(desc0 + 28, 3U);
    write_le16_volatile(desc0 + 30, 2U);
    write_le32_volatile(desc0 + 32, (uint32_t)((dma_addr + 528ULL) & 0xffffffffULL));
    write_le32_volatile(desc0 + 36, (uint32_t)((dma_addr + 528ULL) >> 32));
    write_le32_volatile(desc0 + 40, 1U);
    write_le16_volatile(desc0 + 44, 2U);
    write_le16_volatile(desc0 + 46, 0U);

    arm64_clean_dcache_range(dma_addr, 1024ULL);
    arm64_clean_dcache_range(queue_addr, 8192ULL);
    arm64_invalidate_dcache_range(queue_addr + 4096ULL, 64ULL);
    g_arm_virtq_last_used_idx = *(volatile uint16_t *)(uintptr_t)(queue_addr + 4096ULL + 2ULL);
    idx = *avail_idx;
    avail_slot = (volatile uint16_t *)(uintptr_t)(queue_addr + 2048ULL + 4ULL + ((idx % 128U) * 2U));
    *avail_slot = 0U;
    *avail_idx = (uint16_t)(idx + 1U);
    arm64_clean_dcache_range(queue_addr + 2048ULL, 512ULL);
    __asm__ volatile("dsb sy" ::: "memory");
    mmio[0x050U / 4U] = 0U;
    __asm__ volatile("dsb sy" ::: "memory");

    for (uint64_t i = 0; i < 50000000ULL; i++) {
        arm64_invalidate_dcache_range(queue_addr + 4096ULL, 64ULL);
        uint16_t used_idx = *(volatile uint16_t *)(uintptr_t)(queue_addr + 4096ULL + 2ULL);
        if (used_idx != g_arm_virtq_last_used_idx) {
            g_arm_virtq_last_used_idx = used_idx;
            arm64_invalidate_dcache_range(dma_addr, 1024ULL);
            status = *(volatile uint8_t *)(uintptr_t)(dma_addr + 528ULL);
            if (g_arm_virtio_blk_debug_reads < 4U) {
                serial_puts("[virtio-read] done status=");
                serial_put_dec((int64_t)status);
                serial_puts(" b0=");
                serial_put_hex(*(volatile uint8_t *)(uintptr_t)(dma_addr + 16ULL));
                serial_puts(" b1=");
                serial_put_hex(*(volatile uint8_t *)(uintptr_t)(dma_addr + 17ULL));
                serial_puts(" b2=");
                serial_put_hex(*(volatile uint8_t *)(uintptr_t)(dma_addr + 18ULL));
                serial_puts(" b11=");
                serial_put_hex(*(volatile uint8_t *)(uintptr_t)(dma_addr + 27ULL));
                serial_puts("\r\n");
                g_arm_virtio_blk_debug_reads++;
            }
            return (RuntimeValue)(uint64_t)status;
        }
    }
    g_arm_virtio_blk_stuck = 1;
    mmio[0x070U / 4U] |= 128U; /* FAILED */
    __asm__ volatile("dsb sy" ::: "memory");
    return (RuntimeValue)0xffffffffULL;
}

RuntimeValue rt_arm_virtio_blk_read_prefix(RuntimeValue first_lba_val, RuntimeValue size_val)
{
    uint64_t first_lba = (uint64_t)first_lba_val;
    uint64_t size = (uint64_t)size_val;
    if (size == 0 || size > 0x100000ULL) return rt_array_new(64);
    RuntimeArray *a = _arm64_array_alloc((size_t)size);
    if (!a) return NIL_VALUE;
    a->len = (uint32_t)size;
    uint64_t copied = 0;
    uint64_t sector = 0;
    while (copied < size) {
        RuntimeValue status = rt_arm_virtio_blk_read_sector_direct((RuntimeValue)(first_lba + sector));
        if (status == (RuntimeValue)0xffffffffULL || status != 0) break;
        uint8_t *src = g_arm_virtio_blk_dma_storage + 16;
        arm64_invalidate_dcache_range((uint64_t)(uintptr_t)src, 512ULL);
        for (uint64_t i = 0; i < 512ULL && copied < size; i++) {
            a->items[copied++] = ENCODE_INT(src[i]);
        }
        sector++;
    }
    a->len = (uint32_t)copied;
    return ENCODE_PTR(a);
}

RuntimeValue rt_arm_virtio_blk_read_hello_smf(void)
{
    return rt_arm_virtio_blk_read_prefix((RuntimeValue)2063ULL, (RuntimeValue)4264ULL);
}

RuntimeValue rt_arm_fat32_probe_bpb_from_virtio(void)
{
    RuntimeValue status = rt_arm_virtio_blk_read_sector_direct((RuntimeValue)0ULL);
    uint8_t *b = g_arm_virtio_blk_dma_storage + 16;
    if (status == (RuntimeValue)0xffffffffULL || status != 0) return (RuntimeValue)0ULL;
    g_arm_fat32_bps = (uint64_t)b[11] | ((uint64_t)b[12] << 8);
    g_arm_fat32_spc = (uint64_t)b[13];
    g_arm_fat32_reserved = (uint64_t)b[14] | ((uint64_t)b[15] << 8);
    g_arm_fat32_fats = (uint64_t)b[16];
    g_arm_fat32_fat_size = (uint64_t)b[36] | ((uint64_t)b[37] << 8) | ((uint64_t)b[38] << 16) | ((uint64_t)b[39] << 24);
    g_arm_fat32_root_cluster = (uint64_t)b[44] | ((uint64_t)b[45] << 8) | ((uint64_t)b[46] << 16) | ((uint64_t)b[47] << 24);
    serial_puts("[fat32-bpb-c] bps=");
    serial_put_dec((int64_t)g_arm_fat32_bps);
    serial_puts(" spc=");
    serial_put_dec((int64_t)g_arm_fat32_spc);
    serial_puts(" reserved=");
    serial_put_dec((int64_t)g_arm_fat32_reserved);
    serial_puts(" fats=");
    serial_put_dec((int64_t)g_arm_fat32_fats);
    serial_puts(" fat_size=");
    serial_put_dec((int64_t)g_arm_fat32_fat_size);
    serial_puts(" root=");
    serial_put_dec((int64_t)g_arm_fat32_root_cluster);
    serial_puts("\r\n");
    if (g_arm_fat32_bps == 0 || g_arm_fat32_spc == 0 || g_arm_fat32_fats == 0 || g_arm_fat32_fat_size == 0 || g_arm_fat32_root_cluster < 2ULL) {
        return (RuntimeValue)0ULL;
    }
    return (RuntimeValue)1ULL;
}

RuntimeValue rt_arm_fat32_bps(void) { return ENCODE_INT(g_arm_fat32_bps); }
RuntimeValue rt_arm_fat32_spc(void) { return ENCODE_INT(g_arm_fat32_spc); }
RuntimeValue rt_arm_fat32_reserved(void) { return ENCODE_INT(g_arm_fat32_reserved); }
RuntimeValue rt_arm_fat32_fats(void) { return ENCODE_INT(g_arm_fat32_fats); }
RuntimeValue rt_arm_fat32_fat_size(void) { return ENCODE_INT(g_arm_fat32_fat_size); }
RuntimeValue rt_arm_fat32_root_cluster(void) { return ENCODE_INT(g_arm_fat32_root_cluster); }

/* ==========================================================================
 * Raw payload staging region (clang-bringup lane, Wall 9).
 *
 * The 115 MiB guest ELF payload cannot materialize as a tagged [u8]:
 * 8 B/RuntimeValue ~= 922 MB exceeds the 512 MiB freestanding bump heap (and
 * rt_byte_array_new_len caps at 16M elements).  The mounted positioned read
 * is not a chunk source either — Fat32Core.read_cluster caches EVERY cluster
 * into the driver object (unbounded; ~879 MB tagged for this one file, and
 * driver-long-lived, so no heap-watermark trick can reclaim it).  Stage the
 * bytes instead in this raw (untagged) .bss region OUTSIDE the heap: the
 * Simple side resolves open+fstat through the mounted namespace (authoritative
 * size + start cluster), walks the FAT chain with the proven _arm_fat_next,
 * and pumps each cluster straight from the virtio DMA page into the region —
 * zero tagged allocations for the payload bytes themselves.  The only tagged
 * traffic left is one 512-element FAT-sector array per cluster (~14 MiB total
 * for 3513 clusters), which fits the bump heap with no reclamation needed.
 * ==========================================================================*/
#define ARM_PAYLOAD_REGION_BYTES (128u * 1024u * 1024u)
static uint8_t _arm_payload_region[ARM_PAYLOAD_REGION_BYTES] __attribute__((aligned(16)));
static uint64_t g_arm_payload_region_size;

RuntimeValue rt_arm_payload_region_begin(RuntimeValue size_val)
{
    uint64_t size = (uint64_t)size_val;
    if (size == 0 || size > (uint64_t)ARM_PAYLOAD_REGION_BYTES) return (RuntimeValue)0ULL;
    g_arm_payload_region_size = size;
    return (RuntimeValue)(uintptr_t)_arm_payload_region;
}

RuntimeValue rt_arm_payload_region_byte_at(RuntimeValue off_val)
{
    uint64_t off = (uint64_t)off_val;
    if (off >= g_arm_payload_region_size) return (RuntimeValue)0ULL;
    return (RuntimeValue)_arm_payload_region[off];
}

/* Pump `len` payload bytes starting at `first_lba` into the region at
 * `dst_off`, one sector per virtio request (the descriptor ring is
 * single-sector oriented; multi-sector requests truncate — see
 * _arm_read_cluster).  Returns bytes copied, or 0xffffffff on device/bounds
 * error.  Raw u64 args/return per the freestanding extern ABI. */
RuntimeValue rt_arm_payload_region_load_sectors(RuntimeValue first_lba_val, RuntimeValue dst_off_val, RuntimeValue len_val)
{
    uint64_t first_lba = (uint64_t)first_lba_val;
    uint64_t dst_off = (uint64_t)dst_off_val;
    uint64_t len = (uint64_t)len_val;
    if (len == 0 || dst_off > g_arm_payload_region_size ||
        len > g_arm_payload_region_size - dst_off)
        return (RuntimeValue)0xffffffffULL;
    uint64_t copied = 0;
    uint64_t sector = 0;
    while (copied < len) {
        RuntimeValue status = rt_arm_virtio_blk_read_sector_direct((RuntimeValue)(first_lba + sector));
        if (status == (RuntimeValue)0xffffffffULL || status != 0)
            return (RuntimeValue)0xffffffffULL;
        uint8_t *src = g_arm_virtio_blk_dma_storage + 16;
        arm64_invalidate_dcache_range((uint64_t)(uintptr_t)src, 512ULL);
        uint64_t n = len - copied;
        if (n > 512ULL) n = 512ULL;
        __builtin_memcpy(_arm_payload_region + dst_off + copied, src, (size_t)n);
        copied += n;
        sector++;
    }
    return (RuntimeValue)copied;
}

/* ==========================================================================
 * Slice 4 — native block-storage + FAT32 bridge for the arm64 fs-exec stub.
 *
 * The arm64 kernel imports c_nvme_adapter.spl / vfs_init.spl which declare the
 * `simpleos_nvme_*` and `simpleos_fat32_*` externs as a C-only block-device
 * bridge.  On arm64 QEMU `virt` the backing store is virtio-blk over
 * virtio-MMIO (NOT NVMe/PCI), so these bridges are wired to the virtio-blk
 * primitives already present in this file (rt_arm_virtio_blk_read_sector_direct,
 * g_arm_virtio_blk_dma_storage, configure_queue, the BPB globals).
 *
 * ABI (matches the x86_64 reference baremetal_stubs.c exactly):
 *   - simpleos_nvme_*        : raw uint64_t args, raw int64_t return.
 *   - simpleos_fat32_read_path / _size : `text` lowers to (const char*, int64_t)
 *                              under the cranelift baremetal backend; raw int64_t
 *                              return.
 *   - simpleos_fat32_read_path_array  : returns a tagged RuntimeValue HEAP_ARRAY
 *                              whose items are ENCODE_INT bytes.
 *   - simpleos_fat32_path_read_buffer_addr : raw uint64_t.
 *
 * Device init (simpleos_nvme_init) performs the FULL virtio-blk bringup in C —
 * the rt_arm_virtio_blk_read_sector_direct primitive assumes the queue is
 * already configured, and on the Simple-orchestrated path that bringup lives in
 * virtio_blk_arm_init().  This bridge path is C-only, so the handshake is
 * replicated here verbatim from src/os/drivers/virtio/virtio_blk_part1.spl.
 *
 * FAT32 geometry mirrors the Simple side (arm_fs_exec_vfs.spl): the ARM fs-exec
 * media emitted by scripts/os/make_os_disk.shs uses bps=512, spc=1,
 * reserved=32, fats=1, fat_size=64, root_cluster=2, data_start=96.  Cluster N
 * therefore maps to LBA 96 + (N-2); the FAT lives at LBA 32 + fat_offset/512.
 * ========================================================================== */

/* arm64 virt: virtio-mmio transports at 0x0a000000, 0x200 stride. The block
 * device QEMU exposes (-device virtio-blk-device,drive=armdisk) lands at slot
 * 31 -> 0x0a000000 + 31*0x200 = 0x0A003E00. Confirmed three ways: the existing
 * SIMPLEOS_ARM_VIRTIO_BLK_MMIO_BASE_DEFAULT in this file, the Simple-side probe
 * in arm_fs_exec_vfs.spl ("magic={mmio_read32(0x0A003E00)} ..."), and the
 * qemu args in src/os/qemu_systest_contract.spl (virtio-blk-device on virt). */
#define SIMPLEOS_ARM_FAT32_BPS        512U
#define SIMPLEOS_ARM_FAT32_SPC        1U
#define SIMPLEOS_ARM_FAT32_RESERVED   32U
#define SIMPLEOS_ARM_FAT32_DATA_START 96U

static int g_simpleos_blk_ready = 0;

/* Path-read buffer exposed to Simple via simpleos_fat32_path_read_buffer_addr().
 * 4 MiB matches the x86_64 reference; arm64 RAM is 254M with a 64M heap and 8M
 * stack (fs_exec_linker.ld), so a 4 MiB BSS reservation is well within budget. */
static uint8_t simpleos_fat32_path_read_buf[4194304] __attribute__((aligned(16)));
static const uint32_t simpleos_fat32_path_read_buf_size = 4194304;

uint64_t simpleos_fat32_path_read_buffer_addr(void)
{
    return (uint64_t)(uintptr_t)simpleos_fat32_path_read_buf;
}

/* MMIO register access against the configured virtio-blk transport. Offsets are
 * byte offsets per the virtio-mmio spec (0x000 magic, 0x004 version, 0x008
 * device id, 0x070 status, etc.). */
static inline uint32_t _simpleos_blk_reg_rd32(uint32_t off)
{
    return *(volatile uint32_t *)(uintptr_t)(g_arm_virtio_blk_mmio_base + (uint64_t)off);
}
static inline void _simpleos_blk_reg_wr32(uint32_t off, uint32_t val)
{
    *(volatile uint32_t *)(uintptr_t)(g_arm_virtio_blk_mmio_base + (uint64_t)off) = val;
    __asm__ volatile("dsb sy" ::: "memory");
}

/* Full virtio-blk device + queue bringup. Mirrors virtio_blk_arm_init() in
 * src/os/drivers/virtio/virtio_blk_part1.spl step for step. Returns 1 on
 * success, 0 on failure. */
static int _simpleos_blk_bringup(void)
{
    if (g_simpleos_blk_ready) return 1;

    /* The slot a probe selected stays; without a probe it is the default. */
    uint32_t magic = _simpleos_blk_reg_rd32(0x000U);
    if (magic == 0U) {
        serial_puts("[nvme-c] virtio fail stage=magic_zero\r\n");
        return 0;
    }
    uint32_t version = _simpleos_blk_reg_rd32(0x004U);
    if (version == 0U) {
        serial_puts("[nvme-c] virtio fail stage=version_zero\r\n");
        return 0;
    }
    uint32_t device_id = _simpleos_blk_reg_rd32(0x008U);
    if (device_id != 2U) {
        serial_puts("[nvme-c] virtio fail stage=device_id\r\n");
        return 0;
    }

    /* status: reset -> ACKNOWLEDGE(1) -> DRIVER(2) => 3 */
    _simpleos_blk_reg_wr32(0x070U, 0U);
    _simpleos_blk_reg_wr32(0x070U, 1U);
    _simpleos_blk_reg_wr32(0x070U, 3U);

    /* feature negotiation: accept no features (matches Simple side) */
    _simpleos_blk_reg_wr32(0x014U, 0U);          /* DeviceFeaturesSel = 0 */
    (void)_simpleos_blk_reg_rd32(0x010U);        /* DeviceFeatures */
    _simpleos_blk_reg_wr32(0x024U, 0U);          /* DriverFeaturesSel = 0 */
    _simpleos_blk_reg_wr32(0x020U, 0U);          /* DriverFeatures = 0 */
    if (version != 1U) {
        _simpleos_blk_reg_wr32(0x014U, 1U);
        (void)_simpleos_blk_reg_rd32(0x010U);
        _simpleos_blk_reg_wr32(0x024U, 1U);
        _simpleos_blk_reg_wr32(0x020U, 1U);
    }

    /* FEATURES_OK(8) -> status becomes 11 (1|2|8) */
    _simpleos_blk_reg_wr32(0x070U, 11U);
    uint32_t status = _simpleos_blk_reg_rd32(0x070U);
    if ((status & 8U) == 0U) {
        _simpleos_blk_reg_wr32(0x070U, 128U);    /* FAILED */
        serial_puts("[nvme-c] virtio fail stage=features_ok\r\n");
        return 0;
    }

    /* queue 0 setup */
    _simpleos_blk_reg_wr32(0x030U, 0U);          /* QueueSel = 0 */
    uint32_t max_queue = _simpleos_blk_reg_rd32(0x034U); /* QueueNumMax */
    if (max_queue < ARM_BLK_QUEUE_SIZE) {
        _simpleos_blk_reg_wr32(0x070U, status | 128U); /* FAILED */
        serial_puts("[nvme-c] virtio fail stage=max_queue\r\n");
        return 0;
    }

    /* zero the shared virtqueue storage, then program queue addresses via the
     * existing configure_queue helper (handles legacy vs modern layout). */
    (void)rt_arm_virtq_reset();
    (void)rt_arm_virtio_blk_configure_queue((RuntimeValue)(uint64_t)version);

    /* DRIVER_OK(4) -> status 15 (1|2|8|4) */
    _simpleos_blk_reg_wr32(0x070U, 15U);

    g_simpleos_blk_ready = 1;
    serial_puts("[nvme-c] virtio-blk bringup ok base=");
    serial_put_hex(g_arm_virtio_blk_mmio_base);
    serial_puts("\r\n");
    return 1;
}

/* Read a 512-byte sector into out[0..512). Returns 1 on success, 0 on failure. */
static int _simpleos_blk_read_sector(uint64_t lba, uint8_t *out)
{
    if (!g_simpleos_blk_ready && !_simpleos_blk_bringup()) return 0;
    RuntimeValue status = rt_arm_virtio_blk_read_sector_direct((RuntimeValue)lba);
    if (status == (RuntimeValue)0xffffffffULL || status != (RuntimeValue)0) return 0;
    uint8_t *src = g_arm_virtio_blk_dma_storage + 16;
    arm64_invalidate_dcache_range((uint64_t)(uintptr_t)src, 512ULL);
    for (uint32_t i = 0; i < 512U; i++) out[i] = src[i];
    return 1;
}

/* ---- simpleos_nvme_* bridge (backed by virtio-blk) ---- */

int64_t simpleos_nvme_init(void)
{
    if (!_simpleos_blk_bringup()) return -19; /* ENODEV */
    /* Probe sector 0 (FAT32 BPB) so the BPB-derived geometry globals are set,
     * matching the x86_64 init-and-read-sector0 behaviour. */
    (void)rt_arm_fat32_probe_bpb_from_virtio();
    return 0;
}

int64_t simpleos_nvme_read_sector(uint64_t device_idx, uint64_t lba, uint64_t buf_addr)
{
    (void)device_idx;
    if (buf_addr == 0ULL) return -14; /* EFAULT */
    uint8_t *dst = (uint8_t *)(uintptr_t)buf_addr;
    if (!_simpleos_blk_read_sector(lba, dst)) return -5; /* EIO */
    return 0;
}

/* LOW-CONFIDENCE / STUBBED: write is not required for read-only fs-exec.
 * virtio-blk write would need a TYPE_OUT descriptor path that does not exist in
 * the current arm64 primitives; returns failure so any accidental write attempt
 * is caught loudly rather than silently corrupting the disk image. FLAGGED. */
int64_t simpleos_nvme_write_sector(uint64_t device_idx, uint64_t lba, uint64_t buf_addr)
{
    (void)device_idx;
    (void)lba;
    (void)buf_addr;
    serial_puts("[nvme-c] write_sector unsupported on arm64 virtio bridge\r\n");
    return -38; /* ENOSYS */
}

/* ---- FAT32 read path (over virtio-blk) ---- */

/* Hardcoded geometry helpers, matching arm_fs_exec_vfs.spl. */
/* Geometry helpers — use the PROBED BPB globals (rt_arm_fat32_probe_bpb_from_virtio),
 * not the hardcoded constants: the clang image is spc=64 data_start=84, while
 * the classic fs-exec image is spc=1 data_start=96. */
static uint32_t _simpleos_fat_cluster_lba(uint32_t cluster)
{
    uint64_t data_start = g_arm_fat32_reserved + g_arm_fat32_fats * g_arm_fat32_fat_size;
    return (uint32_t)(data_start + ((uint64_t)(cluster - 2U) * g_arm_fat32_spc));
}

static uint32_t _simpleos_rd16(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}
static uint32_t _simpleos_rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Follow the FAT chain one link. Returns next cluster or >=0x0ffffff8 at EOC. */
static uint32_t _simpleos_fat_next(uint32_t cluster)
{
    uint8_t sec[512];
    uint32_t fat_offset = cluster * 4U;
    uint32_t lba = (uint32_t)(g_arm_fat32_reserved + (fat_offset / g_arm_fat32_bps));
    uint32_t off = fat_offset % (uint32_t)g_arm_fat32_bps;
    if (!_simpleos_blk_read_sector(lba, sec)) return 0x0fffffffU;
    return _simpleos_rd32(sec + off) & 0x0fffffffU;
}

/* Build an uppercase 8.3 (11-byte, space-padded) name key from one path
 * component. Returns 1 on success, 0 if the component is empty/too long. */
static int _simpleos_make_8_3(const char *comp, uint32_t len, char out11[11])
{
    for (uint32_t i = 0; i < 11U; i++) out11[i] = ' ';
    if (len == 0U || len > 12U) return 0;
    uint32_t i = 0, o = 0;
    /* base name (up to 8 chars before '.') */
    while (i < len && comp[i] != '.' && o < 8U) {
        char c = comp[i++];
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        out11[o++] = c;
    }
    while (i < len && comp[i] != '.') i++;
    if (i < len && comp[i] == '.') {
        i++;
        o = 8;
        while (i < len && o < 11U) {
            char c = comp[i++];
            if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
            out11[o++] = c;
        }
    }
    return 1;
}

static int _simpleos_name_eq(const uint8_t *e, const char name11[11])
{
    for (uint32_t i = 0; i < 11U; i++) {
        if ((char)e[i] != name11[i]) return 0;
    }
    return 1;
}

/* ---- VFAT long-file-name support for the syscall-layer path resolver ----
 *
 * fsexec_include_tree_insert.py stages the guest /INCLUDE header tree with
 * LFN entries for every name that is not exactly its uppercase 8.3 form
 * (e.g. "__algorithm", "c++", "to_chars_base_10.h"); hundreds of the 2149
 * staged names collide in pure 8.3, so short-name-only matching cannot
 * resolve the libc++ tree. The encoding below mirrors the guest Simple-side
 * validator (src/lib/nogc_async_mut/fs_driver/fat32_parsers.spl): 13 UTF-16LE
 * units at the standard byte offsets, 0x40 flag + highest sequence on the
 * physically-first slot (which carries the name TAIL), one 0x0000 then
 * 0xFFFF padding on the terminal slot, checksum over the 11 SFN bytes. */

/* VFAT LFN unit byte offsets (lo byte; hi byte is offset+1) in a 32-byte
 * directory slot. */
static const uint8_t _simpleos_lfn_pos[13] = {
    1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30
};

static uint8_t _simpleos_sfn_checksum(const uint8_t *e)
{
    uint32_t sum = 0;
    for (int i = 0; i < 11; i++) {
        uint32_t carry = (sum & 1U) ? 0x80U : 0U;
        sum = (carry + (sum >> 1) + e[i]) & 0xFFU;
    }
    return (uint8_t)sum;
}

/* Decode one LFN slot's name units. Returns the unit count, or -1 when a
 * unit is outside the printable-ASCII range this lane stages. */
static int _simpleos_lfn_slot_units(const uint8_t *e, char out[13])
{
    int n = 0;
    for (int i = 0; i < 13; i++) {
        uint32_t u = _simpleos_rd16(e + _simpleos_lfn_pos[i]);
        if (u == 0U || u == 0xFFFFU) break;
        if (u >= 0x80U) return -1;
        out[n++] = (char)u;
    }
    return n;
}

/* ASCII case-insensitive equality between a raw path component (mixed case)
 * and a reconstructed LFN name. */
static int _simpleos_comp_eq_lfn(const char *comp, uint32_t comp_len,
                                 const char *lfn, int lfn_len)
{
    if ((int)comp_len != lfn_len) return 0;
    for (uint32_t i = 0; i < comp_len; i++) {
        char a = comp[i];
        char b = lfn[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
        if (a != b) return 0;
    }
    return 1;
}

/* Render an 8.3 short-name entry to its dot-name form ("SORT    H  " ->
 * "sort.h", "REMOVE_C H  "-style truncations render as "remove_c.h") and
 * compare case-insensitively against a raw path component. Comparing NAMES
 * (not raw 11-byte SFNs) matters: make_8_3("remove_cv.h") collides with
 * remove_const.h's stored SFN bytes, while the rendered comparison keeps
 * the truncated spellings distinct — the same equivalence the guest
 * Simple-side FAT driver uses (fat32_parsers._parse_short_name). */
static int _simpleos_comp_eq_sfn(const uint8_t *e, const char *comp,
                                 uint32_t comp_len)
{
    char rendered[13];
    uint32_t n = 0;
    uint32_t base = 8U;
    while (base > 0U && e[base - 1U] == 0x20U) base--;
    for (uint32_t i = 0; i < base; i++) {
        char c = (char)e[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        rendered[n++] = c;
    }
    uint32_t ext = 11U;
    while (ext > 8U && e[ext - 1U] == 0x20U) ext--;
    if (ext > 8U) {
        rendered[n++] = '.';
        for (uint32_t i = 8U; i < ext; i++) {
            char c = (char)e[i];
            if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
            rendered[n++] = c;
        }
    }
    if (n != comp_len) return 0;
    for (uint32_t i = 0; i < comp_len; i++) {
        char a = comp[i];
        char b = rendered[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (a != b) return 0;
    }
    return 1;
}

#include "../../common/boot/fat32_reserved_name.h"

/* Scan a directory cluster chain for ONE path component (no '/'), matching
 * either its VFAT long name (case-insensitive) or its 8.3 short name
 * (exact). want_dir selects the entry type: 1 = directory (intermediate
 * path components), 0 = regular file, -1 = either (the FINAL component —
 * stat/open legitimately target directories, e.g. cc1 -v stats each -I
 * dir). On a match sets *size_out (file size; 0 for directories) and
 * *is_dir_out (when non-null), and returns the first cluster (>=2).
 * Returns 0 if not found. Without `walk` it looks for the folder that is called
 * `comp`, ending in NUL, by its long or short name: see fat32_reserved_name.h. */
static uint32_t _simpleos_find_entry(uint32_t dir_cluster,
                                     const char *comp, uint32_t comp_len,
                                     int want_dir, uint32_t *size_out,
                                     int *is_dir_out, Fat32ReservedWalk *walk)
{
    uint8_t slot[32];
    int has_slot = 0;   /* the entry before was a long-name slot, kept in `slot` */
    uint8_t sec[512];
    char lfn[256];
    int lfn_len = 0;
    int lfn_next = 0;
    int lfn_ck = -1;
    uint32_t cluster = dir_cluster;
    while (cluster >= 2U && cluster < 0x0ffffff8U) {
        uint32_t first_lba = _simpleos_fat_cluster_lba(cluster);
        for (uint32_t s = 0; s < (uint32_t)g_arm_fat32_spc; s++) {
            if (!_simpleos_blk_read_sector(first_lba + s, sec)) return walk ? 0U : FAT32_NAMED_UNREAD;
            for (uint32_t off = 0; off < 512U; off += 32U) {
                const uint8_t *e = sec + off;
                if (e[0] == 0x00U) return 0;          /* end of directory */
                int after_slot = has_slot;
                has_slot = 0;
                if (e[0] == 0xe5U) {                  /* deleted: breaks LFN chain */
                    lfn_len = 0; lfn_next = 0; lfn_ck = -1;
                    continue;
                }
                if (e[11] == 0x0fU) {                 /* LFN slot */
                    __builtin_memcpy(slot, e, 32);
                    has_slot = 1;
                    int seq = e[0] & 0x1fU;
                    char units[13];
                    int un = _simpleos_lfn_slot_units(e, units);
                    if (e[0] & 0x40U) {               /* chain start: name tail */
                        lfn_ck = e[13];
                        lfn_next = seq;
                    }
                    if (lfn_ck >= 0 && un >= 0 && seq == lfn_next &&
                        (int)e[13] == lfn_ck &&
                        (seq - 1) * 13 + un <= (int)sizeof(lfn)) {
                        __builtin_memcpy(lfn + (seq - 1) * 13, units,
                                         (uint32_t)un);
                        /* Only the 0x40 (tail) slot sets the name end; the
                         * head slots arriving later fill earlier positions
                         * and must not shrink lfn_len. */
                        if (e[0] & 0x40U)
                            lfn_len = (seq - 1) * 13 + un;
                        lfn_next = seq - 1;
                    } else {
                        lfn_len = 0; lfn_next = 0; lfn_ck = -1;
                    }
                    continue;
                }
                int is_dir = (e[11] & 0x10U) != 0;
                int matched = 0;
                if (lfn_ck >= 0 && lfn_next == 0 && lfn_len > 0 &&
                    _simpleos_sfn_checksum(e) == (uint8_t)lfn_ck &&
                    _simpleos_comp_eq_lfn(comp, comp_len, lfn, lfn_len))
                    matched = 1;
                if (!matched && _simpleos_comp_eq_sfn(e, comp, comp_len))
                    matched = 1;
                lfn_len = 0; lfn_next = 0; lfn_ck = -1;
                if (!walk) matched = fat32_reserved_called(e, after_slot ? slot : (const uint8_t *)0, comp);
                if (!matched) continue;
                if (want_dir >= 0 && is_dir != want_dir) continue;
                if (walk && !fat32_reserved_step(walk, dir_cluster, e, after_slot ? slot : (const uint8_t *)0, comp, comp_len)) return 0;
                if (size_out) *size_out = _simpleos_rd32(e + 28U);
                if (is_dir_out) *is_dir_out = is_dir;
                return ((uint32_t)_simpleos_rd16(e + 20U) << 16) |
                       _simpleos_rd16(e + 26U);
            }
        }
        cluster = _simpleos_fat_next(cluster);
    }
    return 0;
}

static uint32_t _simpleos_named_folder(uint32_t dir_cluster, const char *name)
{
    return _simpleos_find_entry(dir_cluster, name, (uint32_t)__builtin_strlen(name), 1, 0, 0, (Fat32ReservedWalk *)0);
}

/* Resolve an absolute path like /sys/apps/hello_world.smf to its first cluster
 * and size by walking each directory component from the root. Returns first
 * cluster (>=2) and sets *size_out, or 0 if not found. */
static uint32_t _simpleos_resolve_path(const char *path, int64_t path_len, uint32_t *size_out,
                                       int *is_dir_out)
{
    if (size_out) *size_out = 0;
    if (is_dir_out) *is_dir_out = 0;
    if (!path || path_len <= 0) return 0;

    /* probe BPB so geometry is valid (also confirms sector 0 magic) */
    if (rt_arm_fat32_probe_bpb_from_virtio() == (RuntimeValue)0ULL) return 0;

    uint32_t cluster = 2U;      /* root cluster */
    int64_t i = 0;
    uint32_t found_size = 0;
    int found_is_dir = 0;
    int matched_any = 0;
    Fat32ReservedWalk walk = { cluster, 0, 0, _simpleos_named_folder };

    while (i < path_len) {
        while (i < path_len && path[i] == '/') i++;
        int64_t start = i;
        while (i < path_len && path[i] != '/') i++;
        uint32_t comp_len = (uint32_t)(i - start);
        if (comp_len == 0U) break;

        int is_last = 1;
        for (int64_t j = i; j < path_len; j++) {
            if (path[j] != '/') { is_last = 0; break; }
        }

        /* Intermediate components must be directories; the final component
         * may be either (clang stats/opens directories, e.g. each -I dir). */
        uint32_t sz = 0;
        int isd = 0;
        uint32_t next = _simpleos_find_entry(cluster, path + start, comp_len,
                                             is_last ? -1 : 1, &sz, &isd, &walk);
        if (next < 2U) return 0;
        cluster = next;
        found_size = sz;
        found_is_dir = isd;
        matched_any = 1;
        if (is_last) break;
    }

    if (!matched_any) return 0;
    if (size_out) *size_out = found_size;
    if (is_dir_out) *is_dir_out = found_is_dir;
    return cluster;
}

/* Read a file's full contents (size bytes) into out (capacity cap). Returns
 * bytes copied. */
static uint32_t _simpleos_read_chain(uint32_t first_cluster, uint32_t size,
                                     uint8_t *out, uint32_t cap)
{
    uint8_t sec[512];
    if (first_cluster < 2U || size == 0U || size > cap) return 0;
    uint32_t copied = 0;
    uint32_t cur = first_cluster;
    while (cur >= 2U && cur < 0x0ffffff8U && copied < size) {
        uint32_t first_lba = _simpleos_fat_cluster_lba(cur);
        for (uint32_t s = 0; s < (uint32_t)g_arm_fat32_spc && copied < size; s++) {
            if (!_simpleos_blk_read_sector(first_lba + s, sec)) return 0;
            for (uint32_t k = 0; k < 512U && copied < size; k++) {
                out[copied++] = sec[k];
            }
        }
        if (copied >= size) break;
        cur = _simpleos_fat_next(cur);
    }
    return copied;
}

static size_t _arm64_collector_nonce_line_length(const uint8_t *slot, size_t slot_len)
{
    static const char prefix[] = "SOSIX_COLLECTOR_RUN_NONCE=";
    if (!slot || slot_len <= sizeof(prefix) - 1U || slot_len > 118U) return 0;
    for (size_t i = 0; i + 1U < sizeof(prefix); i++) {
        if (slot[i] != (uint8_t)prefix[i]) return 0;
    }
    size_t i = sizeof(prefix) - 1U;
    size_t nonce_begin = i;
    while (i < slot_len && slot[i] != '\n') {
        uint8_t c = slot[i];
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
    uint8_t slot[118];
    if (!_simpleos_blk_bringup()) return 0;
    uint32_t file_size = 0;
    uint32_t cluster = _simpleos_resolve_path("/SOSIXNON.TXT", 13, &file_size, 0);
    if (cluster < 2U || file_size == 0U || file_size > 118U) return 0;
    if (_simpleos_read_chain(cluster, file_size, slot, 118U) != file_size) return 0;
    size_t line_len = _arm64_collector_nonce_line_length(slot, (size_t)file_size);
    if (line_len == 0U) return 0;
    for (size_t i = 0; i < line_len; i++) serial_putchar((char)slot[i]);
    return 1;
}

/* ---- simpleos_fat32_* bridges (text -> (const char*, int64_t)) ---- */

int64_t simpleos_fat32_read_path_size(const char *path, int64_t path_len)
{
    if (!_simpleos_blk_bringup()) return 0;
    uint32_t file_size = 0;
    uint32_t cluster = _simpleos_resolve_path(path, path_len, &file_size, 0);
    if (cluster < 2U) return 0;
    return (int64_t)file_size;
}

int64_t simpleos_fat32_read_path(const char *path, int64_t path_len)
{
    if (!_simpleos_blk_bringup()) return -1;
    uint32_t file_size = 0;
    uint32_t cluster = _simpleos_resolve_path(path, path_len, &file_size, 0);
    if (cluster < 2U || file_size == 0U) return -1;
    if (file_size > simpleos_fat32_path_read_buf_size) return -2;
    __builtin_memset(simpleos_fat32_path_read_buf, 0, file_size);
    uint32_t read = _simpleos_read_chain(cluster, file_size,
                                         simpleos_fat32_path_read_buf,
                                         simpleos_fat32_path_read_buf_size);
    if (read != file_size) return -3;
    return 0;
}

RuntimeValue simpleos_fat32_read_path_array(const char *path, int64_t path_len)
{
    if (!_simpleos_blk_bringup()) return rt_array_new((RuntimeValue)0);
    uint32_t file_size = 0;
    uint32_t cluster = _simpleos_resolve_path(path, path_len, &file_size, 0);
    if (cluster < 2U || file_size == 0U ||
        file_size > simpleos_fat32_path_read_buf_size)
        return rt_array_new((RuntimeValue)0);
    __builtin_memset(simpleos_fat32_path_read_buf, 0, file_size);
    uint32_t read = _simpleos_read_chain(cluster, file_size,
                                         simpleos_fat32_path_read_buf,
                                         simpleos_fat32_path_read_buf_size);
    if (read != file_size) return rt_array_new((RuntimeValue)0);

    RuntimeArray *a = _arm64_array_alloc((size_t)file_size);
    if (!a) return rt_array_new((RuntimeValue)0);
    a->len = file_size;
    for (uint32_t i = 0; i < file_size; i++)
        a->items[i] = ENCODE_INT((int64_t)simpleos_fat32_path_read_buf[i]);
    return ENCODE_PTR(a);
}

RuntimeValue rt_arm_array_len_u32(RuntimeValue arr);
int64_t rt_bytes_u8_at(RuntimeValue arr, int64_t idx)
{
    if (idx < 0) idx += (int64_t)rt_arm_array_len_u32(arr);
    if (idx < 0) return 0;
    return (int64_t)(uint64_t)rt_arm_array_get_byte_u32(arr, (RuntimeValue)(uint64_t)idx);
}

int64_t rt_typed_bytes_u64_le_at(RuntimeValue arr, int64_t idx)
{
    int64_t len = (int64_t)rt_arm_array_len_u32(arr);
    if (idx < 0 || idx + 8 > len) return 0;
    uint64_t out = 0;
    for (int64_t k = 0; k < 8; k++) {
        uint64_t b = (uint64_t)rt_bytes_u8_at(arr, idx + k) & 0xFFULL;
        out |= b << (uint64_t)(k * 8);
    }
    return (int64_t)out;
}

static uint64_t arm64_array_byte_at_raw_index(RuntimeValue arr, uint64_t idx);

RuntimeValue rt_array_get_byte_raw(RuntimeValue arr, RuntimeValue idx_val)
{
    uint64_t idx = IS_INT(idx_val) ? (uint64_t)DECODE_INT(idx_val) : (uint64_t)idx_val;
    return (RuntimeValue)arm64_array_byte_at_raw_index(arr, idx);
}

/* 0 for an index past the end and for a value that is no array. */
static uint64_t arm64_array_byte_at_raw_index(RuntimeValue arr, uint64_t idx)
{
    RuntimeArray *tagged = IS_HEAP(arr) ? (RuntimeArray *)DECODE_PTR(arr) : (RuntimeArray *)0;
    if (tagged && arm64_heap_contains(tagged, sizeof(RuntimeArray)) && tagged->hdr.type == HEAP_ARRAY && _arm64_arr_has_items(tagged) && tagged->len <= tagged->cap && idx < tagged->len) {
        RuntimeValue v = tagged->items[idx];
        if (IS_INT(v)) return (uint64_t)DECODE_INT(v);
        return (uint64_t)(uint8_t)(uint64_t)v;
    }
    RuntimeArray *raw = (RuntimeArray *)(uintptr_t)(uint64_t)arr;
    if (raw && arm64_heap_contains(raw, sizeof(RuntimeArray)) && raw->hdr.type == HEAP_ARRAY && _arm64_arr_has_items(raw) && raw->len <= raw->cap && idx < raw->len) {
        RuntimeValue v = raw->items[idx];
        if (IS_INT(v)) return (uint64_t)DECODE_INT(v);
        return (uint64_t)(uint8_t)(uint64_t)v;
    }
    return 0;
}

RuntimeValue rt_arm_array_get_byte_u32(RuntimeValue arr, RuntimeValue idx_val)
{
    uint64_t idx = (uint64_t)idx_val;
    return (RuntimeValue)arm64_array_byte_at_raw_index(arr, idx);
}

RuntimeValue rt_arm_array_len_u32(RuntimeValue arr)
{
    RuntimeArray *tagged = IS_HEAP(arr) ? (RuntimeArray *)DECODE_PTR(arr) : (RuntimeArray *)0;
    if (tagged && arm64_heap_contains(tagged, sizeof(RuntimeArray)) && tagged->hdr.type == HEAP_ARRAY && tagged->len <= tagged->cap) {
        return (RuntimeValue)tagged->len;
    }
    RuntimeArray *raw = (RuntimeArray *)(uintptr_t)(uint64_t)arr;
    if (raw && arm64_heap_contains(raw, sizeof(RuntimeArray)) && raw->hdr.type == HEAP_ARRAY && raw->len <= raw->cap) {
        return (RuntimeValue)raw->len;
    }
    return 0;
}

RuntimeValue rt_arm_array_get_u16_le(RuntimeValue arr, RuntimeValue idx_val)
{
    uint64_t idx = (uint64_t)idx_val;
    if ((int64_t)idx < 0) return 0;
    uint64_t lo = arm64_array_byte_at_raw_index(arr, idx);
    uint64_t hi = arm64_array_byte_at_raw_index(arr, idx + 1ULL);
    return (RuntimeValue)(lo | (hi << 8));
}

RuntimeValue rt_arm_array_get_u32_le(RuntimeValue arr, RuntimeValue idx_val)
{
    uint64_t idx = (uint64_t)idx_val;
    if ((int64_t)idx < 0) return 0;
    uint64_t b0 = arm64_array_byte_at_raw_index(arr, idx);
    uint64_t b1 = arm64_array_byte_at_raw_index(arr, idx + 1ULL);
    uint64_t b2 = arm64_array_byte_at_raw_index(arr, idx + 2ULL);
    uint64_t b3 = arm64_array_byte_at_raw_index(arr, idx + 3ULL);
    return (RuntimeValue)(b0 | (b1 << 8) | (b2 << 16) | (b3 << 24));
}

RuntimeValue rt_arm_array_append_bytes(RuntimeValue dst_val, RuntimeValue src_val, RuntimeValue max_count_val)
{
    RuntimeArray *dst = (RuntimeArray *)(IS_HEAP(dst_val) ? DECODE_PTR(dst_val) : (void *)(uintptr_t)(uint64_t)dst_val);
    if (!dst || dst->hdr.type != HEAP_ARRAY) return ENCODE_INT(0);
    uint64_t max_count = (uint64_t)max_count_val;
    uint64_t src_len = (uint64_t)rt_arm_array_len_u32(src_val);
    uint64_t appended = 0;
    while (appended < max_count && appended < src_len) {
        if (dst->len >= dst->cap) break;
        dst->items[dst->len++] = ENCODE_INT(arm64_array_byte_at_raw_index(src_val, appended));
        appended++;
    }
    return (RuntimeValue)appended;
}

RuntimeValue rt_arm_array_append_sector(RuntimeValue dst_val, RuntimeValue src_val)
{
    return rt_arm_array_append_bytes(dst_val, src_val, (RuntimeValue)512ULL);
}

RuntimeValue rt_arm_array_append_to_capacity(RuntimeValue dst_val, RuntimeValue src_val)
{
    RuntimeArray *dst = (RuntimeArray *)(IS_HEAP(dst_val) ? DECODE_PTR(dst_val) : (void *)(uintptr_t)(uint64_t)dst_val);
    if (!dst || dst->hdr.type != HEAP_ARRAY || dst->len > dst->cap) return (RuntimeValue)0ULL;
    return rt_arm_array_append_bytes(dst_val, src_val, (RuntimeValue)(dst->cap - dst->len));
}

RuntimeValue rt_arm64_fs_ls_emit_cluster(RuntimeValue data_val)
{
    RuntimeArray *data = (RuntimeArray *)(IS_HEAP(data_val) ? DECODE_PTR(data_val) : (void *)(uintptr_t)(uint64_t)data_val);
    if (!data || data->hdr.type != HEAP_ARRAY || data->len > data->cap) return (RuntimeValue)0ULL;
    uint32_t entries = 0;
    for (uint64_t off = 0; off + 32ULL <= data->len; off += 32ULL) {
        uint8_t name[11];
        for (uint32_t i = 0; i < 11U; i++) name[i] = (uint8_t)arm64_array_byte_at_raw_index(data_val, off + i);
        uint8_t first = name[0];
        uint8_t attr = (uint8_t)arm64_array_byte_at_raw_index(data_val, off + 11ULL);
        if (first == 0x00U) break;
        if (first == 0xe5U || attr == 0x0fU || (attr & 0x08U) != 0U || first == '.') continue;
        serial_puts("FS_LS_ENTRY name=");
        uint32_t base_end = 8U;
        uint32_t ext_end = 11U;
        while (base_end > 0U && name[base_end - 1U] == ' ') base_end--;
        while (ext_end > 8U && name[ext_end - 1U] == ' ') ext_end--;
        for (uint32_t i = 0; i < base_end; i++) serial_putchar((char)name[i]);
        if (ext_end > 8U) {
            serial_putchar('.');
            for (uint32_t i = 8U; i < ext_end; i++) serial_putchar((char)name[i]);
        }
        serial_puts("\r\n");
        entries++;
    }
    return (RuntimeValue)entries;
}

int32_t rt_arm_array_len_i32_raw(RuntimeValue arr)
{
    uint64_t len = (uint64_t)rt_arm_array_len_u32(arr);
    if (len > 0x7fffffffULL) return 0x7fffffff;
    return (int32_t)len;
}

RuntimeValue rt_arm_fs_classify_path(RuntimeValue path_value)
{
    uintptr_t heap_base = (uintptr_t)_heap;
    uintptr_t heap_used_end = heap_base + _heap_state.used;
    return (RuntimeValue)arm_fs_classify_runtime_string(
        (uint64_t)path_value, heap_base, heap_used_end, HEAP_STRING);
}

RuntimeValue rt_arm_array_clone_bytes(RuntimeValue src_val)
{
    uint64_t src_len = (uint64_t)rt_arm_array_len_u32(src_val);
    RuntimeValue dst_val = rt_array_new_with_cap((RuntimeValue)src_len);
    RuntimeArray *dst = (RuntimeArray *)(IS_HEAP(dst_val) ? DECODE_PTR(dst_val) : (void *)(uintptr_t)(uint64_t)dst_val);
    if (!dst || dst->hdr.type != HEAP_ARRAY) return dst_val;
    for (uint64_t i = 0; i < src_len && dst->len < dst->cap; i++) {
        dst->items[dst->len++] = ENCODE_INT(arm64_array_byte_at_raw_index(src_val, i));
    }
    return dst_val;
}

RuntimeValue rt_arm_array_slice_bytes(RuntimeValue src_val, RuntimeValue offset_val, RuntimeValue size_val)
{
    uint64_t src_len = (uint64_t)rt_arm_array_len_u32(src_val);
    uint64_t offset = (uint64_t)offset_val;
    uint64_t size = (uint64_t)size_val;
    if (offset > src_len) offset = src_len;
    if (size > src_len - offset) size = src_len - offset;
    RuntimeValue dst_val = rt_array_new_with_cap((RuntimeValue)size);
    RuntimeArray *dst = (RuntimeArray *)(IS_HEAP(dst_val) ? DECODE_PTR(dst_val) : (void *)(uintptr_t)(uint64_t)dst_val);
    if (!dst || dst->hdr.type != HEAP_ARRAY) return dst_val;
    for (uint64_t i = 0; i < size && dst->len < dst->cap; i++) {
        dst->items[dst->len++] = ENCODE_INT(arm64_array_byte_at_raw_index(src_val, offset + i));
    }
    return dst_val;
}

RuntimeValue rt_arm_array_empty_exact(void)
{
    RuntimeArray *a = _arm64_array_alloc(0);
    if (!a) return NIL_VALUE;
    return ENCODE_PTR(a);
}

static uint16_t arm64_elf_u16(RuntimeValue bytes, uint64_t off)
{
    return (uint16_t)(arm64_array_byte_at_raw_index(bytes, off) |
        (arm64_array_byte_at_raw_index(bytes, off + 1ULL) << 8));
}

static uint32_t arm64_elf_u32(RuntimeValue bytes, uint64_t off)
{
    return (uint32_t)(arm64_array_byte_at_raw_index(bytes, off) |
        (arm64_array_byte_at_raw_index(bytes, off + 1ULL) << 8) |
        (arm64_array_byte_at_raw_index(bytes, off + 2ULL) << 16) |
        (arm64_array_byte_at_raw_index(bytes, off + 3ULL) << 24));
}

static uint64_t arm64_elf_u64(RuntimeValue bytes, uint64_t off)
{
    return (uint64_t)arm64_elf_u32(bytes, off) | ((uint64_t)arm64_elf_u32(bytes, off + 4ULL) << 32);
}

static uint64_t arm64_elf_len(RuntimeValue bytes)
{
    return (uint64_t)rt_arm_array_len_u32(bytes);
}

static int arm64_elf64_header_ok(RuntimeValue bytes);

static RuntimeValue g_arm64_exec_image = NIL_VALUE;

RuntimeValue rt_arm64_set_exec_image(RuntimeValue bytes)
{
    if (arm64_elf64_header_ok(bytes)) g_arm64_exec_image = bytes;
    return NIL_VALUE;
}

static RuntimeValue arm64_exec_image_or(RuntimeValue bytes)
{
    if (arm64_elf64_header_ok(bytes)) return bytes;
    if (arm64_elf64_header_ok(g_arm64_exec_image)) return g_arm64_exec_image;
    return bytes;
}

uint64_t rt_arm_smf_elf_stub_size(RuntimeValue bytes)
{
    uint64_t len = arm64_elf_len(bytes);
    if (len < 132ULL) return 0;
    if (arm64_array_byte_at_raw_index(bytes, 0) != 0x7FULL) return 0;
    if (arm64_array_byte_at_raw_index(bytes, 1) != 0x45ULL) return 0;
    if (arm64_array_byte_at_raw_index(bytes, 2) != 0x4CULL) return 0;
    if (arm64_array_byte_at_raw_index(bytes, 3) != 0x46ULL) return 0;
    uint64_t trailer = len - 128ULL;
    if (arm64_array_byte_at_raw_index(bytes, trailer) != 0x53ULL) return 0;
    if (arm64_array_byte_at_raw_index(bytes, trailer + 1ULL) != 0x4DULL) return 0;
    if (arm64_array_byte_at_raw_index(bytes, trailer + 2ULL) != 0x46ULL) return 0;
    if (arm64_array_byte_at_raw_index(bytes, trailer + 3ULL) != 0x00ULL) return 0;
    uint64_t stub_size = arm64_elf_u32(bytes, trailer + 52ULL);
    if (stub_size > 0ULL && stub_size <= trailer) return stub_size;
    return trailer;
}

static int arm64_elf64_header_ok(RuntimeValue bytes)
{
    uint64_t len = arm64_elf_len(bytes);
    if (len < 64ULL) return 0;
    if (arm64_array_byte_at_raw_index(bytes, 0) != 0x7FULL) return 0;
    if (arm64_array_byte_at_raw_index(bytes, 1) != 0x45ULL) return 0;
    if (arm64_array_byte_at_raw_index(bytes, 2) != 0x4CULL) return 0;
    if (arm64_array_byte_at_raw_index(bytes, 3) != 0x46ULL) return 0;
    if (arm64_array_byte_at_raw_index(bytes, 4) != 2ULL) return 0;
    if (arm64_array_byte_at_raw_index(bytes, 5) != 1ULL) return 0;
    if (arm64_elf_u16(bytes, 18) != 183U) return 0;
    if (arm64_elf_u16(bytes, 52) != 64U) return 0;
    if (arm64_elf_u16(bytes, 54) != 56U) return 0;
    uint64_t phoff = arm64_elf_u64(bytes, 32);
    uint64_t phnum = arm64_elf_u16(bytes, 56);
    if (phoff > len) return 0;
    if (phnum > 256ULL) return 0;
    if (phoff + phnum * 56ULL > len) return 0;
    return 1;
}

static uint64_t arm64_elf64_load_phoff(RuntimeValue bytes, uint32_t wanted)
{
    if (!arm64_elf64_header_ok(bytes)) return UINT64_MAX;
    uint64_t phoff = arm64_elf_u64(bytes, 32);
    uint64_t phnum = arm64_elf_u16(bytes, 56);
    uint32_t seen = 0;
    for (uint64_t idx = 0; idx < phnum; idx++) {
        uint64_t off = phoff + idx * 56ULL;
        if (arm64_elf_u32(bytes, off) == 1U) {
            if (seen == wanted) return off;
            seen++;
        }
    }
    return UINT64_MAX;
}

/* The page-table arenas follow the linked image, which includes the C heap, the
 * stack and all zero-fill; the page pool follows them up to the end of RAM that
 * the linker script names. That end is the board's memory contract, not a probe
 * of the RAM installed. */
extern char _kernel_end[];
extern char __arm64_ram_end[];
#define ARM64_UAS_REGION_SIZE 0x00800000ULL
#define ARM64_UAS_TABLE_BYTES 0x00100000ULL
/* What a program can fill: the rest of its region, without the last page, which
 * the start check can use as a stack. The next region starts with page tables. */
#define ARM64_UAS_IMAGE_BYTES (ARM64_UAS_REGION_SIZE - ARM64_UAS_TABLE_BYTES - 4096ULL)
#define ARM64_UAS_MAX_SPACES 16U
#define ARM64_MAX_RECORDED_HANDOFFS 64U
#define ARM64_PTE_VALID (1ULL << 0)
#define ARM64_PTE_TABLE (1ULL << 1)
#define ARM64_PTE_AF (1ULL << 10)
#define ARM64_PTE_SH_INNER (3ULL << 8)
#define ARM64_PTE_AP_RW_ALL (1ULL << 6)
#define ARM64_PTE_AP_RO_EL1 (2ULL << 6)
#define ARM64_PTE_AP_RO_ALL (3ULL << 6)
#define ARM64_PTE_UXN (1ULL << 54)
#define ARM64_PTE_PXN (1ULL << 53)
#define ARM64_PTE_OUTPUT_MASK 0x0000FFFFFFFFF000ULL
#define ARM64_VM_WRITABLE 2U
#define ARM64_VM_USER 4U
#define ARM64_VM_NO_EXECUTE 32U
#define ARM64_MAIR_NORMAL 0xFFULL
#define ARM64_MAIR_DEVICE 0x00ULL
#define ARM64_MAIR_VALUE (ARM64_MAIR_NORMAL | (ARM64_MAIR_DEVICE << 8))
#define ARM64_TCR_T0SZ 16ULL
#define ARM64_TCR_TG0_4KB (0ULL << 14)
#define ARM64_TCR_SH0_INNER (3ULL << 12)
#define ARM64_TCR_ORGN0_WBWA (1ULL << 10)
#define ARM64_TCR_IRGN0_WBWA (1ULL << 8)
#define ARM64_TCR_VALUE (ARM64_TCR_T0SZ | ARM64_TCR_TG0_4KB | ARM64_TCR_SH0_INNER | ARM64_TCR_ORGN0_WBWA | ARM64_TCR_IRGN0_WBWA)
#define ARM64_SCTLR_M 1ULL

typedef struct {
    uint64_t root;
    uint64_t next_table;
    uint64_t table_end;
    uint32_t pop_l0;
    uint32_t pop_l1;
    uint32_t pop_l2;
    uint32_t pop_l3;
} Arm64UserAsArena;

typedef struct {
    uint64_t pid;
    uint64_t entry;
    uint64_t sp;
    uint64_t root;
    uint8_t valid;
} Arm64RecordedHandoffSlot;

static Arm64UserAsArena arm64_user_as_arenas[ARM64_UAS_MAX_SPACES];
static uint32_t arm64_user_as_count = 0;
static Arm64RecordedHandoffSlot arm64_recorded_handoffs[ARM64_MAX_RECORDED_HANDOFFS];
static uint64_t arm64_recorded_user_entry = 0;
static uint64_t arm64_recorded_user_sp = 0;
static uint64_t arm64_recorded_user_root = 0;
static uint64_t arm64_last_elf_virtual_entry = 0;
static uint64_t arm64_last_elf_direct_entry = 0;
static uint8_t arm64_user_stdout_bytes[ARM64_USER_STDOUT_MAX];
static uint32_t arm64_user_stdout_len = 0;

/* Physical page pool for the ring-3 payload launcher: image PT_LOAD copies,
 * the user stack, and the anonymous mmap heap all bump-allocate from this
 * fixed window (guest RAM above the UAS arenas). Reset per launch — a dead
 * process's pages are reusable because every page is re-zeroed on allocation
 * and each launch installs a fresh address space. */
#define ARM64_USER_PAGE_POOL_BYTES 0x40000000ULL /* at most 1 GiB: the guest's
    malloc returns no pages, so a compiler run needs its high-water mark */
#define ARM64_UAS_REGION_BASE \
    (((uintptr_t)_kernel_end + ARM64_UAS_REGION_SIZE - 1) & ~(ARM64_UAS_REGION_SIZE - 1))
#define ARM64_USER_PAGE_POOL_BASE \
    (ARM64_UAS_REGION_BASE + ARM64_UAS_REGION_SIZE * ARM64_UAS_MAX_SPACES)

uint64_t simpleos_arm64_uas_base(void)
{
    return (uint64_t)ARM64_UAS_REGION_BASE;
}

/* Pages handed to Simple code, from the end of the pool downwards: a launch
 * starts the pool over at its beginning and must not hand these out again.
 * Freed frames enter an intrusive singly-linked free-list and shrink the
 * high-water mark whenever contiguous frames at the lower edge are free. */
#define ARM64_USER_FRAME_FREE_MAGIC 0x4652454555465231ULL /* "FREEUFR1" */
static uint64_t arm64_user_frame_bytes = 0;
static uint64_t arm64_user_frame_free_head = 0;
static uint64_t arm64_user_frame_free_count = 0;

static void arm64_zero_page(uint64_t phys);
static void arm64_close_user_files(uint64_t root);

static uint64_t arm64_user_pool_total_bytes(void)
{
    uint64_t base = ARM64_USER_PAGE_POOL_BASE;
    uint64_t limit = (uintptr_t)__arm64_ram_end;
    if (base >= limit) return 0;
    uint64_t available = (limit - base) & ~4095ULL;
    if (available > ARM64_USER_PAGE_POOL_BYTES) available = ARM64_USER_PAGE_POOL_BYTES;
    return available;
}

static uint64_t arm64_user_pool_capacity(void)
{
    uint64_t available = arm64_user_pool_total_bytes();
    if (available <= arm64_user_frame_bytes) return 0;
    return available - arm64_user_frame_bytes;
}

static uint64_t arm64_user_page_pool_off = 0;
/* Per-launch anonymous mmap cursor (bump, no free). Sits above the image's
 * link range and below the kernel identity window in the user tables. */
#define ARM64_USER_HEAP_BASE  0x20000000ULL
#define ARM64_USER_HEAP_LIMIT 0x40000000ULL /* RAM, and the kernel in it, starts here */
static uint64_t arm64_user_heap_va = ARM64_USER_HEAP_BASE;

static uint64_t arm64_user_page_alloc(void)
{
    uint64_t capacity = arm64_user_pool_capacity();
    if (capacity < 4096ULL || arm64_user_page_pool_off > capacity - 4096ULL) return 0;
    uint64_t page = ARM64_USER_PAGE_POOL_BASE + arm64_user_page_pool_off;
    arm64_user_page_pool_off += 4096ULL;
    return page;
}

static int arm64_user_frame_on_freelist(uint64_t phys)
{
    uint64_t cur = arm64_user_frame_free_head;
    uint64_t limit = arm64_user_frame_free_count + 1ULL;
    while (cur != 0ULL && limit-- > 0ULL) {
        if (cur == phys) return 1;
        cur = ((volatile uint64_t *)(uintptr_t)cur)[1];
    }
    return 0;
}

static void arm64_user_frame_try_shrink(void)
{
    uint64_t top = ARM64_USER_PAGE_POOL_BASE + arm64_user_pool_total_bytes();
    while (arm64_user_frame_bytes >= 4096ULL) {
        uint64_t edge = top - arm64_user_frame_bytes;
        volatile uint64_t *edge_slot = (volatile uint64_t *)(uintptr_t)edge;
        if (edge_slot[0] != ARM64_USER_FRAME_FREE_MAGIC) break;
        uint64_t cur = arm64_user_frame_free_head;
        volatile uint64_t *prev = NULL;
        uint64_t limit = arm64_user_frame_free_count + 1ULL;
        int found = 0;
        while (cur != 0ULL && limit-- > 0ULL) {
            volatile uint64_t *cur_slot = (volatile uint64_t *)(uintptr_t)cur;
            if (cur == edge) {
                if (prev) prev[1] = cur_slot[1];
                else arm64_user_frame_free_head = cur_slot[1];
                cur_slot[0] = 0ULL;
                cur_slot[1] = 0ULL;
                if (arm64_user_frame_free_count > 0ULL) arm64_user_frame_free_count--;
                arm64_user_frame_bytes -= 4096ULL;
                found = 1;
                break;
            }
            prev = cur_slot;
            cur = cur_slot[1];
        }
        if (!found) break;
    }
}

/* A zeroed page for a program, or 0. Reuses freed boot-pool frames first. */
uint64_t rt_arm64_user_frame_alloc(void)
{
    if (arm64_user_frame_free_head != 0ULL) {
        uint64_t phys = arm64_user_frame_free_head;
        arm64_user_frame_free_head = ((volatile uint64_t *)(uintptr_t)phys)[1];
        if (arm64_user_frame_free_count > 0ULL) arm64_user_frame_free_count--;
        arm64_zero_page(phys);
        return phys;
    }
    uint64_t capacity = arm64_user_pool_capacity();
    if (capacity < 4096ULL || arm64_user_page_pool_off > capacity - 4096ULL) return 0;
    arm64_user_frame_bytes += 4096ULL;
    return ARM64_USER_PAGE_POOL_BASE + capacity - 4096ULL;
}

/* Reclaim a frame carved by rt_arm64_user_frame_alloc().
 * Returns:
 *   0 = outside the ARM64 UAS/boot-pool reserved window (or 0/unaligned); caller may pass to PMM
 *   1 = live downward-carved frame reclaimed (and high-water shrunk if contiguous)
 *   2 = inside the reserved window but not a live downward-carved frame (arena/bump/double-free);
 *       caller MUST NOT pass to PMM. */
int32_t rt_arm64_user_frame_free(uint64_t phys)
{
    if (!phys || (phys & 4095ULL) != 0ULL) return 0;
    uint64_t pool_base = ARM64_USER_PAGE_POOL_BASE;
    uint64_t total = arm64_user_pool_total_bytes();
    uint64_t top = pool_base + total;
    if (phys < ARM64_UAS_REGION_BASE || phys >= top) return 0;
    if (arm64_user_frame_bytes == 0ULL || phys < top - arm64_user_frame_bytes) return 2;
    volatile uint64_t *slot = (volatile uint64_t *)(uintptr_t)phys;
    if (slot[0] == ARM64_USER_FRAME_FREE_MAGIC && arm64_user_frame_on_freelist(phys))
        return 2;
    slot[0] = ARM64_USER_FRAME_FREE_MAGIC;
    slot[1] = arm64_user_frame_free_head;
    arm64_user_frame_free_head = phys;
    arm64_user_frame_free_count++;
    arm64_user_frame_try_shrink();
    return 1;
}

uint64_t rt_arm64_user_frame_in_use_count(void)
{
    uint64_t carved = arm64_user_frame_bytes / 4096ULL;
    return carved >= arm64_user_frame_free_count ? carved - arm64_user_frame_free_count : 0ULL;
}

uint64_t rt_arm64_user_pool_free_bytes(void)
{
    return arm64_user_pool_capacity();
}

uint64_t rt_arm64_user_as_active_count(void)
{
    return (uint64_t)arm64_user_as_count;
}


extern char _start[];
extern char _vectors[];
extern char _stack_top[];
extern char _stack_bottom[];
extern char _sbss[];
extern char __arm64_rodata_start[];
extern char __arm64_data_start[];
extern void _lower_el_aarch64_sync_handler(void);
extern uint64_t arm64_enter_user_virtual(uint64_t root, uint64_t entry,
                                         uint64_t sp, uint64_t mair,
                                         uint64_t tcr);
extern void arm64_user_exit_resume(void);

RuntimeValue rt_arm64_user_as_map_page(RuntimeValue root_val, RuntimeValue virt_val, RuntimeValue phys_val, RuntimeValue flags_val);
RuntimeValue rt_arm64_user_as_translate(RuntimeValue root_val, RuntimeValue virt_val);
uint64_t rt_arm64_handle_user_svc(uint64_t id, uint64_t a0, uint64_t a1,
                                  uint64_t a2, uint64_t a3, uint64_t a4,
                                  uint64_t elr, uint64_t esr);
RuntimeValue rt_arm64_enter_recorded_user_live(void);

RuntimeValue rt_arm64_set_user_stdout_nonce(RuntimeValue bytes)
{
    uint8_t slot[118];
    size_t line_len = arm64_nonce_runtime_line_length(bytes, slot);
    if (line_len == 0U || line_len > ARM64_USER_STDOUT_MAX) return 0;
    for (size_t i = 0; i < line_len; i++) arm64_user_stdout_bytes[i] = slot[i];
    arm64_user_stdout_len = (uint32_t)line_len;
    return 1;
}

static Arm64UserAsArena *arm64_user_as_find(uint64_t root)
{
    if (!root) return NULL;
    for (uint32_t i = 0; i < ARM64_UAS_MAX_SPACES; i++) {
        if (arm64_user_as_arenas[i].root == root) return &arm64_user_as_arenas[i];
    }
    return NULL;
}

static int arm64_user_as_is_loaded(uint64_t root)
{
    if (!root) return 0;
    uint64_t ttbr0 = 0;
    __asm__ volatile("mrs %0, ttbr0_el1" : "=r"(ttbr0));
    return (ttbr0 & ARM64_PTE_OUTPUT_MASK) == root;
}

static int arm64_user_as_table_valid(const Arm64UserAsArena *arena, uint64_t addr)
{
    return addr >= arena->root + 4096ULL && addr < arena->next_table && (addr & 4095ULL) == 0ULL;
}

static void arm64_zero_page(uint64_t phys)
{
    volatile uint64_t *p = (volatile uint64_t *)(uintptr_t)phys;
    for (uint32_t i = 0; i < 512U; i++) p[i] = 0;
}

static uint64_t arm64_user_as_alloc_table(Arm64UserAsArena *arena)
{
    if (!arena || arena->next_table + 4096ULL > arena->table_end) return 0;
    uint64_t page = arena->next_table;
    arena->next_table += 4096ULL;
    arm64_zero_page(page);
    return page;
}

static uint64_t arm64_user_as_ensure_table(Arm64UserAsArena *arena, uint64_t table, uint64_t idx)
{
    volatile uint64_t *entries = (volatile uint64_t *)(uintptr_t)table;
    uint64_t entry = entries[idx];
    if (entry & ARM64_PTE_VALID) return entry & ARM64_PTE_OUTPUT_MASK;
    uint64_t next = arm64_user_as_alloc_table(arena);
    if (!next) return 0;
    entries[idx] = (next & ARM64_PTE_OUTPUT_MASK) | ARM64_PTE_VALID | ARM64_PTE_TABLE;
    return next;
}

static uint64_t arm64_user_as_pte_bits(uint32_t flags)
{
    uint64_t bits = ARM64_PTE_VALID | ARM64_PTE_TABLE | ARM64_PTE_AF | ARM64_PTE_SH_INNER;
    if (flags & ARM64_VM_USER) {
        bits |= (flags & ARM64_VM_WRITABLE) ? ARM64_PTE_AP_RW_ALL : ARM64_PTE_AP_RO_ALL;
        if (!(flags & ARM64_VM_NO_EXECUTE)) bits |= ARM64_PTE_PXN;
    } else {
        /* Without UXN a program could run a page it cannot even read. */
        bits |= ARM64_PTE_UXN;
        if (!(flags & ARM64_VM_WRITABLE)) bits |= ARM64_PTE_AP_RO_EL1;
    }
    if (flags & ARM64_VM_NO_EXECUTE) bits |= ARM64_PTE_PXN | ARM64_PTE_UXN;
    return bits;
}

static int arm64_user_as_map_identity_el1(uint64_t root, uint64_t addr, uint32_t flags)
{
    uint64_t page = addr & ~4095ULL;
    return (int)(uint64_t)rt_arm64_user_as_map_page(
        (RuntimeValue)root,
        (RuntimeValue)page,
        (RuntimeValue)page,
        ENCODE_INT(flags) /* a raw multiple of 8 would be decoded once too often */
    );
}

static int arm64_user_as_kernel_window_prepare(uint64_t root)
{
    uint64_t rodata = (uintptr_t)__arm64_rodata_start;
    uint64_t data = (uintptr_t)__arm64_data_start;
    uint32_t rw_el1_nx = ARM64_VM_WRITABLE | ARM64_VM_NO_EXECUTE;
    uint64_t uart = 0x09000000ULL;
    uint64_t kernel_page = (uint64_t)(uintptr_t)_start & ~4095ULL;
    uint64_t kernel_end = ((uint64_t)(uintptr_t)_sbss + 4095ULL) & ~4095ULL;
    uint64_t stack_top = (uint64_t)(uintptr_t)_stack_top;

    if (((rodata | data) & 4095ULL) || kernel_page >= rodata ||
        rodata > data || data > kernel_end) return 0;
    while (kernel_page < kernel_end) {
        uint32_t flags = kernel_page < rodata ? 0U :
            (kernel_page < data ? ARM64_VM_NO_EXECUTE : rw_el1_nx);
        if (!arm64_user_as_map_identity_el1(root, kernel_page, flags)) return 0;
        kernel_page += 4096ULL;
    }
    if (!arm64_user_as_map_identity_el1(root, uart, rw_el1_nx)) return 0;
    /* The program may be entered from a higher stack pointer than this one. */
    for (uint64_t page = (uint64_t)(uintptr_t)_stack_bottom & ~4095ULL; page < stack_top; page += 4096ULL)
        if (!arm64_user_as_map_identity_el1(root, page, rw_el1_nx)) return 0;
    return 1;
}

static int arm64_user_as_virtual_entry_preflight(uint64_t root, uint64_t entry, uint64_t sp)
{
    uint64_t virtual_entry = arm64_last_elf_virtual_entry ? arm64_last_elf_virtual_entry : entry;
    uint64_t stack_page = sp & ~4095ULL;
    if (!arm64_user_as_kernel_window_prepare(root)) {
        serial_puts("[arm64-user] preflight kernel window failed\r\n");
        return 0;
    }
    if ((uint64_t)rt_arm64_user_as_translate((RuntimeValue)root, (RuntimeValue)virtual_entry) == 0) {
        serial_puts("[arm64-user] preflight entry failed\r\n");
        return 0;
    }
    if ((uint64_t)rt_arm64_user_as_translate((RuntimeValue)root, (RuntimeValue)sp) == 0) {
        uint64_t proof_stack_phys = root + ARM64_UAS_REGION_SIZE - 4096ULL;
        rt_arm64_user_as_map_page(
            (RuntimeValue)root,
            (RuntimeValue)stack_page,
            (RuntimeValue)proof_stack_phys,
            (RuntimeValue)(ARM64_VM_USER | ARM64_VM_WRITABLE | ARM64_VM_NO_EXECUTE)
        );
    }
    if ((uint64_t)rt_arm64_user_as_translate((RuntimeValue)root, (RuntimeValue)sp) == 0) {
        serial_puts("[arm64-user] preflight stack failed\r\n");
        return 0;
    }
    if ((uint64_t)rt_arm64_user_as_translate((RuntimeValue)root, (RuntimeValue)(uintptr_t)_vectors) == 0) {
        serial_puts("[arm64-user] preflight vectors failed\r\n");
        return 0;
    }
    if ((uint64_t)rt_arm64_user_as_translate((RuntimeValue)root, (RuntimeValue)(uintptr_t)_lower_el_aarch64_sync_handler) == 0) {
        serial_puts("[arm64-user] preflight lower-el failed\r\n");
        return 0;
    }
    if ((uint64_t)rt_arm64_user_as_translate((RuntimeValue)root, (RuntimeValue)(uintptr_t)rt_arm64_handle_user_svc) == 0) {
        serial_puts("[arm64-user] preflight svc failed\r\n");
        return 0;
    }
    if ((uint64_t)rt_arm64_user_as_translate((RuntimeValue)root, (RuntimeValue)(uintptr_t)rt_arm64_enter_recorded_user_live) == 0) {
        serial_puts("[arm64-user] preflight handoff failed\r\n");
        return 0;
    }
    if ((uint64_t)rt_arm64_user_as_translate((RuntimeValue)root, (RuntimeValue)(uintptr_t)arm64_enter_user_virtual) == 0) {
        serial_puts("[arm64-user] preflight entry trampoline failed\r\n");
        return 0;
    }
    if ((uint64_t)rt_arm64_user_as_translate((RuntimeValue)root, (RuntimeValue)(uintptr_t)arm64_user_exit_resume) == 0) {
        serial_puts("[arm64-user] preflight exit resume failed\r\n");
        return 0;
    }
    if ((uint64_t)rt_arm64_user_as_translate((RuntimeValue)root, (RuntimeValue)0x09000000ULL) == 0) {
        serial_puts("[arm64-user] preflight uart failed\r\n");
        return 0;
    }
    return 1;
}

RuntimeValue rt_arm64_user_as_create(void)
{
    if (ARM64_USER_PAGE_POOL_BASE > (uintptr_t)__arm64_ram_end) {
        serial_puts("[user-as] the kernel leaves no memory for programs\r\n");
        return 0;
    }
    for (uint32_t i = 0; i < ARM64_UAS_MAX_SPACES; i++) {
        if (arm64_user_as_arenas[i].root != 0ULL) continue;
        uint64_t root = ARM64_UAS_REGION_BASE + ((uint64_t)i * ARM64_UAS_REGION_SIZE);
        Arm64UserAsArena *arena = &arm64_user_as_arenas[i];
        arena->root = root;
        arena->next_table = root + 4096ULL;
        arena->table_end = root + ARM64_UAS_TABLE_BYTES;
        arena->pop_l0 = 0;
        arena->pop_l1 = 0;
        arena->pop_l2 = 0;
        arena->pop_l3 = 0;
        arm64_user_as_count++;
        arm64_zero_page(root);
        return (RuntimeValue)root;
    }
    return 0;
}

uint64_t rt_arm64_user_as_pop_user_frame(uint64_t root)
{
    Arm64UserAsArena *arena = arm64_user_as_find(root);
    if (!arena || arm64_user_as_is_loaded(root)) return 0;
    for (uint32_t l0 = arena->pop_l0; l0 < 512U; l0++) {
        uint64_t e0 = ((volatile uint64_t *)(uintptr_t)root)[l0];
        if ((e0 & (ARM64_PTE_VALID | ARM64_PTE_TABLE)) != (ARM64_PTE_VALID | ARM64_PTE_TABLE)) {
            arena->pop_l1 = 0;
            arena->pop_l2 = 0;
            arena->pop_l3 = 0;
            continue;
        }
        uint64_t l1_table = e0 & ARM64_PTE_OUTPUT_MASK;
        if (!arm64_user_as_table_valid(arena, l1_table)) {
            arena->pop_l1 = 0;
            arena->pop_l2 = 0;
            arena->pop_l3 = 0;
            continue;
        }
        for (uint32_t l1 = arena->pop_l1; l1 < 512U; l1++) {
            uint64_t e1 = ((volatile uint64_t *)(uintptr_t)l1_table)[l1];
            if ((e1 & (ARM64_PTE_VALID | ARM64_PTE_TABLE)) != (ARM64_PTE_VALID | ARM64_PTE_TABLE)) {
                arena->pop_l2 = 0;
                arena->pop_l3 = 0;
                continue;
            }
            uint64_t l2_table = e1 & ARM64_PTE_OUTPUT_MASK;
            if (!arm64_user_as_table_valid(arena, l2_table)) {
                arena->pop_l2 = 0;
                arena->pop_l3 = 0;
                continue;
            }
            for (uint32_t l2 = arena->pop_l2; l2 < 512U; l2++) {
                uint64_t e2 = ((volatile uint64_t *)(uintptr_t)l2_table)[l2];
                if ((e2 & (ARM64_PTE_VALID | ARM64_PTE_TABLE)) != (ARM64_PTE_VALID | ARM64_PTE_TABLE)) {
                    arena->pop_l3 = 0;
                    continue;
                }
                uint64_t l3_table = e2 & ARM64_PTE_OUTPUT_MASK;
                if (!arm64_user_as_table_valid(arena, l3_table)) {
                    arena->pop_l3 = 0;
                    continue;
                }
                volatile uint64_t *l3_entries = (volatile uint64_t *)(uintptr_t)l3_table;
                for (uint32_t l3 = arena->pop_l3; l3 < 512U; l3++) {
                    uint64_t leaf = l3_entries[l3];
                    if ((leaf & (ARM64_PTE_VALID | ARM64_PTE_TABLE | (1ULL << 6))) !=
                        (ARM64_PTE_VALID | ARM64_PTE_TABLE | (1ULL << 6))) {
                        continue;
                    }
                    l3_entries[l3] = 0ULL;
                    if (l3 + 1U < 512U) {
                        arena->pop_l0 = l0;
                        arena->pop_l1 = l1;
                        arena->pop_l2 = l2;
                        arena->pop_l3 = l3 + 1U;
                    } else if (l2 + 1U < 512U) {
                        arena->pop_l0 = l0;
                        arena->pop_l1 = l1;
                        arena->pop_l2 = l2 + 1U;
                        arena->pop_l3 = 0;
                    } else if (l1 + 1U < 512U) {
                        arena->pop_l0 = l0;
                        arena->pop_l1 = l1 + 1U;
                        arena->pop_l2 = 0;
                        arena->pop_l3 = 0;
                    } else {
                        arena->pop_l0 = l0 + 1U;
                        arena->pop_l1 = 0;
                        arena->pop_l2 = 0;
                        arena->pop_l3 = 0;
                    }
                    return leaf & ARM64_PTE_OUTPUT_MASK;
                }
                arena->pop_l3 = 0;
            }
            arena->pop_l2 = 0;
            arena->pop_l3 = 0;
        }
        arena->pop_l1 = 0;
        arena->pop_l2 = 0;
        arena->pop_l3 = 0;
    }
    arena->pop_l0 = 512U;
    arena->pop_l1 = 0;
    arena->pop_l2 = 0;
    arena->pop_l3 = 0;
    return 0;
}

int32_t rt_arm64_user_as_destroy(uint64_t root)
{
    Arm64UserAsArena *arena = arm64_user_as_find(root);
    if (!arena) return 0;
    if (arm64_user_as_is_loaded(root)) {
        serial_puts("[user-as] active address space not destroyed\r\n");
        return 0;
    }
    arm64_close_user_files(root);
    for (;;) {
        uint64_t phys = rt_arm64_user_as_pop_user_frame(root);
        if (!phys) break;
        (void)rt_arm64_user_frame_free(phys);
    }
    for (uint64_t page = arena->root; page < arena->next_table; page += 4096ULL) {
        arm64_zero_page(page);
    }
    for (uint32_t i = 0; i < ARM64_MAX_RECORDED_HANDOFFS; i++) {
        if (arm64_recorded_handoffs[i].valid && arm64_recorded_handoffs[i].root == root) {
            arm64_recorded_handoffs[i].pid = 0;
            arm64_recorded_handoffs[i].entry = 0;
            arm64_recorded_handoffs[i].sp = 0;
            arm64_recorded_handoffs[i].root = 0;
            arm64_recorded_handoffs[i].valid = 0;
        }
    }
    if (arm64_recorded_user_root == root) {
        arm64_recorded_user_root = 0;
        arm64_recorded_user_entry = 0;
        arm64_recorded_user_sp = 0;
    }
    __asm__ volatile("dsb sy\ntlbi vmalle1\ndsb sy\nisb" : : : "memory");
    arena->root = 0;
    arena->next_table = 0;
    arena->table_end = 0;
    arena->pop_l0 = 0;
    arena->pop_l1 = 0;
    arena->pop_l2 = 0;
    arena->pop_l3 = 0;
    if (arm64_user_as_count > 0U) arm64_user_as_count--;
    return 1;
}

RuntimeValue rt_arm64_user_as_map_page(RuntimeValue root_val, RuntimeValue virt_val, RuntimeValue phys_val, RuntimeValue flags_val)
{
    uint64_t root = (uint64_t)root_val;
    uint64_t virt = (uint64_t)virt_val;
    uint64_t phys = (uint64_t)phys_val;
    uint32_t flags = IS_INT(flags_val) ? (uint32_t)DECODE_INT(flags_val) : (uint32_t)flags_val;
    Arm64UserAsArena *arena = arm64_user_as_find(root);
    if (!arena || !root || (virt & 4095ULL) || (phys & 4095ULL)) return 0;

    uint64_t l0 = (virt >> 39) & 0x1FFULL;
    uint64_t l1 = (virt >> 30) & 0x1FFULL;
    uint64_t l2 = (virt >> 21) & 0x1FFULL;
    uint64_t l3 = (virt >> 12) & 0x1FFULL;
    uint64_t l1_table = arm64_user_as_ensure_table(arena, root, l0);
    if (!l1_table) return 0;
    uint64_t l2_table = arm64_user_as_ensure_table(arena, l1_table, l1);
    if (!l2_table) return 0;
    uint64_t l3_table = arm64_user_as_ensure_table(arena, l2_table, l2);
    if (!l3_table) return 0;

    volatile uint64_t *entries = (volatile uint64_t *)(uintptr_t)l3_table;
    entries[l3] = (phys & ARM64_PTE_OUTPUT_MASK) | arm64_user_as_pte_bits(flags);
    arena->pop_l0 = 0;
    arena->pop_l1 = 0;
    arena->pop_l2 = 0;
    arena->pop_l3 = 0;
    return 1;
}

RuntimeValue rt_arm64_user_as_translate(RuntimeValue root_val, RuntimeValue virt_val)
{
    uint64_t root = (uint64_t)root_val;
    uint64_t virt = (uint64_t)virt_val;
    if (!arm64_user_as_find(root)) return 0;
    uint64_t table = root;
    uint64_t idxs[4] = {
        (virt >> 39) & 0x1FFULL,
        (virt >> 30) & 0x1FFULL,
        (virt >> 21) & 0x1FFULL,
        (virt >> 12) & 0x1FFULL
    };
    for (uint32_t level = 0; level < 3U; level++) {
        volatile uint64_t *entries = (volatile uint64_t *)(uintptr_t)table;
        uint64_t entry = entries[idxs[level]];
        if (!(entry & ARM64_PTE_VALID) || !(entry & ARM64_PTE_TABLE)) return 0;
        table = entry & ARM64_PTE_OUTPUT_MASK;
    }
    volatile uint64_t *entries = (volatile uint64_t *)(uintptr_t)table;
    uint64_t entry = entries[idxs[3]];
    if (!(entry & ARM64_PTE_VALID)) return 0;
    return (RuntimeValue)((entry & ARM64_PTE_OUTPUT_MASK) + (virt & 4095ULL));
}

/* Anonymous mmap for the ring-3 payload: bump-allocate zeroed pages from the
 * user page pool and map them RW/NX at the per-launch heap cursor in the
 * recorded user address space. Runs with SCTLR.M cleared (the SVC shim's
 * translation mode), so the page-table writes below are plain physical. */
static int64_t arm64_user_mmap(uint64_t len)
{
    if (!arm64_recorded_user_root || len == 0 || len > (1ULL << 30)) return -38;
    uint64_t bytes = (len + 4095ULL) & ~4095ULL;
    if (bytes == 0) return -38;
    uint64_t va = arm64_user_heap_va;
    if (bytes > ARM64_USER_HEAP_LIMIT - va) return -12; /* ENOMEM */
    for (uint64_t off = 0; off < bytes; off += 4096ULL) {
        uint64_t phys = arm64_user_page_alloc();
        if (!phys) return -12; /* ENOMEM */
        arm64_zero_page(phys);
        if (!(uint64_t)rt_arm64_user_as_map_page(
                (RuntimeValue)arm64_recorded_user_root,
                (RuntimeValue)(va + off), (RuntimeValue)phys,
                (RuntimeValue)(ARM64_VM_USER | ARM64_VM_WRITABLE | ARM64_VM_NO_EXECUTE)))
            return -12;
    }
    arm64_user_heap_va = va + bytes;
    return (int64_t)va;
}

static uint64_t arm64_user_translate_checked(uint64_t root, uint64_t virt,
                                             int require_write)
{
    if (!arm64_user_as_find(root)) return 0;
    /* The walk below ignores the high bits, so refuse what they would alias. */
    if (virt < 4096ULL || virt >= 0x0000800000000000ULL) return 0;
    uint64_t table = root;
    uint64_t idxs[4] = {
        (virt >> 39) & 0x1FFULL, (virt >> 30) & 0x1FFULL,
        (virt >> 21) & 0x1FFULL, (virt >> 12) & 0x1FFULL
    };
    for (uint32_t level = 0; level < 3U; ++level) {
        volatile uint64_t *entries = (volatile uint64_t *)(uintptr_t)table;
        uint64_t entry = entries[idxs[level]];
        if (!(entry & ARM64_PTE_VALID) || !(entry & ARM64_PTE_TABLE)) return 0;
        table = entry & ARM64_PTE_OUTPUT_MASK;
    }
    volatile uint64_t *entries = (volatile uint64_t *)(uintptr_t)table;
    uint64_t leaf = entries[idxs[3]];
    if (!(leaf & ARM64_PTE_VALID) || !(leaf & ARM64_PTE_TABLE)) return 0;
    if ((leaf & (1ULL << 6)) == 0ULL) return 0; /* AP[1:0] must allow EL0. */
    if (require_write && (leaf & (1ULL << 7)) != 0ULL) return 0; /* RO at EL0. */
    return (leaf & ARM64_PTE_OUTPUT_MASK) + (virt & 4095ULL);
}

/* A byte read on behalf of a program. System calls run before TTBR0 is
 * restored, so the address goes through the recorded user tables; a page the
 * program itself may not read (the kernel's are mapped there too) reads as 0. */
uint8_t rt_copy_user_byte(uint64_t address)
{
    if (!arm64_recorded_user_root) return 0;
    uint64_t physical = arm64_user_translate_checked(arm64_recorded_user_root, address, 0);
    if (!physical) return 0;
    return *(const volatile uint8_t *)(uintptr_t)physical;
}

static int arm64_user_range_accessible(uint64_t ptr, uint64_t len,
                                       int require_write)
{
    if (!arm64_recorded_user_root || !ptr || !len || len - 1ULL > UINT64_MAX - ptr)
        return 0;
    uint64_t last = ptr + len - 1ULL;
    uint64_t page = ptr & ~4095ULL;
    uint64_t last_page = last & ~4095ULL;
    for (;;) {
        if (!arm64_user_translate_checked(arm64_recorded_user_root, page,
                                          require_write)) return 0;
        if (page == last_page) return 1;
        if (page > UINT64_MAX - 4096ULL) return 0;
        page += 4096ULL;
    }
}

int64_t rt_arm64_user_range_accessible(uint64_t ptr, uint64_t len, int64_t write)
{
    return arm64_user_range_accessible(ptr, len, write != 0);
}

RuntimeValue rt_arm64_user_copyin(RuntimeValue dst_value, RuntimeValue user_value,
                                  RuntimeValue len_value)
{
    uint8_t *dst = (uint8_t *)(uintptr_t)(uint64_t)dst_value;
    uint64_t user = (uint64_t)user_value;
    uint64_t len = (uint64_t)len_value;
    if (len == 0ULL) return 0;
    /* TEMP DIAG (lane-C1 bring-up): name the EFAULT source (null dst vs
     * inaccessible user range) and bracket the per-byte translate loop. */
    serial_puts("[copyin] dst=");
    serial_put_hex((uint64_t)(uintptr_t)dst);
    serial_puts(" user=");
    serial_put_hex(user);
    serial_puts(" len=");
    serial_put_dec((int64_t)len);
    serial_puts("\r\n");
    if (!dst) { serial_puts("[copyin] fail:null-dst\r\n"); return -14; }
    if (!arm64_user_range_accessible(user, len, 0)) {
        serial_puts("[copyin] fail:range\r\n");
        return -14;
    }
    serial_puts("[copyin] go\r\n");
    for (uint64_t i = 0; i < len; ++i) {
        uint64_t phys = arm64_user_translate_checked(arm64_recorded_user_root,
                                                     user + i, 0);
        if (!phys) return -14;
        /* Freestanding [u8] elements are TAGGED (ENCODE_INT(byte), 8-byte
         * slots — rt_typed_bytes_u8_push / the virtio read path store the
         * same shape). A raw byte store here mis-tags every element and the
         * consumer (_bytes_to_text) builds a garbage path. */
        ((RuntimeValue *)(uintptr_t)dst)[i] =
            ENCODE_INT(*(volatile uint8_t *)(uintptr_t)phys);
    }
    serial_puts("[copyin] done\r\n");
    return (RuntimeValue)len;
}

RuntimeValue rt_arm64_user_copyout(RuntimeValue user_value, RuntimeValue src_value,
                                   RuntimeValue len_value)
{
    uint64_t user = (uint64_t)user_value;
    const uint8_t *src = (const uint8_t *)(uintptr_t)(uint64_t)src_value;
    uint64_t len = (uint64_t)len_value;
    if (len == 0ULL) return 0;
    /* TEMP DIAG (lane-C1 bring-up): name the EFAULT source (null src vs
     * inaccessible user range) and bracket the per-byte translate loop. */
    serial_puts("[copyout] user=");
    serial_put_hex(user);
    serial_puts(" src=");
    serial_put_hex((uint64_t)(uintptr_t)src);
    serial_puts(" len=");
    serial_put_dec((int64_t)len);
    serial_puts("\r\n");
    if (!src) { serial_puts("[copyout] fail:null-src\r\n"); return -14; }
    if (!arm64_user_range_accessible(user, len, 1)) {
        serial_puts("[copyout] fail:range\r\n");
        return -14;
    }
    serial_puts("[copyout] go\r\n");
    for (uint64_t i = 0; i < len; ++i) {
        uint64_t phys = arm64_user_translate_checked(arm64_recorded_user_root,
                                                     user + i, 1);
        if (!phys) return -14;
        /* Source elements are TAGGED (ENCODE_INT(byte)); decode to the raw
         * byte the user buffer expects (mirrors copyin's tagging). */
        *(volatile uint8_t *)(uintptr_t)phys =
            (uint8_t)(DECODE_INT(((const RuntimeValue *)(uintptr_t)src)[i]));
    }
    serial_puts("[copyout] done\r\n");
    return (RuntimeValue)len;
}

/* ==========================================================================
 * EL0 file-syscall handlers (C, clang-bringup lane, R4).
 *
 * The Simple strong shims (spl_handle_file_*) park the guest after a
 * syscall (run-20260926_045921: the CPU parks at the EL0 entry after a
 * strong-shim stat; the Simple->C strong-shim execution is the trigger —
 * the C-only mmap path round-trips fine). These C handlers mirror the
 * proven C-only mmap path instead: raw user-VA access through
 * arm64_user_translate_checked, the existing C FAT32 bridge for reads of
 * image-resident files, and a small RAM-backed file table for
 * guest-created outputs (/HELLO.O, /HELLO2.ELF) — no FAT32 write path is
 * needed because those files only have to survive across the rungs, not
 * across a reboot. fd numbers 0/1/2 stay reserved for stdio (the guest
 * libc routes them to DebugWrite, id 60); file fds start at 3.
 * ==========================================================================*/

#define SVC_MAX_FDS 16
#define SVC_MAX_RAM_FILES 16
#define SVC_RAM_FILE_MAX (2048u * 1024u)
/* Whole-file bounce buffer for FAT32 image reads (the big ELFs bypass this
 * path via the streaming payload-resident loader). Sized for the largest file
 * this lane reads: /CXX.PCH (~11 MiB, rung R6a) — give it 3x headroom. */
#define SVC_FAT_BOUNCE_MAX (32u * 1024u * 1024u)
#define SVC_O_CREAT 64
#define SVC_O_EXCL 128
#define SVC_O_TRUNC 512
#define SVC_O_APPEND 1024
#define SVC_O_ACCMODE 3
#define SVC_O_WRONLY 1
#define SVC_O_RDWR 2

static struct {
    int used;
    int mode;           /* 0 read-only, SVC_O_WRONLY or SVC_O_RDWR */
    int append;
    uint32_t cluster;   /* FAT32 start cluster (0 = RAM-backed) */
    uint32_t size;      /* image files; svc_fd_size answers for both kinds */
    uint32_t offset;
    int ram_index;      /* index into g_svc_ram_files, -1 for FAT32 files */
    uint8_t *bounce;    /* FAT32 files: whole-file bounce buffer (malloc'd) */
    uint64_t owner_root; /* the program that opened it */
} g_svc_fds[SVC_MAX_FDS];

static struct {
    int used;
    char path[64];      /* empty: deleted, but still open */
    uint32_t size;
    uint8_t *ram;
} g_svc_ram_files[SVC_MAX_RAM_FILES];

static uint64_t svc_user_memcpy_to(uint64_t user_va, const uint8_t *src, uint64_t len)
{
    uint64_t done = 0;
    while (done < len) {
        uint64_t va = user_va + done;
        uint64_t phys = arm64_user_translate_checked(arm64_recorded_user_root, va, 1);
        if (!phys) return done;
        uint64_t page_off = va & 4095ULL;
        uint64_t n = 4096ULL - page_off;
        if (n > len - done) n = len - done;
        __builtin_memcpy((void *)(uintptr_t)phys, src + done, (size_t)n);
        done += n;
    }
    return done;
}

static uint64_t svc_user_memcpy_from(uint8_t *dst, uint64_t user_va, uint64_t len)
{
    uint64_t done = 0;
    while (done < len) {
        uint64_t va = user_va + done;
        uint64_t phys = arm64_user_translate_checked(arm64_recorded_user_root, va, 0);
        if (!phys) return done;
        uint64_t page_off = va & 4095ULL;
        uint64_t n = 4096ULL - page_off;
        if (n > len - done) n = len - done;
        __builtin_memcpy(dst + done, (const void *)(uintptr_t)phys, (size_t)n);
        done += n;
    }
    return done;
}

/* Copy a NUL-terminated-ish path out of the guest (bounded). Returns the
 * path length, or -1 when the pointer is inaccessible/too long. */
static int64_t svc_copy_path(uint64_t user_path, uint64_t path_len, char *out, uint64_t cap)
{
    if (!arm64_recorded_user_root || !user_path || path_len == 0 || path_len >= cap)
        return -1;
    if (!arm64_user_range_accessible(user_path, path_len, 0)) return -1;
    if (svc_user_memcpy_from((uint8_t *)out, user_path, path_len) != path_len)
        return -1;
    out[path_len] = '\0';
    return (int64_t)path_len;
}

#define SVC_PATH_OPEN 30
#define SVC_PATH_STAT 34
#define SVC_PATH_UNLINK 39
#define SVC_PATH_RENAME_OLD 44
#define SVC_PATH_RENAME_NEW 4400
/* Ask the permission owner whether the caller may do this to a path. out
 * receives the exact path it approved: use only that, because the caller's own
 * string may be relative. Returns its length or -errno. */
static int64_t svc_authorize_path(uint64_t operation, uint64_t user_path, uint64_t path_len,
                                  uint64_t flags, char *out, uint64_t cap)
{
    if (!spl_shim_file_path_authorize) return -1; /* deny without owner */
    __builtin_memset(out, 0, cap);
    int64_t n = spl_shim_file_path_authorize(operation, user_path, path_len, flags,
                                            (uint64_t)(uintptr_t)out, cap - 1);
    if (n < 0) return n;
    if (n == 0 || (uint64_t)n >= cap || __builtin_strlen(out) != (uint64_t)n) return -1;
    return n;
}

/* The address space the running syscall came from. The recorded handoff root is
 * only the last program prepared, which a nested launch changes. */
static uint64_t svc_caller_root(void)
{
    uint64_t root;
    __asm__ volatile("mrs %0, ttbr0_el1" : "=r"(root));
    return root & ARM64_PTE_OUTPUT_MASK;
}

static int svc_fd_visible(int fd)
{
    return g_svc_fds[fd].used && g_svc_fds[fd].owner_root == svc_caller_root();
}

/* A deleted file has no name. It goes, and its memory with it, when no
 * descriptor has it open any more. */
static void svc_ram_collect(int ri)
{
    if (ri < 0 || g_svc_ram_files[ri].path[0]) return;
    for (int i = 3; i < SVC_MAX_FDS; i++)
        if (g_svc_fds[i].used && g_svc_fds[i].ram_index == ri) return;
    free(g_svc_ram_files[ri].ram);
    __builtin_memset(&g_svc_ram_files[ri], 0, sizeof(g_svc_ram_files[ri]));
}

static void svc_ram_unlink_index(int ri)
{
    g_svc_ram_files[ri].path[0] = '\0';
    svc_ram_collect(ri);
}

/* Every descriptor of a RAM file sees the size the file has now. */
static uint32_t svc_fd_size(int fd)
{
    int ri = g_svc_fds[fd].ram_index;
    return ri >= 0 ? g_svc_ram_files[ri].size : g_svc_fds[fd].size;
}

static void svc_fd_close(int fd)
{
    int ri = g_svc_fds[fd].ram_index;
    if (g_svc_fds[fd].bounce) free(g_svc_fds[fd].bounce);
    __builtin_memset(&g_svc_fds[fd], 0, sizeof(g_svc_fds[fd]));
    svc_ram_collect(ri);
}

/* Close every file a program holds when it exits. */
static void arm64_close_user_files(uint64_t root)
{
    for (int i = 3; i < SVC_MAX_FDS; i++)
        if (g_svc_fds[i].used && g_svc_fds[i].owner_root == root) svc_fd_close(i);
}

static int svc_ram_find(const char *path)
{
    if (!path[0]) return -1; /* a deleted file has no name */
    for (int i = 0; i < SVC_MAX_RAM_FILES; i++)
        if (g_svc_ram_files[i].used && __builtin_strcmp(g_svc_ram_files[i].path, path) == 0)
            return i;
    return -1;
}

/* R5 spawn bridge: the guest lld writes /HELLO2.ELF through the C
 * file-syscall layer into g_svc_ram_files (RAM-backed, never on the FAT32
 * image), so the FAT32-only resident stream cannot resolve it. Look the
 * path up among the RAM-backed files; on a hit, lay the bytes into the raw
 * payload region (same contract as the FAT32 cluster pump) and return the
 * size. 0 means "not a RAM file" — the caller falls through to FAT32. */
RuntimeValue rt_arm_svc_ram_payload_resident(RuntimeValue path_rv)
{
    RuntimeString *s = decode_string(path_rv);
    if (!s || s->len == 0 || s->len >= 64) return (RuntimeValue)0ULL;
    char path[64];
    for (uint32_t i = 0; i < s->len; i++) path[i] = s->data[i];
    path[s->len] = '\0';
    int ri = svc_ram_find(path);
    if (ri < 0) return (RuntimeValue)0ULL;
    uint32_t size = g_svc_ram_files[ri].size;
    if (size == 0 || size > ARM_PAYLOAD_REGION_BYTES) return (RuntimeValue)0ULL;
    g_arm_payload_region_size = size;
    __builtin_memcpy(_arm_payload_region, g_svc_ram_files[ri].ram, size);
    return (RuntimeValue)(uintptr_t)size;
}

static int svc_fd_alloc(void)
{
    for (int i = 3; i < SVC_MAX_FDS; i++)
        if (!g_svc_fds[i].used) return i;
    return -1;
}

static void svc_fat32_ensure_queue(void)
{
    /* The kernel's Simple-side virtio driver already brought the queue up at
     * mount; mark the C bridge ready so it reuses that queue instead of
     * resetting it underneath the Simple driver. */
    if (!g_simpleos_blk_ready) g_simpleos_blk_ready = 1;
    /* TEMP DIAG (lane-C1 bring-up, one-shot): prove the 8.3 lookup works
     * for the actual input file before the guest's first open/stat. */
    {
        static int s_probe_done = 0;
        if (!s_probe_done) {
            s_probe_done = 1;
            uint32_t sz = 0;
            uint32_t cl = _simpleos_resolve_path("/HELLO.C", 8, &sz, 0);
            serial_puts("[resolve-probe] /HELLO.C cluster=");
            serial_put_dec((int64_t)cl);
            serial_puts(" size=");
            serial_put_dec((int64_t)sz);
            serial_puts("\r\n");
        }
    }
}

/* syscall 34: stat(path, len, statbuf). Returns 0 on success, -errno. */
static int64_t arm64_svc_file_stat(uint64_t path_va, uint64_t path_len, uint64_t stat_va, uint64_t a3)
{
    /* fd-mode (a3=1, the guest libc's fstat): answer from the fd table so
     * LLVM's MemoryBuffer learns the real file size. A zeroed SIZE here is
     * fatal upstream: clang trusts st_size=0 and builds an empty buffer
     * WITHOUT a read syscall (R5b: cc1 compiled an empty translation unit
     * from /HELLO.C, the in-guest-linked product lost main/printf, and the
     * gate's R5 was a hollow rc=0). The mode stays NON-regular (0) on
     * purpose: LLVM only mmaps regular files, and the guest kernel's mmap
     * is anonymous-only — it would hand back zeroed pages and lld would
     * read a zeroed /LIBC.A ("unknown file type"). With a non-regular mode
     * LLVM takes getMemoryBufferForStream (read-to-EOF), which is correct
     * for every file size (the pre-fix lld read its inputs exactly this
     * way). stdio fds (0/1/2) keep the fully-zeroed stat the guest-libc
     * stub used to return (R3-proven); unknown fds get -EBADF. */
    if (a3 == 1) {
        if (path_va >= SVC_MAX_FDS) return -9; /* EBADF */
        int fd = (int)path_va;
        uint8_t st[96];
        __builtin_memset(st, 0, sizeof(st));
        if (fd >= 3) {
            if (!svc_fd_visible(fd)) return -9; /* EBADF */
            uint32_t size = svc_fd_size(fd);
            st[48] = (uint8_t)(size & 0xFF);
            st[49] = (uint8_t)((size >> 8) & 0xFF);
            st[50] = (uint8_t)((size >> 16) & 0xFF);
            st[51] = (uint8_t)((size >> 24) & 0xFF);
            /* Unique inode per open file (R7): LLVM's FileManager keys file
             * identity by (st_dev, st_ino); all-zero inodes aliased every
             * file to the first-opened entry's cached content. FAT files
             * use their first cluster; guest-created RAM files a synthetic
             * base plus their RAM slot. */
            uint32_t ino = g_svc_fds[fd].cluster != 0U
                ? g_svc_fds[fd].cluster
                : 0x40000000U + (uint32_t)(g_svc_fds[fd].ram_index >= 0
                                           ? g_svc_fds[fd].ram_index : 0);
            st[8] = (uint8_t)(ino & 0xFF);
            st[9] = (uint8_t)((ino >> 8) & 0xFF);
            st[10] = (uint8_t)((ino >> 16) & 0xFF);
            st[11] = (uint8_t)((ino >> 24) & 0xFF);
            /* S_IFIFO, not mode 0 (R6): clang's FileManager builds its
             * FileEntry from open+fstat, and getBufferForFile only falls back
             * to the size-probing stream read when the entry is a named pipe
             * (isNamedPipe -> FileSize=-1 -> getOpenFileImpl's type check ->
             * getMemoryBufferForStream). With mode 0 the entry was neither
             * regular nor pipe, clang passed the real size straight to
             * getBuffer, getOpenFileImpl skipped the type check, and
             * shouldUseMmap mmap'd the fd — the anonymous-only guest mmap
             * handed back zeroed pages and cc1 compiled 1.87 MB of NULs
             * (run-20260926_174206, 323k "null character ignored"). fifo_file
             * is still non-regular for LLVM's mmap check, so lld's reads are
             * unchanged. */
            st[16] = 0x00; st[17] = 0x10;           /* mode = 0x1000 (S_IFIFO) */
        }
        if (!arm64_user_range_accessible(stat_va, sizeof(st), 1)) return -14;
        return svc_user_memcpy_to(stat_va, st, sizeof(st)) == sizeof(st) ? 0 : -14;
    }
    char path[128];
    int64_t allowed = svc_authorize_path(SVC_PATH_STAT, path_va, path_len, 0, path, sizeof(path));
    /* A refusal must read as "no such file": it hides the file, and LLVM takes
     * any other error for a file that exists but is broken. */
    if (allowed < 0) return allowed == -1 ? -2 : allowed;
    path_len = (uint64_t)allowed;
    /* The root directory always exists. LLVM's FileManager stats the PARENT
     * of an input file before the file itself (getDirectoryFromFile), so
     * stat("/") must succeed or the file is rejected pre-open with the
     * parent's error (run-20260926_070853: stat("/") -> -ENOSYS ->
     * "error reading '/HELLO.C': Function not implemented", rc=1). Answer
     * a real S_IFDIR stat; every other absent path keeps the tolerated
     * -ENOSYS below. */
    {
        int is_root = 1;
        for (int64_t i = 0; i < (int64_t)path_len; i++)
            if (path[i] != '/') { is_root = 0; break; }
        if (is_root) {
            serial_puts("[stat] path=/ root-dir\r\n");
            uint8_t st[96];
            __builtin_memset(st, 0, sizeof(st));
            st[16] = 0xED; st[17] = 0x41;   /* mode = 0x41ED (S_IFDIR|0755) */
            st[24] = 2;                     /* nlink = 2 (directory) */
            if (!arm64_user_range_accessible(stat_va, sizeof(st), 1)) return -14;
            return svc_user_memcpy_to(stat_va, st, sizeof(st)) == sizeof(st) ? 0 : -14;
        }
    }
    uint32_t size = 0;
    int is_dir = 0;
    uint32_t ino = 0;
    int ri = svc_ram_find(path);
    if (ri >= 0) {
        size = g_svc_ram_files[ri].size;
        ino = 0x40000000U + (uint32_t)ri;   /* unique per guest-created file */
    } else {
        svc_fat32_ensure_queue();
        uint32_t cluster = _simpleos_resolve_path(path, (int64_t)path_len, &size,
                                                 &is_dir);
        ino = cluster;
        /* TEMP DIAG (lane-C1 bring-up): log the resolve outcome per path. */
        serial_puts("[stat] path=");
        serial_puts(path);
        serial_puts(" cluster=");
        serial_put_dec((int64_t)cluster);
        serial_puts(" size=");
        serial_put_dec((int64_t)size);
        serial_puts("\r\n");
        if (cluster < 2U) return -2; /* ENOENT — the truthful errno for an
            absent path. (The early lane used -ENOSYS because the errno
            lowering was broken then, run-20260926_045921/055241; fixed
            since. clang's FileManager / __has_include NEED ENOENT here:
            -ENOSYS reads as "exists but broken", which both kept -I dirs
            that failed to stat AND made __has_include(<missing>) TRUE —
            R7 boot-4/5 evidence.) */
    }
    /* struct stat: mode u32 @16 (S_IFREG|0644 = 0x81A4 LE), nlink u64 @24,
     * size i64 @48, ino u64 @8. The inode MUST be unique per file: LLVM's
     * FileManager keys file identity by (st_dev, st_ino) (R7: every file
     * used to answer ino 0, so <string> aliased /WSTL.CPP's cached entry
     * and the lexer re-entered /WSTL.CPP:28 until "include nested too
     * deeply"). The FAT first cluster is unique per staged file/dir. */
    uint8_t st[96];
    __builtin_memset(st, 0, sizeof(st));
    st[8] = (uint8_t)(ino & 0xFF);
    st[9] = (uint8_t)((ino >> 8) & 0xFF);
    st[10] = (uint8_t)((ino >> 16) & 0xFF);
    st[11] = (uint8_t)((ino >> 24) & 0xFF);
    if (is_dir) {
        st[16] = 0xED; st[17] = 0x41;           /* mode = 0x41ED (S_IFDIR|0755) */
        st[24] = 2;                             /* nlink = 2 (directory) */
    } else {
        st[16] = 0xA4; st[17] = 0x81;           /* mode = 0x81A4 (S_IFREG|0644) */
        st[24] = 1;                             /* nlink = 1 */
    }
    st[48] = (uint8_t)(size & 0xFF);
    st[49] = (uint8_t)((size >> 8) & 0xFF);
    st[50] = (uint8_t)((size >> 16) & 0xFF);
    st[51] = (uint8_t)((size >> 24) & 0xFF);
    if (!arm64_user_range_accessible(stat_va, sizeof(st), 1)) return -14;
    return svc_user_memcpy_to(stat_va, st, sizeof(st)) == sizeof(st) ? 0 : -14;
}

static int svc_write_mode(uint64_t flags)
{
    int mode = (int)(flags & SVC_O_ACCMODE);
    return mode == SVC_O_ACCMODE ? 0 : mode;
}

/* syscall 30: open(path, len, flags). Returns fd >= 3, or -errno. */
static int64_t arm64_svc_file_open(uint64_t path_va, uint64_t path_len, uint64_t flags)
{
    char path[128];
    int64_t allowed = svc_authorize_path(SVC_PATH_OPEN, path_va, path_len, flags, path, sizeof(path));
    if (allowed < 0) return allowed;
    path_len = (uint64_t)allowed;
    /* TEMP DIAG (lane-C1 bring-up): log every open + its resolve outcome. */
    serial_puts("[open] path=");
    serial_puts(path);
    serial_puts(" flags=");
    serial_put_dec((int64_t)flags);
    serial_puts("\r\n");
    int fd = svc_fd_alloc();
    if (fd < 0) return -24; /* EMFILE */
    int mode = (int)(flags & SVC_O_ACCMODE);
    if (mode == SVC_O_ACCMODE || ((flags & SVC_O_TRUNC) && !mode)) return -22;
    /* RAM file first (a guest-created output read back), then the image's
     * FAT32. A new file is always a RAM file. */
    int ri = svc_ram_find(path);
    if (ri >= 0 && (flags & SVC_O_CREAT) && (flags & SVC_O_EXCL)) return -17; /* EEXIST */
    if (ri < 0 && (flags & SVC_O_CREAT)) {
        if (path_len >= sizeof(g_svc_ram_files[0].path)) return -36; /* never a cut-off name */
        for (int i = 0; i < SVC_MAX_RAM_FILES; i++)
            if (!g_svc_ram_files[i].used) { ri = i; break; }
        if (ri < 0) return -28; /* ENOSPC */
        uint8_t *ram = (uint8_t *)malloc(SVC_RAM_FILE_MAX);
        if (!ram) return -12;
        __builtin_memset(&g_svc_ram_files[ri], 0, sizeof(g_svc_ram_files[ri]));
        g_svc_ram_files[ri].ram = ram;
        g_svc_ram_files[ri].size = 0;
        __builtin_memcpy(g_svc_ram_files[ri].path, path, path_len + 1);
        g_svc_ram_files[ri].used = 1;
    }
    if (ri >= 0) {
        if (flags & SVC_O_TRUNC) {
            /* Zeros, so that a descriptor further on leaves no old bytes in a gap. */
            __builtin_memset(g_svc_ram_files[ri].ram, 0, g_svc_ram_files[ri].size);
            g_svc_ram_files[ri].size = 0;
            for (int i = 0; i < SVC_MAX_FDS; i++)
                if (g_svc_fds[i].used && g_svc_fds[i].ram_index == ri) g_svc_fds[i].size = 0;
        }
        g_svc_fds[fd].used = 1;
        g_svc_fds[fd].owner_root = svc_caller_root();
        g_svc_fds[fd].mode = mode;
        g_svc_fds[fd].append = (flags & SVC_O_APPEND) != 0;
        g_svc_fds[fd].cluster = 0;
        g_svc_fds[fd].offset = 0;
        g_svc_fds[fd].ram_index = ri;
        g_svc_fds[fd].bounce = 0;
        g_svc_fds[fd].size = g_svc_ram_files[ri].size;
        return fd;
    }
    svc_fat32_ensure_queue();
    uint32_t size = 0;
    uint32_t cluster = _simpleos_resolve_path(path, (int64_t)path_len, &size, 0);
    serial_puts("[open] resolve cluster=");
    serial_put_dec((int64_t)cluster);
    serial_puts(" size=");
    serial_put_dec((int64_t)size);
    serial_puts("\r\n");
    if (cluster < 2U) return -2; /* ENOENT — see the stat handler: the
        truthful errno for an absent path; clang's __has_include probe
        requires it (-ENOSYS reads as "exists", R7 boot-4/5). */
    if (mode != 0 || (flags & SVC_O_TRUNC) != 0) return -30; /* EROFS — image files are read-only here */
    g_svc_fds[fd].used = 1;
    g_svc_fds[fd].owner_root = svc_caller_root();
    g_svc_fds[fd].mode = 0;
    g_svc_fds[fd].append = 0;
    g_svc_fds[fd].cluster = cluster;
    g_svc_fds[fd].size = size;
    g_svc_fds[fd].offset = 0;
    g_svc_fds[fd].ram_index = ri; /* -1 for a file of the image */
    g_svc_fds[fd].bounce = 0;
    return fd;
}

/* syscall 31: read(fd, buf, count). Returns bytes read (0 at EOF), -errno. */
static int64_t arm64_svc_file_read(uint64_t fd_v, uint64_t buf_va, uint64_t count)
{
    if (fd_v >= SVC_MAX_FDS) return -9; /* before it is cut to an int */
    int fd = (int)fd_v;
    if (fd < 3 || fd >= SVC_MAX_FDS || !svc_fd_visible(fd)) return -9;
    if (g_svc_fds[fd].mode == SVC_O_WRONLY) return -9; /* EBADF */
    if (count == 0) return 0;
    if (!arm64_user_range_accessible(buf_va, count, 1)) return -14;
    uint32_t size = svc_fd_size(fd);
    if (g_svc_fds[fd].offset >= size) return 0;
    uint32_t n = size - g_svc_fds[fd].offset;
    if (n > count) n = (uint32_t)count;
    if (g_svc_fds[fd].ram_index >= 0) {
        uint8_t *ram = g_svc_ram_files[g_svc_fds[fd].ram_index].ram;
        uint64_t w = svc_user_memcpy_to(buf_va, ram + g_svc_fds[fd].offset, n);
        g_svc_fds[fd].offset += (uint32_t)w;
        return (int64_t)w;
    }
    /* FAT32 file: lazily load the whole file into a bounce buffer, then
     * serve offset reads from it. */
    if (!g_svc_fds[fd].bounce) {
        if (g_svc_fds[fd].size == 0 || g_svc_fds[fd].size > SVC_FAT_BOUNCE_MAX)
            return -27; /* EFBIG — not a file this lane reads */
        g_svc_fds[fd].bounce = (uint8_t *)malloc(size);
        if (!g_svc_fds[fd].bounce) return -12;
        uint32_t got = _simpleos_read_chain(g_svc_fds[fd].cluster,
                                            g_svc_fds[fd].size,
                                            g_svc_fds[fd].bounce,
                                            g_svc_fds[fd].size);
        if (got != g_svc_fds[fd].size) {
            free(g_svc_fds[fd].bounce);   /* the next read tries again */
            g_svc_fds[fd].bounce = 0;
            return -5;
        }
    }
    uint64_t w = svc_user_memcpy_to(buf_va, g_svc_fds[fd].bounce + g_svc_fds[fd].offset, n);
    g_svc_fds[fd].offset += (uint32_t)w;
    return (int64_t)w;
}

/* syscall 32: write(fd, buf, count). RAM-backed files only. Returns n, -errno. */
static int64_t arm64_svc_file_write(uint64_t fd_v, uint64_t buf_va, uint64_t count)
{
    if (fd_v >= SVC_MAX_FDS) return -9; /* before it is cut to an int */
    int fd = (int)fd_v;
    if (fd < 3 || !svc_fd_visible(fd)) return -9;
    int ri = g_svc_fds[fd].ram_index;
    if (ri >= 0 && !g_svc_fds[fd].mode) return -9; /* opened read-only */
    if (count == 0) return 0;
    if (ri < 0) return -30; /* EROFS — image files are read-only here */
    if (!g_svc_fds[fd].mode) return -9; /* EBADF: opened for reading */
    if (!arm64_user_range_accessible(buf_va, count, 0)) return -14;
    uint32_t old = g_svc_ram_files[ri].size;
    uint32_t offset = g_svc_fds[fd].append ? old : g_svc_fds[fd].offset;
    if (offset > SVC_RAM_FILE_MAX || count > SVC_RAM_FILE_MAX - offset) return -27; /* EFBIG */
    uint64_t r = svc_user_memcpy_from(g_svc_ram_files[ri].ram + offset, buf_va, count);
    if (r == 0) return -14;
    if (offset > old) __builtin_memset(g_svc_ram_files[ri].ram + old, 0, offset - old);
    g_svc_fds[fd].offset = offset + (uint32_t)r;
    if (g_svc_fds[fd].offset > old) g_svc_ram_files[ri].size = g_svc_fds[fd].offset;
    g_svc_fds[fd].size = g_svc_ram_files[ri].size;
    return (int64_t)r;
}

/* syscall 33: close(fd). Returns 0, -errno. */
static int64_t arm64_svc_file_close(uint64_t fd_v)
{
    if (fd_v >= SVC_MAX_FDS) return -9; /* before it is cut to an int */
    int fd = (int)fd_v;
    if (fd < 3 || !svc_fd_visible(fd)) return -9;
    svc_fd_close(fd);
    return 0;
}

/* syscall 78: fsync(fd). A descriptor of this table hides the kernel descriptor
 * with the same number. Nothing of a read-only image file waits to be written; a
 * file in memory cannot be made durable, which the shared ramfs says as well. The
 * owner of the mounted disk answers for its own descriptors. */
static int64_t arm64_svc_file_sync(uint64_t fd)
{
    if (fd > INT32_MAX) return -9; /* before it is cut to an i32 */
    if (fd < SVC_MAX_FDS && g_svc_fds[fd].used) {
        if (!svc_fd_visible((int)fd)) return -9;
        return g_svc_fds[fd].ram_index >= 0 ? -95 : 0; /* EOPNOTSUPP */
    }
    return arm64_dispatch_file_shim(78, spl_handle_file_sync, fd, 0, 0, 0, 0);
}

/* syscall 39: unlink(path, len). RAM-backed guest files only — image files
 * stay read-only. Returns 0, -errno. */
static int64_t arm64_svc_file_unlink(uint64_t path_va, uint64_t path_len)
{
    char path[128];
    int64_t allowed = svc_authorize_path(SVC_PATH_UNLINK, path_va, path_len, 0, path, sizeof(path));
    if (allowed < 0) return allowed;
    int ri = svc_ram_find(path);
    if (ri < 0) return -2; /* ENOENT — not a guest-created RAM file */
    svc_ram_unlink_index(ri);
    return 0;
}

/* syscall 43: ftruncate(fd, size). RAM-backed files only. Returns 0, -errno. */
static int64_t arm64_svc_file_ftruncate(uint64_t fd_v, uint64_t size_v)
{
    if (fd_v >= SVC_MAX_FDS) return -9; /* before it is cut to an int */
    int fd = (int)fd_v;
    if (fd < 3 || !svc_fd_visible(fd)) return -9;
    int ri = g_svc_fds[fd].ram_index;
    if (ri < 0) return -30; /* EROFS — image files are read-only here */
    if (!g_svc_fds[fd].mode) return -9; /* EBADF: opened for reading */
    if (size_v > SVC_RAM_FILE_MAX) return -27; /* EFBIG */
    uint32_t old = g_svc_ram_files[ri].size;
    if (size_v > old) __builtin_memset(g_svc_ram_files[ri].ram + old, 0, (size_t)(size_v - old));
    g_svc_ram_files[ri].size = (uint32_t)size_v;
    return 0;
}

/* syscall 44: rename(old, old_len, new, new_len). RAM-backed guest files
 * only — image files stay read-only. rename() overwrites the destination.
 * Returns 0, -errno. */
static int64_t arm64_svc_file_rename(uint64_t old_va, uint64_t old_len,
                                     uint64_t new_va, uint64_t new_len)
{
    char oldp[128], newp[128];
    int64_t allowed = svc_authorize_path(SVC_PATH_RENAME_OLD, old_va, old_len, 0, oldp, sizeof(oldp));
    if (allowed < 0) return allowed;
    allowed = svc_authorize_path(SVC_PATH_RENAME_NEW, new_va, new_len, 0, newp, sizeof(newp));
    if (allowed < 0) return allowed;
    if ((uint64_t)allowed >= sizeof(g_svc_ram_files[0].path)) return -36;
    int ri = svc_ram_find(oldp);
    if (ri < 0) return -2; /* ENOENT — not a guest-created RAM file */
    int ex = svc_ram_find(newp);
    if (ex >= 0 && ex != ri) svc_ram_unlink_index(ex); /* overwrite dest */
    __builtin_strncpy(g_svc_ram_files[ri].path, newp, sizeof(g_svc_ram_files[ri].path) - 1);
    g_svc_ram_files[ri].path[sizeof(g_svc_ram_files[ri].path) - 1] = '\0';
    return 0;
}

/* syscall 50: clock_gettime(clk_id, tp) — the libc passes a guest
 * int64_t buf[2] = {seconds, nanoseconds}. Served from the ARM generic
 * timer (CNTVCT_EL0/CNTFRQ_EL0, confirmed readable in this boot path —
 * rt_time_now_unix_micros); no RTC is wired, so this is monotonic
 * uptime-since-boot for every clock id, the honest best available. Split
 * quotient/remainder scaling avoids u64 overflow. Returns 0, -errno. */
static int64_t arm64_svc_clock_gettime(uint64_t clk_id, uint64_t tp_va)
{
    (void)clk_id;
    uint64_t cntvct = 0;
    uint64_t cntfrq = 0;
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(cntvct));
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(cntfrq));
    uint64_t sec = 0;
    uint64_t nsec = 0;
    if (cntfrq != 0) {
        sec = cntvct / cntfrq;
        nsec = ((cntvct % cntfrq) * 1000000000ULL) / cntfrq;
    }
    uint8_t ts[16];
    __builtin_memset(ts, 0, sizeof(ts));
    for (int i = 0; i < 8; i++) ts[i] = (uint8_t)(sec >> (8 * i));
    for (int i = 0; i < 8; i++) ts[8 + i] = (uint8_t)(nsec >> (8 * i));
    if (!arm64_user_range_accessible(tp_va, sizeof(ts), 1)) return -14;
    return svc_user_memcpy_to(tp_va, ts, sizeof(ts)) == sizeof(ts) ? 0 : -14;
}

/* syscall 46: lseek(fd, offset, whence). File fds (>=3) get a real seek;
 * stdio fds (0/1/2) keep the tolerated -ENOSYS (the guest driver's stderr
 * probe spins on a successful stderr lseek — run-20260926_032421). */
static int64_t arm64_svc_file_lseek(uint64_t fd_v, uint64_t offset_v, uint64_t whence)
{
    if (fd_v >= SVC_MAX_FDS) return -9; /* before it is cut to an int */
    int fd = (int)fd_v;
    if (fd < 3) return -38; /* ENOSYS — stdio: tolerated (see above) */
    if (!svc_fd_visible(fd)) return -9;
    if (whence > 2) return -22;
    int64_t offset = (int64_t)offset_v;
    int64_t base = whence == 0 ? 0 : whence == 1 ? g_svc_fds[fd].offset : svc_fd_size(fd);
    if (offset < -base) return -22;
    if (offset > (int64_t)UINT32_MAX - base) return -75; /* EOVERFLOW */
    g_svc_fds[fd].offset = (uint32_t)(base + offset);
    return base + offset;
}

/* syscall 69: fcntl(fd, cmd, arg). Minimal descriptor-ops subset for the
 * guest toolchain (F_GETFL/F_GETFD/F_SETFD/F_SETFL + the SimpleOS OFD
 * token). Unwired was -ENOSYS, which the guest's MemoryBuffer/close paths
 * surface as "error reading '<file>': Function not implemented". */
static int64_t arm64_svc_file_fcntl(uint64_t fd_v, uint64_t cmd_v, uint64_t arg)
{
    if (fd_v >= SVC_MAX_FDS) return -9; /* before it is cut to an int */
    int fd = (int)fd_v;
    if (fd < 3 || !svc_fd_visible(fd)) return -9;
    if (cmd_v > INT32_MAX) return -22;
    int cmd = (int)cmd_v;
    if (fd < 3 || fd >= SVC_MAX_FDS || !svc_fd_visible(fd)) return -9;
    if (cmd == 3) return g_svc_fds[fd].mode | (g_svc_fds[fd].append ? SVC_O_APPEND : 0); /* F_GETFL */
    if (cmd == 1) return 0;   /* F_GETFD */
    if (cmd == 2) return 0;   /* F_SETFD */
    if (cmd == 4) {           /* F_SETFL */
        if (g_svc_fds[fd].ram_index >= 0) g_svc_fds[fd].append = (arg & SVC_O_APPEND) != 0;
        return 0;
    }
    if (cmd == 1397686273) return (int64_t)fd; /* F_SIMPLEOS_GET_OFD: token = fd */
    return -22;               /* EINVAL — unsupported cmd */
}

/* Lane-C1 bring-up diagnostic: dump the kernel stack window below the
 * exception frame at a fatal fault. frame_sp is the exception-frame base
 * (the 272-byte frame the sync handler pushed); the C call chain that led
 * to the fault sits BELOW it (each frame's saved x30 = a kernel text
 * return address, resolvable with aarch64-linux-gnu-addr2line against
 * build/os/simpleos_arm64_clang_bringup.elf). Diagnostic only. */
void arm64_fault_stack_dump(uint64_t frame_sp)
{
    serial_puts("[fault-dump] frame_sp=");
    serial_put_hex((int64_t)frame_sp);
    serial_puts("\r\n");
    /* The exception frame's own slots: x30 (LR at the fault — distinguishes
     * `ret` to a corrupted LR from `blr` to a bad function pointer) and the
     * SPSR (faulting EL). frame_sp is the 272-byte sync frame base; x30 sits
     * at +240. */
    volatile uint64_t *f = (volatile uint64_t *)(uintptr_t)frame_sp;
    serial_puts("[fault-dump] frame x30=");
    serial_put_hex((int64_t)f[30]);
    serial_puts(" x0=");
    serial_put_hex((int64_t)f[0]);
    serial_puts(" x1=");
    serial_put_hex((int64_t)f[1]);
    serial_puts("\r\n");
    uint64_t spsr = 0;
    __asm__ volatile("mrs %0, spsr_el1" : "=r"(spsr));
    serial_puts("[fault-dump] spsr=");
    serial_put_hex((int64_t)spsr);
    serial_puts("\r\n");
    volatile uint64_t *w = (volatile uint64_t *)(uintptr_t)frame_sp;
    /* Bound the walk to the frame's own page: the kernel stack's used region
     * is one page, and reading past its floor hits the unmapped guard page,
     * which re-faults and cascades (run-20260926_082016/_083650 looped the
     * fault handler instead of reporting the original fault). */
    uint64_t room = (frame_sp & 0xfffULL) / 8ULL;
    int max_i = (int)(room > 36 ? 36 : room);
    for (int i = 1; i <= max_i; i++) {
        serial_puts("[fault-dump] sp-");
        serial_put_dec((int64_t)(i * 8));
        serial_puts(" = ");
        serial_put_hex((int64_t)w[-i]);
        serial_puts("\r\n");
    }
}

RuntimeValue rt_arm64_user_as_ttbr0_probe(RuntimeValue root_val)
{
    uint64_t root = (uint64_t)root_val;
    if (!arm64_user_as_find(root)) return 0;

    uint64_t sctlr = 0;
    __asm__ volatile("mrs %0, sctlr_el1" : "=r"(sctlr));
    if (sctlr & 1ULL) return 2;

    uint64_t old_ttbr0 = 0;
    uint64_t new_ttbr0 = 0;
    __asm__ volatile("mrs %0, ttbr0_el1" : "=r"(old_ttbr0));
    __asm__ volatile("msr ttbr0_el1, %0\nisb" : : "r"(root) : "memory");
    __asm__ volatile("mrs %0, ttbr0_el1" : "=r"(new_ttbr0));
    __asm__ volatile("msr ttbr0_el1, %0\nisb" : : "r"(old_ttbr0) : "memory");

    if ((new_ttbr0 & ARM64_PTE_OUTPUT_MASK) == (root & ARM64_PTE_OUTPUT_MASK)) return 1;
    return 0;
}

RuntimeValue rt_arm64_enter_user_first_probe(RuntimeValue entry_val, RuntimeValue sp_val, RuntimeValue spsr_val, RuntimeValue root_val)
{
    uint64_t entry = (uint64_t)entry_val;
    uint64_t sp = (uint64_t)sp_val;
    uint64_t spsr = (uint64_t)spsr_val;
    uint64_t root = (uint64_t)root_val;
    if (!arm64_user_as_find(root)) return 0;
    if (entry == 0 || sp == 0) return 0;
    if ((sp & 15ULL) != 0) return 0;
    if ((spsr & 0xFULL) != 0) return 0;
    uint64_t translated = (uint64_t)rt_arm64_user_as_translate((RuntimeValue)root, (RuntimeValue)entry);
    if (translated != 0) return 1;
    if (entry == arm64_last_elf_direct_entry && arm64_last_elf_virtual_entry != 0) {
        translated = (uint64_t)rt_arm64_user_as_translate((RuntimeValue)root, (RuntimeValue)arm64_last_elf_virtual_entry);
        if (translated == arm64_last_elf_direct_entry) return 1;
    }
    return 0;
}

static Arm64RecordedHandoffSlot *arm64_find_handoff_slot(uint64_t pid, int create)
{
    Arm64RecordedHandoffSlot *free_slot = NULL;
    for (uint32_t i = 0; i < ARM64_MAX_RECORDED_HANDOFFS; i++) {
        if (arm64_recorded_handoffs[i].valid && arm64_recorded_handoffs[i].pid == pid) {
            return &arm64_recorded_handoffs[i];
        }
        if (!arm64_recorded_handoffs[i].valid && !free_slot) {
            free_slot = &arm64_recorded_handoffs[i];
        }
    }
    if (create && free_slot) {
        free_slot->pid = pid;
        free_slot->valid = 1;
        return free_slot;
    }
    return NULL;
}

RuntimeValue rt_arm64_record_user_handoff_for_pid(RuntimeValue pid_val, RuntimeValue entry_val, RuntimeValue sp_val, RuntimeValue root_val)
{
    uint64_t pid = (uint64_t)pid_val;
    uint64_t entry = (uint64_t)entry_val;
    if (entry == arm64_last_elf_direct_entry && arm64_last_elf_virtual_entry != 0) {
        entry = arm64_last_elf_virtual_entry;
    }
    uint64_t sp = (uint64_t)sp_val;
    uint64_t root = (uint64_t)root_val;
    Arm64RecordedHandoffSlot *slot = arm64_find_handoff_slot(pid, 1);
    if (!slot) return (RuntimeValue)-12;
    slot->entry = entry;
    slot->sp = sp;
    slot->root = root;
    arm64_recorded_user_entry = entry;
    arm64_recorded_user_sp = sp;
    arm64_recorded_user_root = root;
    return 1;
}

RuntimeValue rt_arm64_record_user_handoff(RuntimeValue entry_val, RuntimeValue sp_val, RuntimeValue root_val)
{
    (void)rt_arm64_record_user_handoff_for_pid((RuntimeValue)0ULL, entry_val, sp_val, root_val);
    return NIL_VALUE;
}

static void arm64_handoff_preflight_receipt(uint32_t stage)
{
    uint64_t root = arm64_recorded_user_root;
    uint64_t entry = arm64_recorded_user_entry;
    uint64_t sp = arm64_recorded_user_sp;
    uint64_t arena = arm64_user_as_find(root) ? 1ULL : 0ULL;
    uint64_t entry_phys = (arena && entry) ? (uint64_t)rt_arm64_user_as_translate(
        (RuntimeValue)root, (RuntimeValue)entry) : 0ULL;
    uint64_t stack_phys = (arena && sp) ? (uint64_t)rt_arm64_user_as_translate(
        (RuntimeValue)root, (RuntimeValue)sp) : 0ULL;
    serial_puts("[ARM64_HANDOFF_PREFLIGHT] stage=");
    serial_put_dec((int64_t)stage);
    serial_puts(" entry=");
    serial_put_dec((int64_t)entry);
    serial_puts(" sp=");
    serial_put_dec((int64_t)sp);
    serial_puts(" root=");
    serial_put_dec((int64_t)root);
    serial_puts(" arena=");
    serial_put_dec((int64_t)arena);
    serial_puts(" entry_phys=");
    serial_put_dec((int64_t)entry_phys);
    serial_puts(" stack_phys=");
    serial_put_dec((int64_t)stack_phys);
    serial_puts("\r\n");
}

RuntimeValue rt_arm64_probe_recorded_user_handoff(void)
{
    if (!arm64_recorded_user_entry || !arm64_recorded_user_sp || !arm64_recorded_user_root) {
        arm64_handoff_preflight_receipt(1U);
        return 0;
    }
    RuntimeValue handoff_ok = rt_arm64_enter_user_first_probe(
        (RuntimeValue)arm64_recorded_user_entry,
        (RuntimeValue)arm64_recorded_user_sp,
        (RuntimeValue)0,
        (RuntimeValue)arm64_recorded_user_root
    );
    if ((uint64_t)handoff_ok != 1ULL) {
        arm64_handoff_preflight_receipt(2U);
        return 0;
    }
    if (!arm64_user_as_virtual_entry_preflight(
            arm64_recorded_user_root,
            arm64_recorded_user_entry,
            arm64_recorded_user_sp)) {
        serial_puts("[arm64-user] virtual entry preflight failed\r\n");
        arm64_handoff_preflight_receipt(3U);
        return 0;
    }
    serial_puts("[arm64-user] virtual entry preflight ok\r\n");
    return 1;
}

RuntimeValue rt_arm64_probe_recorded_user_handoff_for_pid(RuntimeValue pid_val)
{
    Arm64RecordedHandoffSlot *slot = arm64_find_handoff_slot((uint64_t)pid_val, 0);
    if (!slot) return 0;
    arm64_recorded_user_entry = slot->entry;
    arm64_recorded_user_sp = slot->sp;
    arm64_recorded_user_root = slot->root;
    return rt_arm64_probe_recorded_user_handoff();
}

uint64_t rt_arm64_handle_user_svc(uint64_t id, uint64_t a0, uint64_t a1,
                                  uint64_t a2, uint64_t a3, uint64_t a4,
                                  uint64_t elr, uint64_t esr)
{
    (void)elr;
    (void)esr;
    if (id == 0) {
        arm64_close_user_files(svc_caller_root());
        serial_puts("[arm-fs-exec] user-svc-exit:ok code=");
        serial_put_dec((int64_t)a0);
        serial_puts("\r\n");
        return a0;
    }
    /* A program asks the table of rights (kernel/ipc/syscall_admit.spl) before
     * anything answers it. An image without spl_syscall_admit refuses every
     * call except exit. */
    if (!spl_syscall_admit) {
        serial_puts("[syscall] refused, this image has no spl_syscall_admit: call ");
        serial_put_dec((int64_t)id);
        serial_puts("\r\n");
        return (uint64_t)-1;
    }
    {
        int64_t refused = spl_syscall_admit(id, a0, a1, a2, a3, a4);
        if (refused != 0) return (uint64_t)refused;
    }
    /* TEMP DIAG (lane-C1 bring-up): trace non-exit/non-DebugWrite user
     * syscalls (id, a0..a2, result) to pinpoint ENOSYS return paths.
     * [svc-in] prints at handler ENTRY so a missing [svc] ret line
     * discriminates "kernel spins inside the handler" from "guest never
     * issued the syscall". */
    if (id != 0 && id != 60) {
        serial_puts("[svc-in] id=");
        serial_put_dec((int64_t)id);
        serial_puts(" elr=");
        serial_put_hex(elr);
        serial_puts("\r\n");
        uint64_t ret = (uint64_t)userlib__syscall_raw__syscall(id, a0, a1, a2, a3, a4);
        serial_puts("[svc] id=");
        serial_put_dec((int64_t)id);
        serial_puts(" a0=");
        serial_put_hex(a0);
        serial_puts(" a1=");
        serial_put_hex(a1);
        serial_puts(" a2=");
        serial_put_hex(a2);
        serial_puts(" ret=");
        serial_put_hex(ret);
        serial_puts("\r\n");
        return ret;
    }
    return (uint64_t)userlib__syscall_raw__syscall(id, a0, a1, a2, a3, a4);
}

RuntimeValue rt_arm64_enter_recorded_user_live(void)
{
    if ((uint64_t)rt_arm64_probe_recorded_user_handoff() != 1) return (RuntimeValue)-14;
    serial_puts("[arm64-user] live virtual eret enter\r\n");
    uint64_t entry = arm64_recorded_user_entry;
    uint64_t sp = arm64_recorded_user_sp;
    uint64_t root = arm64_recorded_user_root;
    if (!arm64_user_as_find(root) || !entry || !sp) {
        serial_puts("[arm64-user] live virtual invalid handoff\r\n");
        arm64_handoff_preflight_receipt(4U);
        return (RuntimeValue)-22;
    }
    if (!arm64_user_as_virtual_entry_preflight(root, entry, sp)) {
        serial_puts("[arm64-user] live virtual preflight failed\r\n");
        arm64_handoff_preflight_receipt(5U);
        return (RuntimeValue)-14;
    }
    return (RuntimeValue)arm64_enter_user_virtual(
        root, entry, sp, ARM64_MAIR_VALUE, ARM64_TCR_VALUE);
}

RuntimeValue rt_arm64_enter_recorded_user_live_for_pid(RuntimeValue pid_val)
{
    Arm64RecordedHandoffSlot *slot = arm64_find_handoff_slot((uint64_t)pid_val, 0);
    if (!slot) return (RuntimeValue)-22;
    arm64_recorded_user_entry = slot->entry;
    arm64_recorded_user_sp = slot->sp;
    arm64_recorded_user_root = slot->root;
    return rt_arm64_enter_recorded_user_live();
}

/* --- payload ring-3 launcher (lane-C1 clang bring-up, Wall 10) -------------
 * Lane-local UNCHECKED prepare, the arm64 mirror of the proven x86 OVMF
 * lane's _admit_raw_elf64/_map_pt_loads pair (route B in the lane doc): the
 * 115 MiB payload bytes are already resident in the raw .bss region (Wall 9),
 * so this validates the ELF straight out of that region, copies each PT_LOAD
 * page into freshly allocated physical frames (per-page permission union, BSS
 * zero-fill), maps an 8 MiB user stack carrying the SysV argc/argv/envp/auxv
 * frame, and erets into EL0 via arm64_enter_user_virtual (crt0.S), which keeps
 * the kernel state on its stack so the payload's exit(0) SVC returns here with its exit
 * code. This deliberately bypasses the fail-closed authenticated spawn seam
 * (fs_exec_prepare_spawn -> -13) for the bring-up lane only; production
 * execution must go through fs_exec_adopt_authenticated_v1. */
static uint16_t arm64_payload_u16(const uint8_t *p, uint64_t off)
{
    return (uint16_t)(p[off] | ((uint16_t)p[off + 1ULL] << 8));
}
static uint32_t arm64_payload_u32(const uint8_t *p, uint64_t off)
{
    return (uint32_t)p[off] | ((uint32_t)p[off + 1ULL] << 8) |
        ((uint32_t)p[off + 2ULL] << 16) | ((uint32_t)p[off + 3ULL] << 24);
}
static uint64_t arm64_payload_u64(const uint8_t *p, uint64_t off)
{
    return (uint64_t)arm64_payload_u32(p, off) |
        ((uint64_t)arm64_payload_u32(p, off + 4ULL) << 32);
}

#define ARM64_PAYLOAD_STACK_TOP   0x80000000ULL
#define ARM64_PAYLOAD_STACK_PAGES 2048ULL /* 8 MiB */
#define ARM64_PAYLOAD_USER_LIMIT  0x0000800000000000ULL

static uint64_t arm64_payload_frame_write(uint8_t *top_phys_page,
        RuntimeValue argv_arr, uint64_t *out_sp)
{
    /* SysV process entry frame on the top stack page: argc, argv[], NULL,
     * envp NULL, auxv (AT_PAGESZ, AT_NULL), then the strings. argv_arr is a
     * tagged RuntimeArray of RuntimeStrings (the Simple [text]). */
    uint64_t argc = (uint64_t)rt_arm_array_len_u32(argv_arr);
    if (argc == 0 || argc > 64) return 0;
    uint64_t str_bytes = 0;
    for (uint64_t i = 0; i < argc; i++) {
        RuntimeString *s = decode_string(rt_array_get_text(argv_arr, (RuntimeValue)i));
        if (!s) return 0;
        str_bytes = str_bytes + s->len + 1ULL;
    }
    uint64_t ptr_block = 8ULL * (1ULL + argc + 1ULL + 1ULL + 4ULL);
    uint64_t total = ptr_block + str_bytes;
    if (total > 4096ULL) return 0;
    uint64_t sp = (4096ULL - total) & ~15ULL;
    uint64_t str_off = sp + ptr_block;
    volatile uint64_t *q = (volatile uint64_t *)(uintptr_t)top_phys_page;
    uint64_t va_base = ARM64_PAYLOAD_STACK_TOP - 4096ULL;
    q[sp / 8ULL] = argc;
    for (uint64_t i = 0; i < argc; i++) {
        RuntimeString *s = decode_string(rt_array_get_text(argv_arr, (RuntimeValue)i));
        q[sp / 8ULL + 1ULL + i] = va_base + str_off; /* the guest derefs VAs */
        __builtin_memcpy(top_phys_page + str_off, s->data, s->len);
        top_phys_page[str_off + s->len] = '\0';
        str_off = str_off + s->len + 1ULL;
    }
    q[sp / 8ULL + 1ULL + argc] = 0; /* argv NULL */
    q[sp / 8ULL + 1ULL + argc + 1ULL] = 0; /* envp NULL */
    q[sp / 8ULL + 1ULL + argc + 2ULL] = 6; /* AT_PAGESZ */
    q[sp / 8ULL + 1ULL + argc + 3ULL] = 4096;
    q[sp / 8ULL + 1ULL + argc + 4ULL] = 0; /* AT_NULL */
    q[sp / 8ULL + 1ULL + argc + 5ULL] = 0;
    *out_sp = (ARM64_PAYLOAD_STACK_TOP - 4096ULL) + sp;
    return 1;
}

RuntimeValue rt_arm_payload_elf64_ring3_enter(RuntimeValue size_val, RuntimeValue argv_arr)
{
    uint64_t file_len = (uint64_t)size_val;
    const uint8_t *file = (const uint8_t *)(uintptr_t)_arm_payload_region;
    serial_puts("[payload] ring3 enter: validate\r\n");
    if (file_len < 64ULL || file_len > (uint64_t)ARM_PAYLOAD_REGION_BYTES) return -2;
    if (arm64_payload_u32(file, 0) != 0x464C457FU || file[4] != 2U || file[5] != 1U)
        return -2;
    if (arm64_payload_u16(file, 16) != 2U || arm64_payload_u16(file, 18) != 183U)
        return -2;
    if (arm64_payload_u16(file, 52) != 64U || arm64_payload_u16(file, 54) != 56U)
        return -2;
    uint64_t phoff = arm64_payload_u64(file, 32);
    uint64_t phnum = arm64_payload_u16(file, 56);
    if (phnum == 0 || phnum > 128ULL) return -2;
    if (phoff < 64ULL || phoff > file_len || phnum > (file_len - phoff) / 56ULL)
        return -2;
    uint64_t entry = arm64_payload_u64(file, 24);
    uint64_t lo = UINT64_MAX;
    uint64_t hi = 0;
    uint32_t loads = 0;
    int entry_ok = 0;
    for (uint64_t i = 0; i < phnum; i++) {
        uint64_t ph = phoff + i * 56ULL;
        if (arm64_payload_u32(file, ph) != 1U) continue;
        loads++;
        uint32_t flags = arm64_payload_u32(file, ph + 4ULL);
        uint64_t foff = arm64_payload_u64(file, ph + 8ULL);
        uint64_t va = arm64_payload_u64(file, ph + 16ULL);
        uint64_t fsz = arm64_payload_u64(file, ph + 32ULL);
        uint64_t msz = arm64_payload_u64(file, ph + 40ULL);
        if ((flags & 0xFFFFFFF8U) != 0 || (flags & 3U) == 3U) return -2; /* no W+X */
        if (fsz > msz || foff > file_len || fsz > file_len - foff) return -2;
        if (msz == 0) continue;
        if (va < 4096ULL || va >= ARM64_PAYLOAD_USER_LIMIT || msz > ARM64_PAYLOAD_USER_LIMIT - va)
            return -2;
        uint64_t end = va + msz;
        if (end > UINT64_MAX - 4095ULL) return -2;
        if (va < lo) lo = va;
        if (end > hi) hi = end;
        if ((flags & 1U) != 0 && entry >= va && entry - va < fsz) entry_ok = 1;
    }
    if (loads == 0 || !entry_ok || hi <= lo) return -2;
    uint64_t lo_page = lo & ~4095ULL;
    uint64_t hi_page = (hi + 4095ULL) & ~4095ULL;
    serial_puts("[payload] elf ok: map ");
    serial_put_dec((int64_t)((hi_page - lo_page) / 4096ULL));
    serial_puts(" pages, entry=");
    serial_put_hex(entry);
    serial_puts("\r\n");

    uint64_t root = (uint64_t)rt_arm64_user_as_create();
    if (!root) return -3;
    arm64_user_page_pool_off = 0;
    arm64_user_heap_va = ARM64_USER_HEAP_BASE;

    /* DIAGNOSTIC (one-boot, not a fix): the guest binary's __libc_init_array
     * dereferences 0xb1c8 (adrp x8,0xb000 baked into the instruction — a
     * link-time reference outside every PT_LOAD, i.e. a toolchain link
     * defect). Map the low 16 pages (0..0xffff) zeroed RW so the read
     * returns 0 and the cbz skips it, letting the payload reach its
     * (defective) main and proving the full EL0 round-trip: enter -> run ->
     * SVC exit -> resume -> rung rc. */
    for (uint64_t zpage = 0; zpage < 16ULL; zpage++) {
        uint64_t zp = arm64_user_page_alloc();
        if (!zp) break;
        arm64_zero_page(zp);
        rt_arm64_user_as_map_page((RuntimeValue)root, (RuntimeValue)(zpage * 4096ULL),
            (RuntimeValue)zp,
            (RuntimeValue)(ARM64_VM_USER | ARM64_VM_WRITABLE | ARM64_VM_NO_EXECUTE));
    }
    serial_puts("[payload] DIAG low 16 pages mapped (toolchain 0xb1c8 deref)\r\n");

    for (uint64_t va = lo_page; va < hi_page; va += 4096ULL) {
        uint64_t phys = arm64_user_page_alloc();
        if (!phys) {
            serial_puts("[payload] FAIL pool exhausted\r\n");
            (void)rt_arm64_user_as_destroy(root);
            return -4;
        }
        arm64_zero_page(phys);
        uint32_t vm_flags = ARM64_VM_USER | ARM64_VM_NO_EXECUTE;
        for (uint64_t j = 0; j < phnum; j++) {
            uint64_t ph = phoff + j * 56ULL;
            if (arm64_payload_u32(file, ph) != 1U) continue;
            uint64_t sva = arm64_payload_u64(file, ph + 16ULL);
            uint64_t send = sva + arm64_payload_u64(file, ph + 40ULL);
            if (sva < va + 4096ULL && send > va) {
                if (arm64_payload_u32(file, ph + 4ULL) & 2U)
                    vm_flags |= ARM64_VM_WRITABLE;
                if (arm64_payload_u32(file, ph + 4ULL) & 1U)
                    vm_flags &= ~ARM64_VM_NO_EXECUTE;
            }
        }
        if (!(uint64_t)rt_arm64_user_as_map_page((RuntimeValue)root, (RuntimeValue)va,
                (RuntimeValue)phys, (RuntimeValue)vm_flags)) {
            serial_puts("[payload] FAIL map\r\n");
            (void)rt_arm64_user_as_destroy(root);
            return -4;
        }
        for (uint64_t k = 0; k < phnum; k++) {
            uint64_t ph = phoff + k * 56ULL;
            if (arm64_payload_u32(file, ph) != 1U) continue;
            uint64_t sva = arm64_payload_u64(file, ph + 16ULL);
            uint64_t foff = arm64_payload_u64(file, ph + 8ULL);
            uint64_t fsz = arm64_payload_u64(file, ph + 32ULL);
            uint64_t cstart = va > sva ? va : sva;
            uint64_t cend = va + 4096ULL < sva + fsz ? va + 4096ULL : sva + fsz;
            if (cstart < cend) {
                __builtin_memcpy((void *)(uintptr_t)(phys + (cstart - va)),
                    file + foff + (cstart - sva), (size_t)(cend - cstart));
            }
        }
    }
    /* The image copies occupy the pool's first (hi_page-lo_page) bytes — the
     * pool was reset to 0 and the image loop is its first allocation, so the
     * staged physical range is exactly [POOL_BASE, POOL_BASE + span). */
    arm64_sync_icache_range(ARM64_USER_PAGE_POOL_BASE, hi_page - lo_page);

    /* 8 MiB user stack, RW/NX, with the SysV frame on the top page. */
    uint64_t top_phys = 0;
    for (uint64_t i = 0; i < ARM64_PAYLOAD_STACK_PAGES; i++) {
        uint64_t sva = ARM64_PAYLOAD_STACK_TOP - ((i + 1ULL) * 4096ULL);
        uint64_t sph = arm64_user_page_alloc();
        if (!sph) {
            serial_puts("[payload] FAIL stack pool\r\n");
            (void)rt_arm64_user_as_destroy(root);
            return -4;
        }
        arm64_zero_page(sph);
        if (!(uint64_t)rt_arm64_user_as_map_page((RuntimeValue)root, (RuntimeValue)sva,
                (RuntimeValue)sph,
                (RuntimeValue)(ARM64_VM_USER | ARM64_VM_WRITABLE | ARM64_VM_NO_EXECUTE))) {
            serial_puts("[payload] FAIL stack map\r\n");
            (void)rt_arm64_user_as_destroy(root);
            return -4;
        }
        if (i == 0) top_phys = sph;
    }
    uint64_t user_sp = 0;
    if (!arm64_payload_frame_write((uint8_t *)(uintptr_t)top_phys, argv_arr, &user_sp)) {
        serial_puts("[payload] FAIL argv frame\r\n");
        (void)rt_arm64_user_as_destroy(root);
        return -4;
    }
    serial_puts("[payload] stack mapped, sp=");
    serial_put_hex(user_sp);
    serial_puts("\r\n");

    rt_arm64_record_user_handoff((RuntimeValue)entry, (RuntimeValue)user_sp, (RuntimeValue)root);
    if ((uint64_t)rt_arm64_probe_recorded_user_handoff() != 1ULL) {
        serial_puts("[payload] FAIL handoff preflight\r\n");
        (void)rt_arm64_user_as_destroy(root);
        return -5;
    }
    serial_puts("[payload] eret to EL0\r\n");
    uint64_t code = arm64_enter_user_virtual(root, entry, user_sp,
        ARM64_MAIR_VALUE, ARM64_TCR_VALUE);
    (void)rt_arm64_user_as_destroy(root);
    serial_puts("[payload] payload exited code=");
    serial_put_dec((int64_t)code);
    serial_puts("\r\n");
    return (RuntimeValue)code;
}

/* --- genuine EL0 execution: stage REAL aarch64 code and eret into it ---
 * The disk hello_world.smf is a marker-ELF whose entry points at its own header
 * (no svc), so it can only be load-proofed, not run. This maps actual EL0
 * instructions (mov x8,#0; svc #0) into a fresh user address space and eret's
 * to EL0. The svc traps via vbar_el1 (crt0.S, EC=0x15) into
 * rt_arm64_handle_user_svc(id=0), which prints [arm-fs-exec] user-svc-exit:ok +
 * TEST PASSED and exits — proving real EL0 usercode execution + a syscall
 * round-trip. Returns 0 only if AS setup / preflight fails (no eret taken). */
RuntimeValue rt_arm64_exec_probe_live_real(void)
{
    uint64_t root = (uint64_t)rt_arm64_user_as_create();
    if (!root) { serial_puts("[arm64-exec] as-create failed\r\n"); return 0; }

    /* first free physical page just past this AS's page-table arena */
    uint64_t code_phys = root + ARM64_UAS_TABLE_BYTES;
    arm64_zero_page(code_phys);
    volatile uint32_t *code = (volatile uint32_t *)(uintptr_t)code_phys;
    code[0] = 0xD2800008U;  /* mov x8, #0   (syscall id 0 = exit) */
    code[1] = 0xD4000001U;  /* svc #0 */
    arm64_sync_icache_range(code_phys, 8ULL);

    uint64_t entry_va = 0x1000ULL;
    if (!(uint64_t)rt_arm64_user_as_map_page((RuntimeValue)root, (RuntimeValue)entry_va,
            (RuntimeValue)code_phys, (RuntimeValue)ARM64_VM_USER)) {
        serial_puts("[arm64-exec] map code failed\r\n");
        return 0;
    }

    uint64_t stack_phys = code_phys + 4096ULL;
    arm64_zero_page(stack_phys);
    uint64_t stack_va = 0x10000ULL;
    if (!(uint64_t)rt_arm64_user_as_map_page((RuntimeValue)root, (RuntimeValue)stack_va,
            (RuntimeValue)stack_phys,
            (RuntimeValue)(ARM64_VM_USER | ARM64_VM_WRITABLE | ARM64_VM_NO_EXECUTE))) {
        serial_puts("[arm64-exec] map stack failed\r\n");
        return 0;
    }
    uint64_t sp = stack_va + 4096ULL - 16ULL;

    /* keep preflight's virtual_entry and the record-handoff remap consistent
     * with this fresh payload (overriding any prior marker-ELF spawn globals) */
    arm64_last_elf_virtual_entry = entry_va;
    arm64_last_elf_direct_entry = code_phys;

    serial_puts("[arm64-exec] real svc payload staged; entering EL0\r\n");
    rt_arm64_record_user_handoff((RuntimeValue)entry_va, (RuntimeValue)sp, (RuntimeValue)root);
    return rt_arm64_enter_recorded_user_live();
}

RuntimeValue rt_arm_elf64_pt_load_count(RuntimeValue bytes)
{
    if (!arm64_elf64_header_ok(bytes)) return 0;
    uint64_t phoff = arm64_elf_u64(bytes, 32);
    uint64_t phnum = arm64_elf_u16(bytes, 56);
    uint32_t count = 0;
    for (uint64_t idx = 0; idx < phnum; idx++) {
        if (arm64_elf_u32(bytes, phoff + idx * 56ULL) == 1U) count++;
    }
    return (RuntimeValue)count;
}

RuntimeValue rt_arm_elf64_entry(RuntimeValue bytes)
{
    if (!arm64_elf64_header_ok(bytes)) return 0;
    return (RuntimeValue)arm64_elf_u64(bytes, 24);
}

RuntimeValue rt_arm_elf64_pt_load_offset(RuntimeValue bytes, RuntimeValue idx_val)
{
    uint32_t idx = IS_INT(idx_val) ? (uint32_t)DECODE_INT(idx_val) : (uint32_t)idx_val;
    uint64_t ph = arm64_elf64_load_phoff(bytes, idx);
    return ph == UINT64_MAX ? 0 : (RuntimeValue)arm64_elf_u64(bytes, ph + 8ULL);
}

RuntimeValue rt_arm_elf64_pt_load_vaddr(RuntimeValue bytes, RuntimeValue idx_val)
{
    uint32_t idx = IS_INT(idx_val) ? (uint32_t)DECODE_INT(idx_val) : (uint32_t)idx_val;
    uint64_t ph = arm64_elf64_load_phoff(bytes, idx);
    return ph == UINT64_MAX ? 0 : (RuntimeValue)arm64_elf_u64(bytes, ph + 16ULL);
}

RuntimeValue rt_arm_elf64_pt_load_filesz(RuntimeValue bytes, RuntimeValue idx_val)
{
    uint32_t idx = IS_INT(idx_val) ? (uint32_t)DECODE_INT(idx_val) : (uint32_t)idx_val;
    uint64_t ph = arm64_elf64_load_phoff(bytes, idx);
    return ph == UINT64_MAX ? 0 : (RuntimeValue)arm64_elf_u64(bytes, ph + 32ULL);
}

RuntimeValue rt_arm_elf64_pt_load_memsz(RuntimeValue bytes, RuntimeValue idx_val)
{
    uint32_t idx = IS_INT(idx_val) ? (uint32_t)DECODE_INT(idx_val) : (uint32_t)idx_val;
    uint64_t ph = arm64_elf64_load_phoff(bytes, idx);
    return ph == UINT64_MAX ? 0 : (RuntimeValue)arm64_elf_u64(bytes, ph + 40ULL);
}

RuntimeValue rt_arm_elf64_pt_load_flags(RuntimeValue bytes, RuntimeValue idx_val)
{
    uint32_t idx = IS_INT(idx_val) ? (uint32_t)DECODE_INT(idx_val) : (uint32_t)idx_val;
    uint64_t ph = arm64_elf64_load_phoff(bytes, idx);
    return ph == UINT64_MAX ? 0 : (RuntimeValue)arm64_elf_u32(bytes, ph + 4ULL);
}

RuntimeValue rt_arm_elf64_pt_load_align(RuntimeValue bytes, RuntimeValue idx_val)
{
    uint32_t idx = IS_INT(idx_val) ? (uint32_t)DECODE_INT(idx_val) : (uint32_t)idx_val;
    uint64_t ph = arm64_elf64_load_phoff(bytes, idx);
    return ph == UINT64_MAX ? 0 : (RuntimeValue)arm64_elf_u64(bytes, ph + 48ULL);
}

RuntimeValue rt_arm_stage_elf64_load_image(RuntimeValue dst_phys_val, RuntimeValue bytes_val)
{
    uint64_t dst_phys = (uint64_t)dst_phys_val;
    bytes_val = arm64_exec_image_or(bytes_val);
    if (!dst_phys || !arm64_elf64_header_ok(bytes_val)) return 0;

    uint64_t count = (uint64_t)rt_arm_elf64_pt_load_count(bytes_val);
    if (count == 0) return 0;

    uint64_t len = arm64_elf_len(bytes_val);
    uint64_t min_vaddr = UINT64_MAX, max_end = 0;
    for (uint32_t idx = 0; idx < count; idx++) {
        uint64_t ph = arm64_elf64_load_phoff(bytes_val, idx);
        if (ph == UINT64_MAX) return 0;
        /* Every segment is checked before the first byte is copied. */
        uint64_t file_off = arm64_elf_u64(bytes_val, ph + 8ULL);
        uint64_t filesz = arm64_elf_u64(bytes_val, ph + 32ULL);
        uint64_t memsz = arm64_elf_u64(bytes_val, ph + 40ULL);
        if (filesz > memsz) return 0;
        if (filesz > len || file_off > len - filesz) return 0;
        uint64_t vaddr = arm64_elf_u64(bytes_val, ph + 16ULL);
        if (memsz == 0) continue;
        if (memsz > UINT64_MAX - vaddr) return 0;
        if (vaddr < min_vaddr) min_vaddr = vaddr;
        if (vaddr + memsz > max_end) max_end = vaddr + memsz;
    }
    if (max_end == 0) return 0;
    min_vaddr &= ~4095ULL;
    if (max_end - min_vaddr > ARM64_UAS_IMAGE_BYTES) {
        serial_puts("[arm64-user] program refused: it needs ");
        serial_put_dec((int64_t)(max_end - min_vaddr));
        serial_puts(" bytes of memory, the limit is ");
        serial_put_dec((int64_t)ARM64_UAS_IMAGE_BYTES);
        serial_puts("\r\n");
        return 0;
    }
    /* The program gets whole pages: no old bytes between or behind its segments. */
    __builtin_memset((void *)(uintptr_t)dst_phys, 0, (max_end - min_vaddr + 4095ULL) & ~4095ULL);

    for (uint32_t idx = 0; idx < count; idx++) {
        uint64_t ph = arm64_elf64_load_phoff(bytes_val, idx);
        if (ph == UINT64_MAX) return 0;
        uint64_t file_off = arm64_elf_u64(bytes_val, ph + 8ULL);
        uint64_t vaddr = arm64_elf_u64(bytes_val, ph + 16ULL);
        uint64_t filesz = arm64_elf_u64(bytes_val, ph + 32ULL);
        uint64_t memsz = arm64_elf_u64(bytes_val, ph + 40ULL);
        if (memsz == 0) continue;
        volatile uint8_t *dst = (volatile uint8_t *)(uintptr_t)(dst_phys + (vaddr - min_vaddr));
        for (uint64_t i = 0; i < filesz; i++) {
            dst[i] = (uint8_t)arm64_array_byte_at_raw_index(bytes_val, file_off + i);
        }
    }
    arm64_sync_icache_range(dst_phys, (max_end - min_vaddr + 4095ULL) & ~4095ULL);
    return (RuntimeValue)count;
}

static void arm64_image_map_receipt(uint32_t stage, uint64_t root, uint64_t va,
        uint64_t phys, uint32_t flags, int64_t map_result)
{
    serial_puts("[ARM64_IMAGE_MAP] stage=");
    serial_put_dec((int64_t)stage);
    serial_puts(" root=");
    serial_put_dec((int64_t)root);
    serial_puts(" va=");
    serial_put_dec((int64_t)va);
    serial_puts(" phys=");
    serial_put_dec((int64_t)phys);
    serial_puts(" flags=");
    serial_put_dec((int64_t)flags);
    serial_puts(" map=");
    serial_put_dec(map_result);
    serial_puts("\r\n");
}

RuntimeValue rt_arm64_user_as_map_elf64(RuntimeValue root_val, RuntimeValue dst_phys_val, RuntimeValue bytes_val)
{
    uint64_t root = (uint64_t)root_val;
    uint64_t dst_phys = (uint64_t)dst_phys_val;
    bytes_val = arm64_exec_image_or(bytes_val);
    arm64_image_map_receipt(1U, root, 0, dst_phys, 0, 0);
    if (!root || !dst_phys || !arm64_elf64_header_ok(bytes_val)) {
        arm64_image_map_receipt(2U, root, 0, dst_phys, 0, 0);
        return 0;
    }

    uint64_t count = (uint64_t)rt_arm_elf64_pt_load_count(bytes_val);
    if (count == 0) return 0;

    uint64_t min_vaddr = UINT64_MAX;
    for (uint32_t idx = 0; idx < count; idx++) {
        uint64_t ph = arm64_elf64_load_phoff(bytes_val, idx);
        if (ph == UINT64_MAX) return 0;
        uint64_t vaddr = arm64_elf_u64(bytes_val, ph + 16ULL);
        if (arm64_elf_u64(bytes_val, ph + 40ULL) != 0 && vaddr < min_vaddr) min_vaddr = vaddr;
    }
    min_vaddr &= ~4095ULL;

    uint32_t mapped = 0;
    for (uint32_t idx = 0; idx < count; idx++) {
        uint64_t ph = arm64_elf64_load_phoff(bytes_val, idx);
        if (ph == UINT64_MAX) {
            arm64_image_map_receipt(6U, root, 0, 0, 0, 0);
            return 0;
        }
        uint64_t vaddr = arm64_elf_u64(bytes_val, ph + 16ULL);
        uint64_t memsz = arm64_elf_u64(bytes_val, ph + 40ULL);
        if (memsz == 0) continue;
        uint32_t pf = arm64_elf_u32(bytes_val, ph + 4ULL);
        uint64_t va = vaddr & ~4095ULL;
        uint64_t end = (vaddr + memsz + 4095ULL) & ~4095ULL;
        uint32_t vm_flags = ARM64_VM_USER;
        if (pf & 2U) vm_flags |= ARM64_VM_WRITABLE;
        if ((pf & 1U) == 0) vm_flags |= ARM64_VM_NO_EXECUTE;
        arm64_image_map_receipt(7U, root, va, dst_phys + (va - min_vaddr),
            vm_flags, (int64_t)idx);
        while (va < end) {
            uint64_t phys = dst_phys + (va - min_vaddr);
            int64_t map_result = (int64_t)rt_arm64_user_as_map_page(root, va, phys,
                (RuntimeValue)vm_flags);
            if (!map_result) {
                arm64_image_map_receipt(8U, root, va, phys, vm_flags, map_result);
                return 0;
            }
            mapped++;
            va += 4096ULL;
        }
    }
    arm64_image_map_receipt(9U, root, min_vaddr, dst_phys, 0, (int64_t)mapped);
    return (RuntimeValue)mapped;
}

RuntimeValue rt_arm_elf64_direct_entry(RuntimeValue dst_phys_val, RuntimeValue bytes_val, RuntimeValue entry_val)
{
    uint64_t dst_phys = (uint64_t)dst_phys_val;
    uint64_t entry = (uint64_t)entry_val;
    bytes_val = arm64_exec_image_or(bytes_val);
    if (!dst_phys || !arm64_elf64_header_ok(bytes_val)) return 0;

    uint64_t count = (uint64_t)rt_arm_elf64_pt_load_count(bytes_val);
    if (count == 0) return 0;

    uint64_t min_vaddr = UINT64_MAX;
    for (uint32_t idx = 0; idx < count; idx++) {
        uint64_t ph = arm64_elf64_load_phoff(bytes_val, idx);
        if (ph == UINT64_MAX) return 0;
        uint64_t vaddr = arm64_elf_u64(bytes_val, ph + 16ULL);
        if (arm64_elf_u64(bytes_val, ph + 40ULL) != 0 && vaddr < min_vaddr) min_vaddr = vaddr;
    }
    min_vaddr &= ~4095ULL;
    if (entry < min_vaddr) return 0;
    uint64_t direct = dst_phys + (entry - min_vaddr);
    arm64_last_elf_virtual_entry = entry;
    arm64_last_elf_direct_entry = direct;
    return (RuntimeValue)direct;
}

RuntimeValue rt_arm_elf64_direct_entry_bytes_ok(RuntimeValue dst_phys_val, RuntimeValue bytes_val, RuntimeValue entry_val)
{
    uint64_t dst_phys = (uint64_t)dst_phys_val;
    uint64_t entry = (uint64_t)entry_val;
    bytes_val = arm64_exec_image_or(bytes_val);
    if (!dst_phys || !arm64_elf64_header_ok(bytes_val)) return 0;

    uint64_t count = (uint64_t)rt_arm_elf64_pt_load_count(bytes_val);
    if (count == 0) return 0;

    uint64_t min_vaddr = UINT64_MAX;
    uint64_t entry_ph = UINT64_MAX;
    for (uint32_t idx = 0; idx < count; idx++) {
        uint64_t ph = arm64_elf64_load_phoff(bytes_val, idx);
        if (ph == UINT64_MAX) return 0;
        uint64_t vaddr = arm64_elf_u64(bytes_val, ph + 16ULL);
        uint64_t filesz = arm64_elf_u64(bytes_val, ph + 32ULL);
        uint64_t memsz = arm64_elf_u64(bytes_val, ph + 40ULL);
        if (filesz > memsz) return 0;
        if (arm64_elf_u64(bytes_val, ph + 40ULL) != 0 && vaddr < min_vaddr) min_vaddr = vaddr;
        if (entry >= vaddr && entry < vaddr + filesz) entry_ph = ph;
    }
    if (entry_ph == UINT64_MAX) return 0;

    min_vaddr &= ~4095ULL;
    if (entry < min_vaddr) return 0;

    uint64_t file_off = arm64_elf_u64(bytes_val, entry_ph + 8ULL);
    uint64_t vaddr = arm64_elf_u64(bytes_val, entry_ph + 16ULL);
    uint64_t filesz = arm64_elf_u64(bytes_val, entry_ph + 32ULL);
    uint64_t entry_delta = entry - vaddr;
    uint64_t src_off = file_off + entry_delta;
    if (entry_delta >= filesz || src_off >= arm64_elf_len(bytes_val)) return 0;

    uint64_t probe_len = filesz - entry_delta;
    if (probe_len > 16ULL) probe_len = 16ULL;
    if (src_off + probe_len > arm64_elf_len(bytes_val)) return 0;

    volatile uint8_t *dst = (volatile uint8_t *)(uintptr_t)(dst_phys + (entry - min_vaddr));
    for (uint64_t i = 0; i < probe_len; i++) {
        uint8_t expected = (uint8_t)arm64_array_byte_at_raw_index(bytes_val, src_off + i);
        if (dst[i] != expected) return 0;
    }
    return 1;
}

typedef struct {
    uint64_t x[31];
    uint64_t sp;
    uint64_t elr_el1;
    uint64_t spsr_el1;
    uint64_t fpu_state;
} Arm64SavedContext;

RuntimeValue rt_arm64_context_save(RuntimeValue ctx_ptr_val)
{
    Arm64SavedContext *ctx = (Arm64SavedContext *)(uintptr_t)(uint64_t)ctx_ptr_val;
    if (!ctx) return NIL_VALUE;
    for (uint32_t i = 0; i < 31; i++) ctx->x[i] = 0;
    ctx->sp = (uint64_t)(uintptr_t)&ctx;
    ctx->elr_el1 = (uint64_t)(uintptr_t)__builtin_return_address(0);
    ctx->spsr_el1 = 0x3C5ULL;
    ctx->fpu_state = 0;
    return NIL_VALUE;
}

RuntimeValue rt_arm64_context_restore(RuntimeValue ctx_ptr_val)
{
    Arm64SavedContext *ctx = (Arm64SavedContext *)(uintptr_t)(uint64_t)ctx_ptr_val;
    (void)ctx;
    return NIL_VALUE;
}

RuntimeValue rt_arm64_context_switch(RuntimeValue from_ptr_val, RuntimeValue to_ptr_val)
{
    rt_arm64_context_save(from_ptr_val);
    rt_arm64_context_restore(to_ptr_val);
    return NIL_VALUE;
}

RuntimeValue arm_fs_exec_trace(RuntimeValue id_val)
{
    uint64_t id = IS_INT(id_val) ? (uint64_t)DECODE_INT(id_val) : (uint64_t)id_val;
    serial_puts("[arm-fs-trace] ");
    serial_put_dec((int64_t)id);
    serial_puts(" ");
    serial_put_hex((uint32_t)id);
    serial_puts("\r\n");
    return NIL_VALUE;
}

RuntimeValue arm_fs_exec_trace_raw(RuntimeValue id_val)
{
    uint64_t id = (uint64_t)id_val;
    serial_puts("[arm-fs-trace] ");
    serial_put_dec((int64_t)id);
    serial_puts(" ");
    serial_put_hex((uint32_t)id);
    serial_puts("\r\n");
    return NIL_VALUE;
}

RuntimeValue arm_fs_exec_print_success_marker(void)
{
    serial_puts("[arm-fs-exec] vfs:ok\r\n");
    serial_puts("[arm-fs-exec] smf:/sys/apps/hello_world.smf\r\n");
    return NIL_VALUE;
}

static uint64_t arm64_harden_mix64(uint64_t value)
{
    value ^= value >> 30;
    value *= 0xbf58476d1ce4e5b9ULL;
    value ^= value >> 27;
    value *= 0x94d049bb133111ebULL;
    value ^= value >> 31;
    return value;
}

RuntimeValue rt_arm64_harden_canary_value(void)
{
    uint64_t cntpct = 0;
    uint64_t cntvct = 0;
    __asm__ volatile("mrs %0, cntpct_el0" : "=r"(cntpct));
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(cntvct));
    uint64_t mixed = arm64_harden_mix64(
        cntpct ^ (cntvct << 17) ^ (uintptr_t)&rt_arm64_harden_canary_value
    );
    mixed &= 0x7fffffffffffffffULL;
    return (RuntimeValue)(mixed == 0 ? 1 : mixed);
}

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
        if (h && h->type == HEAP_STRING) {
            return rt_string_contains(haystack, needle);
        }
    }
    return rt_string_contains(haystack, needle);
}

RuntimeValue rt_tuple_new(RuntimeValue len_rv)
{
    int64_t len = (int64_t)len_rv;
    if (len < 0) rt_heap_exhausted((size_t)-1);
    RuntimeArray *a = _arm64_array_alloc((size_t)len);
    if (!a) return NIL_VALUE;
    a->len = (uint32_t)len;
    for (uint32_t i = 0; i < (uint32_t)len; i++) a->items[i] = NIL_VALUE;
    return ENCODE_PTR(a);
}

RuntimeValue rt_tuple_get(RuntimeValue tuple, RuntimeValue index)
{
    if (!IS_HEAP(tuple)) return NIL_VALUE;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(tuple);
    int64_t i = (int64_t)index;
    if (!a || a->hdr.type != HEAP_ARRAY || i < 0 || (uint64_t)i >= a->len) return NIL_VALUE;
    return a->items[i];
}

RuntimeValue rt_tuple_set(RuntimeValue tuple, RuntimeValue index, RuntimeValue value)
{
    if (!IS_HEAP(tuple)) return 0;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(tuple);
    int64_t i = (int64_t)index;
    if (!a || a->hdr.type != HEAP_ARRAY || i < 0 || (uint64_t)i >= a->len) return 0;
    a->items[i] = value;
    return 1;
}

RuntimeValue rt_byte_array_new(RuntimeValue capacity) { g_array_ctor_caller_lr = (uintptr_t)__builtin_return_address(0); return rt_array_new(capacity); }

/* FAM push-return ABI: return the possibly realloc-moved array header (see
 * rt_typed_words_u64_push above), not a bool success flag. */
RuntimeValue rt_typed_bytes_u8_push(RuntimeValue array, RuntimeValue value)
{
    return rt_array_push(array, ENCODE_INT(((uint64_t)value) & 0xFF));
}

RuntimeValue rt_typed_words_u32_push(RuntimeValue array, RuntimeValue value)
{
    return rt_array_push(array, ENCODE_INT((uint32_t)value));
}

RuntimeValue rt_simd_str_equal(RuntimeValue a, RuntimeValue b) { return rt_native_eq(a, b); }
RuntimeValue rt_simd_str_search(RuntimeValue haystack, RuntimeValue needle)
{
    const char *s, *n; uint64_t sl, nl;
    if (!_rt_str_view(haystack, &s, &sl) || !_rt_str_view(needle, &n, &nl)) return -1;
    if (nl == 0) return 0;
    if (nl > sl) return -1;
    for (uint64_t i = 0; i <= sl - nl; i++) {
        uint64_t j = 0;
        while (j < nl && s[i + j] == n[j]) j++;
        if (j == nl) return (RuntimeValue)i;
    }
    return -1;
}

RuntimeValue rt_simd_str_last_index_of(RuntimeValue haystack, RuntimeValue needle)
{
    const char *s, *n; uint64_t sl, nl;
    if (!_rt_str_view(haystack, &s, &sl) || !_rt_str_view(needle, &n, &nl)) return -1;
    if (nl == 0) return (RuntimeValue)sl;
    if (nl > sl) return -1;
    for (int64_t i = (int64_t)(sl - nl); i >= 0; i--) {
        uint64_t j = 0;
        while (j < nl && s[(uint64_t)i + j] == n[j]) j++;
        if (j == nl) return (RuntimeValue)i;
    }
    return -1;
}

RuntimeValue rt_text_to_lower_ascii(RuntimeValue value)
{
    const char *p; uint64_t n;
    if (!_rt_str_view(value, &p, &n)) return text_shared(value);
    RuntimeValue out = rt_string_new(0, (RuntimeValue)n); /* its own: a letter is shared */
    RuntimeString *s = decode_string(out);
    if (s) {
        for (uint64_t i = 0; i < s->len; i++) {
            s->data[i] = (char)(p[i] >= 'A' && p[i] <= 'Z' ? p[i] + 32 : p[i]);
        }
    }
    return out;
}

RuntimeValue rt_text_to_upper_ascii(RuntimeValue value)
{
    const char *p; uint64_t n;
    if (!_rt_str_view(value, &p, &n)) return text_shared(value);
    RuntimeValue out = rt_string_new(0, (RuntimeValue)n); /* its own: a letter is shared */
    RuntimeString *s = decode_string(out);
    if (s) {
        for (uint64_t i = 0; i < s->len; i++) {
            s->data[i] = (char)(p[i] >= 'a' && p[i] <= 'z' ? p[i] - 32 : p[i]);
        }
    }
    return out;
}

RuntimeValue rt_text_to_bytes(RuntimeValue str)
{
    const char *p = (const char *)0;
    uint64_t n = 0;
    if (!_rt_str_view(str, &p, &n)) return rt_array_new(0);
    RuntimeValue arr = rt_array_new((RuntimeValue)n);
    for (uint64_t i = 0; i < n; i++) {
        arr = rt_array_push(arr, ENCODE_INT((int64_t)(unsigned char)p[i])); /* a full array moves */
    }
    return arr;
}

RuntimeValue rt_char_from_code(RuntimeValue code)
{
    int64_t c = (int64_t)code;
    if (c < 0 || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF))
        return rt_string_new(0, 0);
    char buf[4];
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

RuntimeValue str_substring_impl(RuntimeValue str, RuntimeValue start, RuntimeValue end) __asm__("str.substring");
RuntimeValue str_substring_impl(RuntimeValue str, RuntimeValue start, RuntimeValue end)
{
    return rt_string_slice(str, start, end);
}

RuntimeValue str_bytes_impl(RuntimeValue str) __asm__("str.bytes");
RuntimeValue str_bytes_impl(RuntimeValue str)
{
    return rt_text_to_bytes(str);
}

RuntimeValue rt_slice(RuntimeValue value, RuntimeValue start, RuntimeValue end, RuntimeValue step)
{
    int64_t st = (int64_t)step;
    if (st <= 0) st = 1;
    if (IS_HEAP(value)) {
        HeapHeader *h = (HeapHeader *)DECODE_PTR(value);
        if (arm64_heap_contains(h, sizeof(RuntimeArray)) && h->type == HEAP_ARRAY) {
            if (st == 1) return rt_array_slice(value, start, end);
            RuntimeArray *a = (RuntimeArray *)h;
            if (!_arm64_arr_has_items(a)) return rt_array_new((RuntimeValue)1);
            int64_t s = (int64_t)start;
            int64_t e = (int64_t)end;
            if (s < 0) s = 0;
            if (e > (int64_t)a->len) e = (int64_t)a->len;
            if (s >= e) return rt_array_new((RuntimeValue)1);
            size_t count = (size_t)((e - s + st - 1) / st);
            RuntimeArray *dst = _arm64_array_alloc(count);
            if (!dst) return NIL_VALUE;
            size_t w = 0;
            for (int64_t i = s; i < e; i += st) dst->items[w++] = a->items[i];
#ifdef SIMPLEOS_ARM64_HOSTED_ARRAY_ABI
            dst->len = (uint64_t)w;
#else
            dst->len = (uint32_t)w;
#endif
            return ENCODE_PTR(dst);
        }
        if (arm64_heap_contains(h, sizeof(RuntimeString)) && h->type == HEAP_STRING) {
            return rt_string_slice(value, ENCODE_INT((int64_t)start), ENCODE_INT((int64_t)end));
        }
    }
    return NIL_VALUE;
}

int64_t spl_f64_to_bits(double value)
{
    int64_t bits;
    __builtin_memcpy(&bits, &value, sizeof(bits));
    return bits;
}
int64_t rt_f64_to_bits(double value)
{
    return spl_f64_to_bits(value);
}

RuntimeValue rt_dma_alloc(RuntimeValue size, RuntimeValue dir_raw)
{
    (void)dir_raw;
    void *p = malloc((size_t)(int64_t)size);
    return p ? (RuntimeValue)(uintptr_t)p : 0;
}

RuntimeValue rt_dma_cache_line_size(void)
{
    /* CTR_EL0.DminLine: log2 of the smallest data cache line, in words. */
    uint64_t ctr;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    return (RuntimeValue)(4ULL << ((ctr >> 16) & 15));
}
void rt_dma_free(RuntimeValue p) { (void)p; }
RuntimeValue rt_dma_phys_of(RuntimeValue p) { return p; }
void rt_dma_sync_for_cpu(RuntimeValue a, RuntimeValue b) { (void)a; (void)b; }
void rt_dma_sync_for_device(RuntimeValue a, RuntimeValue b) { (void)a; (void)b; }
RuntimeValue rt_dma_virt_of(RuntimeValue p) { return p; }

/* -> u64: the bits themselves, heap tag included, not a tagged number. */
RuntimeValue unsafe_addr_of(RuntimeValue v)
{
    return v;
}

RuntimeValue rt_memcpy(RuntimeValue dst, RuntimeValue src, RuntimeValue n)
{
    void *d = (void *)(uintptr_t)(uint64_t)dst;
    const void *s = (const void *)(uintptr_t)(uint64_t)src;
    uint64_t sz = (uint64_t)n;
    if (d && s && sz) __builtin_memcpy(d, s, sz);
    return dst;
}

RuntimeValue rt_memset(RuntimeValue dst, RuntimeValue val, RuntimeValue n)
{
    void *d = (void *)(uintptr_t)(uint64_t)dst;
    uint64_t sz = (uint64_t)n;
    int v = (int)(int64_t)val;
    if (d && sz) __builtin_memset(d, v, sz);
    return dst;
}

void vmm_switch_address_space(RuntimeValue root_phys)
{
    (void)root_phys;
}

void cap_init_task_record(RuntimeValue task, RuntimeValue full)
{
    (void)task;
    (void)full;
}

/* Freestanding loop safepoint: baremetal is single-core with no thread pool to
 * yield to, so the compiler-injected safepoint hook is a no-op. Mirrors the
 * x86_64 freestanding stub. */
int64_t rt_pool_safepoint(void)
{
    return 0;
}

/* ------------------------------------------------------------------------- *
 * Minimal-boot runtime additions for the clang-bringup closure.
 *
 * The historical fs-exec kernels never referenced these entry points, so the
 * minimal boot runtime did not provide them; the clang-bringup entry is the
 * first arm64 kernel to pull them into the link. Semantics mirror
 * src/runtime/runtime_native.c / runtime_process.c (hosted twins) and the
 * x86_64 freestanding backends; heap layouts match this file's
 * RuntimeString/RuntimeArray/RuntimeEnum ABI. Integer extern arguments arrive
 * raw (untagged), `text`/any arguments arrive tagged — the convention used by
 * every function above.
 * ------------------------------------------------------------------------- */

/* Interned string-literal ctor: codegen emits rt_string_new_literal for every
 * multi-byte literal (including function docstrings on hot paths such as
 * mmio_read32). Interning immutable static literals outside `_heap` prevents
 * ~50 MiB/frame docstring leaks and unbounded idle-loop bump-heap exhaustion. */
typedef struct {
    uintptr_t    data_ptr;
    uint64_t     len;
    RuntimeValue interned;
} Arm64StrLitSlot;
#define ARM64_STRLIT_CACHE_SIZE 2048u
static Arm64StrLitSlot g_arm64_strlit_cache[ARM64_STRLIT_CACHE_SIZE];

RuntimeValue rt_string_new(RuntimeValue data, RuntimeValue len_val);
RuntimeValue rt_string_new_literal(RuntimeValue data, RuntimeValue len_val)
{
    uintptr_t ptr = (uintptr_t)(uint64_t)data;
    uint64_t len = (uint64_t)len_val;
    uintptr_t heap_lo = (uintptr_t)_heap;
    uintptr_t heap_hi = heap_lo + sizeof(_heap);
    if (ptr != 0 && (ptr < heap_lo || ptr >= heap_hi)) {
        uint64_t h = ((uint64_t)ptr >> 2) ^ ((uint64_t)ptr >> 13) ^ (len * 0x9e3779b97f4a7c15ULL);
        uint32_t idx = (uint32_t)(h & (ARM64_STRLIT_CACHE_SIZE - 1u));
        for (uint32_t probe = 0; probe < 8u; probe++) {
            uint32_t slot = (idx + probe) & (ARM64_STRLIT_CACHE_SIZE - 1u);
            if (g_arm64_strlit_cache[slot].interned != 0) {
                if (g_arm64_strlit_cache[slot].data_ptr == ptr &&
                    g_arm64_strlit_cache[slot].len == len) {
                    return g_arm64_strlit_cache[slot].interned;
                }
            } else {
                RuntimeValue v = text_shared(rt_string_new(data, len_val));
                g_arm64_strlit_cache[slot].data_ptr = ptr;
                g_arm64_strlit_cache[slot].len = len;
                g_arm64_strlit_cache[slot].interned = v;
                return v;
            }
        }
        RuntimeValue v = text_shared(rt_string_new(data, len_val));
        g_arm64_strlit_cache[idx].data_ptr = ptr;
        g_arm64_strlit_cache[idx].len = len;
        g_arm64_strlit_cache[idx].interned = v;
        return v;
    }
    return text_shared(rt_string_new(data, len_val));
}

/* rt_any_lt and rt_any_gt are owned by value_runtime_owner.c. */

/* Enum identity for the unwrap trap below. Heap enums only; anything else is
 * not an enum (hosted twin: rt_enum_id). */
static RuntimeEnum *_rt_enum_cast(RuntimeValue value)
{
    if (!IS_HEAP(value)) return (RuntimeEnum *)0;
    RuntimeEnum *e = (RuntimeEnum *)DECODE_PTR(value);
    if (!e || e->hdr.type != HEAP_ENUM) return (RuntimeEnum *)0;
    return e;
}

RuntimeValue rt_enum_id(RuntimeValue value)
{
    RuntimeEnum *e = _rt_enum_cast(value);
    return e ? (RuntimeValue)(int64_t)e->enum_id : (RuntimeValue)(-1);
}

#define SPL_OPTION_ENUM_ID 1
#define SPL_RESULT_ENUM_ID 2
#define SPL_HASH_SOME   4053299545u
#define SPL_HASH_NONE   2371748697u
#define SPL_HASH_OK     2405352012u
#define SPL_HASH_ERR    4200179024u

/* Total unwrap: Some/Ok -> payload; None/Err -> FATAL trap (freestanding
 * equivalent of the hosted abort). Mirrors runtime_native.c
 * rt_unwrap_or_trap. */
RuntimeValue rt_unwrap_or_trap(RuntimeValue value)
{
    if (IS_NIL(value)) {
        serial_puts("FATAL: .unwrap() called on None\n");
        for (;;) __asm__ volatile("wfe");
    }
    RuntimeEnum *e = _rt_enum_cast(value);
    if (!e) return value;
    if ((int64_t)e->enum_id == SPL_OPTION_ENUM_ID) {
        if (e->discriminant == 0u || e->discriminant == SPL_HASH_SOME) return e->payload;
        if (e->discriminant == 1u || e->discriminant == SPL_HASH_NONE) {
            serial_puts("FATAL: .unwrap() called on None\n");
            for (;;) __asm__ volatile("wfe");
        }
        return value;
    }
    if (((int64_t)e->enum_id == SPL_RESULT_ENUM_ID || e->enum_id == 0u) && e->discriminant == 0u) {
        return e->payload;
    }
    if (((int64_t)e->enum_id == SPL_RESULT_ENUM_ID || e->enum_id == 0u) && e->discriminant == 1u) {
        serial_puts("FATAL: .unwrap() called on Err\n");
        for (;;) __asm__ volatile("wfe");
    }
    if (e->discriminant == SPL_HASH_OK) return e->payload;
    if (e->discriminant == SPL_HASH_ERR) {
        serial_puts("FATAL: .unwrap() called on Err\n");
        for (;;) __asm__ volatile("wfe");
    }
    return value;
}

/* Wide-int boxes for values that do not fit the 61-bit inline tag. Heap kind
 * ids are private to this runtime; rt_value_as_u64/unbox_int below are the
 * only readers, matching the hosted RtCoreWideInt/RtCoreUInt contract
 * (runtime_native.c rt_value_int_wide/rt_value_u64).
 * HEAP_WIDE_INT / HEAP_WIDE_UINT and RuntimeWideInt / RuntimeWideUInt are
 * declared near Slice 2 above so float/any-add unboxing shares them. */

static int _rt_int_fits_tagged(int64_t v)
{
    return v >= -((int64_t)1 << 60) && v < ((int64_t)1 << 60);
}

RuntimeValue rt_value_int(RuntimeValue value)
{
    if (_rt_int_fits_tagged((int64_t)value)) return ENCODE_INT((int64_t)value);
    RuntimeWideInt *n = (RuntimeWideInt *)malloc(sizeof(RuntimeWideInt));
    if (!n) return ENCODE_INT((int64_t)value); /* OOM: truncating tag, hosted twin does the same */
    n->hdr.type = HEAP_WIDE_INT;
    n->hdr.size = (uint32_t)sizeof(RuntimeWideInt);
    n->value = (int64_t)value;
    return ENCODE_PTR(n);
}

RuntimeValue rt_value_u64(RuntimeValue bits)
{
    uint64_t value = (uint64_t)bits;
    if (value <= (uint64_t)(INT64_MAX >> 3)) return ENCODE_INT((int64_t)value);
    RuntimeWideUInt *u = (RuntimeWideUInt *)malloc(sizeof(RuntimeWideUInt));
    if (!u) return ENCODE_INT((int64_t)value); /* OOM: truncating tag, hosted twin does the same */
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
        if (h && h->type == HEAP_WIDE_INT) return (RuntimeValue)((RuntimeWideInt *)h)->value;
    }
    return (RuntimeValue)((uint64_t)value >> 3);
}

RuntimeValue rt_value_unbox_int(RuntimeValue value)
{
    if (IS_HEAP(value)) {
        HeapHeader *h = (HeapHeader *)DECODE_PTR(value);
        if (h && h->type == HEAP_WIDE_INT) return (RuntimeValue)((RuntimeWideInt *)h)->value;
        if (h && h->type == HEAP_WIDE_UINT) return (RuntimeValue)((RuntimeWideUInt *)h)->value;
    }
    if ((((uint64_t)value) & TAG_MASK) == TAG_INT) return (RuntimeValue)((int64_t)value >> 3);
    if (value == 11) return 1; /* TAG_SPECIAL | SPECIAL_TRUE  */
    if (value == 19) return 0; /* TAG_SPECIAL | SPECIAL_FALSE */
    return value; /* heap handles and anything else pass through verbatim */
}

/* pop: arrays mutate (last element); text is pure and yields the last
 * CHARACTER as new text (hosted twin semantics, runtime_native.c rt_pop). */
RuntimeValue rt_pop(RuntimeValue receiver)
{
    if (IS_HEAP(receiver)) {
        HeapHeader *h = (HeapHeader *)DECODE_PTR(receiver);
        if (h && h->type == HEAP_ARRAY) return rt_array_pop(receiver);
        if (h && h->type == HEAP_STRING) {
            RuntimeString *s = (RuntimeString *)h;
            if (s->len == 0) return rt_string_new((RuntimeValue)(uintptr_t)"", 0);
            uint64_t last_start = 0;
            for (uint64_t i = 0; i < s->len;) {
                uint8_t c = (uint8_t)s->data[i];
                last_start = i;
                if ((c & 0x80u) == 0u) i += 1;
                else if ((c & 0xE0u) == 0xC0u) i += 2;
                else if ((c & 0xF0u) == 0xE0u) i += 3;
                else i += 4;
            }
            return rt_string_new((RuntimeValue)(uintptr_t)(s->data + last_start),
                                 (RuntimeValue)(s->len - last_start));
        }
    }
    serial_puts("FATAL: pop receiver is not an array or text\n");
    for (;;) __asm__ volatile("wfe");
    return NIL_VALUE;
}

/* Zero-filled byte array of exactly `len` elements (raw i64 argument, tagged
 * array result; sffi_vulkan.spl / hosted rt_byte_array_new_len contract). */
RuntimeValue rt_byte_array_new_len(RuntimeValue len)
{
    if (len < 0) rt_heap_exhausted((size_t)-1);
    size_t count = (size_t)len;
    size_t alloc_size = sizeof(RuntimeArray) + count * sizeof(RuntimeValue);
    if (alloc_size >= 256u * 1024u) {
        serial_puts("[heap] byte_array_new_len len=");
        serial_put_dec((int64_t)count);
        serial_puts(" bytes=");
        serial_put_dec((int64_t)alloc_size);
        serial_puts(" lr=0x");
        serial_puthex((uint64_t)(uintptr_t)__builtin_return_address(0));
        serial_puts("\r\n");
    }
    g_array_ctor_caller_lr = (uintptr_t)__builtin_return_address(0);
    RuntimeArray *a = _arm64_array_alloc(count);
    if (!a) return NIL_VALUE;
    a->len = (uint32_t)count;
    for (size_t i = 0; i < count; i++) a->items[i] = 0; /* ENCODE_INT(0) == 0 */
    return ENCODE_PTR(a);
}

/* Byte at `index` of a heap string (or raw C string); 0 when out of range.
 * `index` is a raw i64 (hosted twin rt_string_byte_at). */
RuntimeValue rt_string_byte_at(RuntimeValue string, RuntimeValue index)
{
    const char *p = (const char *)0;
    uint64_t len = 0;
    if (index < 0 || !_rt_str_view(string, &p, &len) || (uint64_t)index >= len) return 0;
    return (RuntimeValue)(uint8_t)p[index];
}

/* Tagged byte/int array -> text; any element outside 0..255 fails to empty
 * text (hosted twin rt_string_from_byte_array). */
RuntimeValue rt_string_from_byte_array(RuntimeValue array_value)
{
    if (!IS_HEAP(array_value)) return rt_string_new((RuntimeValue)(uintptr_t)"", 0);
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(array_value);
    if (!a || a->hdr.type != HEAP_ARRAY || a->len == 0)
        return rt_string_new((RuntimeValue)(uintptr_t)"", 0);
    size_t len = a->len;
    char *buf = (char *)malloc(len + 1);
    if (!buf) return NIL_VALUE;
    for (size_t i = 0; i < len; i++) {
        RuntimeValue v = a->items[i];
        if ((v & 7) != 0) { free(buf); return rt_string_new((RuntimeValue)(uintptr_t)"", 0); }
        int64_t byte = (int64_t)v >> 3;
        if (byte < 0 || byte > 255) { free(buf); return rt_string_new((RuntimeValue)(uintptr_t)"", 0); }
        buf[i] = (char)byte;
    }
    buf[len] = '\0';
    RuntimeValue result = rt_string_new((RuntimeValue)(uintptr_t)buf, (RuntimeValue)len);
    free(buf);
    return result;
}

/* Opaque string builder (string_builder.spl ABI). The handle is a raw C
 * pointer owned by the runtime; finish() consumes it. */
typedef struct {
    char *data;
    uint64_t len;
    uint64_t cap;
} RtFreestandingStringBuilder;

int64_t rt_string_builder_new(void)
{
    RtFreestandingStringBuilder *b = (RtFreestandingStringBuilder *)calloc(1, sizeof(RtFreestandingStringBuilder));
    return (int64_t)(uintptr_t)b;
}

int64_t rt_string_builder_push(int64_t handle, RuntimeValue string)
{
    RtFreestandingStringBuilder *b = (RtFreestandingStringBuilder *)(uintptr_t)handle;
    if (!b) return 0;
    if (!IS_HEAP(string)) return 0;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(string);
    if (!s || s->hdr.type != HEAP_STRING) return 0;
    if (s->len == 0) return 1;
    uint64_t required = b->len + s->len;
    if (required > b->cap) {
        uint64_t next_cap = b->cap == 0 ? 64 : b->cap;
        while (next_cap < required) next_cap *= 2;
        char *next = (char *)malloc(next_cap);
        if (!next) return 0;
        for (uint64_t i = 0; i < b->len; i++) next[i] = b->data[i];
        free(b->data);
        b->data = next;
        b->cap = next_cap;
    }
    for (uint64_t i = 0; i < s->len; i++) b->data[b->len + i] = s->data[i];
    b->len = required;
    return 1;
}

int64_t rt_string_builder_len(int64_t handle)
{
    RtFreestandingStringBuilder *b = (RtFreestandingStringBuilder *)(uintptr_t)handle;
    return b ? (int64_t)b->len : 0;
}

RuntimeValue rt_string_builder_finish(int64_t handle)
{
    RtFreestandingStringBuilder *b = (RtFreestandingStringBuilder *)(uintptr_t)handle;
    if (!b) return NIL_VALUE;
    RuntimeValue result = rt_string_new((RuntimeValue)(uintptr_t)b->data, (RuntimeValue)b->len);
    free(b->data);
    free(b);
    return result;
}

int64_t rt_string_builder_free(int64_t handle)
{
    RtFreestandingStringBuilder *b = (RtFreestandingStringBuilder *)(uintptr_t)handle;
    if (!b) return 0;
    free(b->data);
    free(b);
    return 1;
}

/* Ordering compare for erased operands: heap strings compare by content, a
 * raw C string on either side is normalized to bytes, otherwise a raw signed
 * compare of the two values (hosted twin rt_text_cmp_any). */
static int _rt_bytes_cmp(const uint8_t *a, uint64_t alen, const uint8_t *b, uint64_t blen)
{
    uint64_t n = alen < blen ? alen : blen;
    for (uint64_t i = 0; i < n; i++) {
        if (a[i] != b[i]) return (int)a[i] - (int)b[i];
    }
    if (alen == blen) return 0;
    return alen < blen ? -1 : 1;
}

RuntimeValue rt_text_cmp_any(RuntimeValue left, RuntimeValue right)
{
    const uint8_t *a; uint64_t alen;
    const uint8_t *b; uint64_t blen;
    if (IS_HEAP(left)) {
        RuntimeString *s = (RuntimeString *)DECODE_PTR(left);
        if (!s || s->hdr.type != HEAP_STRING) return (RuntimeValue)0;
        a = (const uint8_t *)s->data; alen = s->len;
    } else {
        a = (const uint8_t *)(uintptr_t)left; alen = a ? strlen((const char *)a) : 0;
    }
    if (IS_HEAP(right)) {
        RuntimeString *s = (RuntimeString *)DECODE_PTR(right);
        if (!s || s->hdr.type != HEAP_STRING) return (RuntimeValue)0;
        b = (const uint8_t *)s->data; blen = s->len;
    } else {
        b = (const uint8_t *)(uintptr_t)right; blen = b ? strlen((const char *)b) : 0;
    }
    return (RuntimeValue)_rt_bytes_cmp(a, alen, b, blen);
}

/* Platform identity for the freestanding kernel. */
RuntimeValue rt_platform_name(void)
{
    static const char name[] = "simpleos-arm64";
    return rt_string_new((RuntimeValue)(uintptr_t)name, (RuntimeValue)(sizeof(name) - 1));
}

/* First-class closure ABI (pure-Simple twin: core_closure.spl). Layout:
 * [0]=type byte in hdr, [8]=func ptr, [16]=capture count, [24]=registry
 * link, [32+i*8]=captures. The registry head gives the membership test that
 * keeps raw pointers from masquerading as closures. Freestanding deviates
 * from the hosted twin only in omitting transient tracking (no collector). */
static uintptr_t _rt_closure_registry_head = 0;

typedef struct RuntimeClosure {
    HeapHeader hdr;
    uintptr_t func_ptr;
    int64_t capture_count;
    uintptr_t registry_next;
    RuntimeValue captures[];
} RuntimeClosure;

RuntimeValue rt_closure_new(RuntimeValue func_ptr, RuntimeValue capture_count)
{
    if (func_ptr == 0 || capture_count < 0 || capture_count > 1152921504606846971LL) return 3;
    RuntimeClosure *c = (RuntimeClosure *)calloc(1, sizeof(RuntimeClosure) + (size_t)capture_count * sizeof(RuntimeValue));
    if (!c) {
        serial_puts("FATAL: closure allocation failed\n");
        for (;;) __asm__ volatile("wfe");
    }
    c->hdr.type = HEAP_OBJECT;
    c->hdr.size = (uint32_t)(sizeof(RuntimeClosure) + (size_t)capture_count * sizeof(RuntimeValue));
    c->func_ptr = (uintptr_t)func_ptr;
    c->capture_count = capture_count;
    c->registry_next = _rt_closure_registry_head;
    _rt_closure_registry_head = (uintptr_t)c;
    return ENCODE_PTR(c);
}

static RuntimeClosure *_rt_closure_cast(RuntimeValue value)
{
    if (value < 4096 || (((uint64_t)value) & 7) != TAG_HEAP) return (RuntimeClosure *)0;
    uintptr_t candidate = (uintptr_t)((uint64_t)value & ~(uint64_t)7);
    uintptr_t current = _rt_closure_registry_head;
    while (current != 0) {
        if (current == candidate) return (RuntimeClosure *)candidate;
        current = ((RuntimeClosure *)current)->registry_next;
    }
    return (RuntimeClosure *)0;
}

RuntimeValue rt_closure_set_capture(RuntimeValue closure, RuntimeValue index, RuntimeValue value)
{
    RuntimeClosure *c = _rt_closure_cast(closure);
    if (!c || index < 0 || index >= c->capture_count) return 0;
    c->captures[index] = value;
    return 1;
}

RuntimeValue rt_closure_get_capture(RuntimeValue closure, RuntimeValue index)
{
    RuntimeClosure *c = _rt_closure_cast(closure);
    if (!c || index < 0 || index >= c->capture_count) return NIL_VALUE;
    return c->captures[index];
}

RuntimeValue rt_closure_func_ptr(RuntimeValue closure)
{
    RuntimeClosure *c = _rt_closure_cast(closure);
    if (!c) return 0;
    return (RuntimeValue)c->func_ptr;
}

/* The compiler tells here what the entry of a closure does with boxed f64
 * values, so that a caller may free them early. This runtime frees neither
 * closures nor f64 boxes, so nothing is kept: 0 is "nothing known"
 * (runtime_native.c). */
int64_t rt_closure_set_boundary_facts(RuntimeValue closure, int64_t facts)
{
    (void)closure; (void)facts;
    return 0;
}

/* Thread/mutex shim for the freestanding ARM64 kernel: real atomic spinlock
 * handles backed by arm64_mutex_owned[] so concurrent or IRQ-reentrant locks
 * never silently pass unlocked. */
#define ARM64_MUTEX_HANDLE_MAX 4096U
static uint8_t arm64_mutex_owned[ARM64_MUTEX_HANDLE_MAX];
static volatile uint32_t arm64_mutex_next = 1U;

int64_t spl_mutex_create(void)
{
    uint32_t slot = __atomic_fetch_add(&arm64_mutex_next, 1U, __ATOMIC_RELAXED);
    if (slot == 0U || slot >= ARM64_MUTEX_HANDLE_MAX) return 0;
    arm64_mutex_owned[slot] = 0U;
    return (int64_t)slot;
}
int8_t spl_mutex_lock(int64_t handle)
{
    if (handle <= 0 || (uint64_t)handle >= ARM64_MUTEX_HANDLE_MAX) return 0;
    while (__atomic_test_and_set(&arm64_mutex_owned[handle], __ATOMIC_ACQUIRE))
        __asm__ volatile("yield");
    return 1;
}
/* One attempt, as on x86_64 (kernel/net/thread_shim.spl): false while the mutex is
 * held and for a handle that spl_mutex_create did not give. An interrupt handler
 * may only use this one: spl_mutex_lock would wait for the code it interrupted. */
int8_t spl_mutex_try_lock(int64_t handle)
{
    if (handle <= 0 || (uint64_t)handle >= ARM64_MUTEX_HANDLE_MAX) return 0;
    if ((uint64_t)handle >= __atomic_load_n(&arm64_mutex_next, __ATOMIC_RELAXED)) return 0;
    return __atomic_test_and_set(&arm64_mutex_owned[handle], __ATOMIC_ACQUIRE) ? 0 : 1;
}
int8_t spl_mutex_unlock(int64_t handle)
{
    if (handle <= 0 || (uint64_t)handle >= ARM64_MUTEX_HANDLE_MAX) return 0;
    if (!__atomic_load_n(&arm64_mutex_owned[handle], __ATOMIC_RELAXED)) return 0;
    __atomic_clear(&arm64_mutex_owned[handle], __ATOMIC_RELEASE);
    return 1;
}
RuntimeValue spl_thread_current_id(void)
{
    return ENCODE_INT(0);
}

/* User-mode syscall instruction wrapper. The EL1 SVC vector (crt0.S) moves
 * x8 -> id and x0-x4 -> args before entering rt_arm64_handle_user_svc, so
 * the user side places them there (userlib syscall_raw.spl convention). */
uint64_t simpleos_syscall(uint64_t id, uint64_t a0, uint64_t a1,
                          uint64_t a2, uint64_t a3, uint64_t a4)
{
    uint64_t cur_el = 0;
    __asm__ volatile("mrs %0, CurrentEL" : "=r"(cur_el));
    if (((cur_el >> 2) & 3ULL) != 0ULL) {
        /* Running in kernel mode (EL1/EL2): do not trap via EL0 svc #0. */
        (void)id; (void)a0; (void)a1; (void)a2; (void)a3; (void)a4;
        return (uint64_t)(int64_t)-38;
    }
    register uint64_t r0 asm("x0") = a0;
    register uint64_t r1 asm("x1") = a1;
    register uint64_t r2 asm("x2") = a2;
    register uint64_t r3 asm("x3") = a3;
    register uint64_t r4 asm("x4") = a4;
    register uint64_t r8 asm("x8") = id;
    __asm__ volatile("svc #0"
                     : "+r"(r0)
                     : "r"(r1), "r"(r2), "r"(r3), "r"(r4), "r"(r8)
                     : "memory");
    return r0;
}

/* virtio-blk request-owner word: single-writer admission for the request
 * slot (driver_class _virtio_blk_request_begin). LDAXR/STLXR give the
 * compare-and-swap even if an interrupt lands mid-sequence. */
static volatile uint64_t g_rt_virtio_blk_request_owner = 0;

int64_t rt_arm_virtio_blk_request_owner_load(void)
{
    return (int64_t)g_rt_virtio_blk_request_owner;
}

void rt_arm_virtio_blk_request_owner_store(int64_t value)
{
    g_rt_virtio_blk_request_owner = (uint64_t)value;
}

int64_t rt_arm_virtio_blk_request_owner_compare_exchange(int64_t expected, int64_t desired)
{
    uint64_t old;
    uint32_t done;
    do {
        __asm__ volatile("ldaxr %0, [%1]" : "=r"(old) : "r"(&g_rt_virtio_blk_request_owner) : "memory");
        if ((int64_t)old != expected) return 0;
        __asm__ volatile("stlxr %w0, %2, [%1]" : "=&r"(done) : "r"(&g_rt_virtio_blk_request_owner), "r"((uint64_t)desired) : "memory");
    } while (done != 0u);
    return 1;
}

/* Canonical trait-default owner for Cranelift's existential BlockDevice
 * dispatch (symbol is referenced when the default body is not emitted).
 * Result uses enum id 2 and the stable Err hash shared by
 * simple-core/runtime_native.c; this is a real error value, not a nil stub.
 * Mirror of x86_64 freestanding_optional_backends.c. */
int64_t src__lib__nogc_sync_mut__fs_driver__block_device__BlockDevice_dot_flush(int64_t receiver)
{
    static const uint8_t message[] = "block device does not support durable flush";
    (void)receiver;
    return (int64_t)rt_enum_new(
        SPL_RESULT_ENUM_ID, (RuntimeValue)(int32_t)SPL_HASH_ERR,
        rt_string_new_literal((RuntimeValue)(uintptr_t)message,
                              (RuntimeValue)(sizeof(message) - 1)));
}

#define RV_INT int64_t
#define CRYPTO_HAS_SERIAL_PUTHEX
#define CRYPTO_ARRAY_HDR_TYPE(arr) ((arr)->type)
#define CRYPTO_ARRAY_NEW(cap) _arm64_array_alloc((size_t)(cap))
#include "../../shared/crypto_common.h"

/* In-guest clang-bringup lane (2026-09-25): the current seed compiler emits
 * calls to these two predicates (presence/enum-variant checks) that the
 * hosted runtime implements in runtime_native.c — a translation unit the
 * freestanding arm64 archive does not include. Faithful minimal twins,
 * mirroring runtime_native.c:rt_is_present / rt_enum_check_variant semantics
 * (doc/08_tracking/bug/native_codegen_dotq_true_on_empty_array_2026-09-13.md
 * for the .? empty-container rule). */
int8_t rt_is_present(int64_t value)
{
    if (rt_is_none((RuntimeValue)value)) return 0;
    RuntimeEnum *e = _rt_enum_cast((RuntimeValue)value);
    if (e) return 1;
    return 1;
}

int8_t rt_enum_check_variant(int64_t value, int64_t expected_enum_id, int64_t expected_discriminant)
{
    RuntimeEnum *e = _rt_enum_cast((RuntimeValue)value);
    if (!e || (int64_t)e->discriminant != expected_discriminant) return 0;
    /* ID zero is the legacy untyped enum lane (including Result). */
    return expected_enum_id == 0 || e->enum_id == 0 || (int64_t)e->enum_id == expected_enum_id;
}

/* =========================================================================
 * ARM64 Freestanding Core Runtime + NEON Engine2D SIMD Helpers
 * ========================================================================= */

static inline RuntimeString *_arm64_as_str(int64_t v)
{
    if (v == 0 || (RuntimeValue)v == NIL_VALUE) return (RuntimeString *)0;
    if (IS_HEAP((RuntimeValue)v)) {
        HeapHeader *h = (HeapHeader *)DECODE_PTR((RuntimeValue)v);
        if (arm64_heap_contains(h, sizeof(RuntimeString)) && h->type == HEAP_STRING) {
            return (RuntimeString *)h;
        }
    }
    return (RuntimeString *)0;
}

static inline RuntimeArray *_arm64_as_arr(int64_t v)
{
    if (v == 0 || (RuntimeValue)v == NIL_VALUE) return (RuntimeArray *)0;
    if (IS_HEAP((RuntimeValue)v)) {
        HeapHeader *h = (HeapHeader *)DECODE_PTR((RuntimeValue)v);
        if (arm64_heap_contains(h, sizeof(RuntimeArray)) && h->type == HEAP_ARRAY) {
            return (RuntimeArray *)h;
        }
    }
    return (RuntimeArray *)0;
}

static inline int64_t _arm64_unbox_i64(RuntimeValue v)
{
    if (IS_INT(v)) return DECODE_INT(v);
    return (int64_t)v;
}

static inline int _arm64_str_view(int64_t v, const char **out_ptr, uint64_t *out_len)
{
    RuntimeString *rs = _arm64_as_str(v);
    if (rs) {
        *out_ptr = rs->data;
        *out_len = rs->len;
        return 1;
    }
    const char *raw = rt_interp_cstr((RuntimeValue)v);
    if (raw) {
        uint64_t n = 0;
        while (raw[n] != '\0') n++;
        *out_ptr = raw;
        *out_len = n;
        return 1;
    }
    return 0;
}

int64_t rt_strcat_tagged(int64_t left, int64_t right)
{
    RuntimeValue lv = (RuntimeValue)left;
    RuntimeValue rv = (RuntimeValue)right;
    if (!IS_HEAP(lv)) {
        const char *lp = rt_interp_cstr(lv);
        if (lp) lv = rt_string_from_cstr(lp);
    }
    if (!IS_HEAP(rv)) {
        const char *rp = rt_interp_cstr(rv);
        if (rp) rv = rt_string_from_cstr(rp);
    }
    return (int64_t)rt_string_concat(lv, rv);
}

__attribute__((weak))
int64_t rt_text_eq_any(int64_t left, int64_t right)
{
    if (left == right) return 1;
    if ((RuntimeValue)left == NIL_VALUE || (RuntimeValue)right == NIL_VALUE) {
        return ((RuntimeValue)left == NIL_VALUE && (RuntimeValue)right == NIL_VALUE) ? 1 : 0;
    }
    const char *pa = (const char *)0;
    const char *pb = (const char *)0;
    uint64_t la = 0, lb = 0;
    if (!_arm64_str_view(left, &pa, &la) || !_arm64_str_view(right, &pb, &lb)) return 0;
    if (la != lb) return 0;
    for (uint64_t i = 0; i < la; i++) {
        if (pa[i] != pb[i]) return 0;
    }
    return 1;
}

/* 1 = the memory is free again, 0 = refused: no text, a letter, released before, or
 * shared. Like malloc and free it needs one caller at a time; every interrupt taken
 * in the kernel ends it (crt0.S), so no handler allocates in between. */
int64_t rt_string_free(RuntimeValue value)
{
    RuntimeString *text = decode_string(value);
    SimpleosHeapBlock *block = simpleos_reclaim_block(&_heap_state, text);
    if (!block || (block->span_flags & SIMPLEOS_HEAP_SHARED)) return 0;
    text->hdr.type = 0;
    free(text);
    return 1;
}

int64_t rt_string_unscoped(RuntimeValue value)
{
    return decode_string(value) != (RuntimeString *)0 ? 1 : 0;
}

int64_t rt_string_release_fresh(RuntimeValue value, int64_t unscoped)
{
    return unscoped == 1 ? rt_string_free(value) : 0;
}

uint8_t mmio_read8(uint64_t addr)
{
    return *(volatile uint8_t *)(uintptr_t)addr;
}

void mmio_write8(uint64_t addr, uint8_t val)
{
    *(volatile uint8_t *)(uintptr_t)addr = val;
}

int64_t rt_strlen(int64_t s)
{
    const char *p = (const char *)0;
    uint64_t len = 0;
    if (_arm64_str_view(s, &p, &len)) return (int64_t)len;
    return 0;
}

__attribute__((weak))
int64_t rt_slice_text_bytes(int64_t value, int64_t start, int64_t end, int64_t step)
{
    RuntimeValue v = (RuntimeValue)value;
    if (IS_HEAP(v)) {
        HeapHeader *h = (HeapHeader *)DECODE_PTR(v);
        if (arm64_heap_contains(h, sizeof(RuntimeArray)) && h->type == HEAP_ARRAY) {
            return (int64_t)rt_slice(v, (RuntimeValue)start, (RuntimeValue)end, (RuntimeValue)step);
        }
    }
    const char *p = (const char *)0;
    uint64_t size = 0;
    if (!_rt_str_view(v, &p, &size) || step < 1) return NIL_VALUE;
    int64_t len = (int64_t)size;
    int64_t finish = end < 0 ? 0 : (end > len ? len : end);
    int64_t begin = start < 0 ? 0 : (start > finish ? finish : start);
    if (begin >= finish) return (int64_t)rt_string_new((RuntimeValue)(uintptr_t)p, 0);
    if (step == 1) return (int64_t)rt_string_new((RuntimeValue)(uintptr_t)(p + begin), finish - begin);
    uint64_t ustep = (uint64_t)step;
    uint64_t count = (uint64_t)(finish - begin - 1) / ustep + 1ULL;
    RuntimeString *r = (RuntimeString *)malloc(sizeof(RuntimeString) + (size_t)count + 1);
    if (!r) return NIL_VALUE;
    r->hdr.type = HEAP_STRING;
    r->hdr.size = (uint32_t)(sizeof(RuntimeString) + (size_t)count + 1);
    r->len = count;
    for (uint64_t k = 0; k < count; k++) r->data[k] = p[begin + (int64_t)(k * ustep)];
    r->data[count] = '\0';
    return (int64_t)ENCODE_PTR(r);
}

__attribute__((weak))
int64_t rt_string_char_count(int64_t value)
{
    const char *p = (const char *)0;
    uint64_t len = 0;
    if (!_arm64_str_view(value, &p, &len)) return 0;
    int64_t count = 0;
    for (uint64_t i = 0; i < len; i++) {
        if (((uint8_t)p[i] & 0xC0u) != 0x80u) count++;
    }
    return count;
}

int64_t rt_text_count_codepoints_cached(int64_t value) { return rt_string_char_count(value); }

__attribute__((weak))
int64_t rt_text_find(int64_t value, int64_t needle, int64_t start)
{
    const char *s = (const char *)0;
    const char *n = (const char *)0;
    uint64_t slen = 0, nlen = 0;
    if (!_arm64_str_view(value, &s, &slen) || !_arm64_str_view(needle, &n, &nlen)) return -1;
    if (start < 0) start = 0;
    if (nlen == 0) return ((uint64_t)start <= slen) ? start : -1;
    if ((uint64_t)start + nlen > slen) return -1;
    for (uint64_t i = (uint64_t)start; i + nlen <= slen; i++) {
        uint64_t j = 0;
        while (j < nlen && s[i + j] == n[j]) j++;
        if (j == nlen) return (int64_t)i;
    }
    return -1;
}

int64_t rt_utf8_validate(int64_t value)
{
    const char *p = (const char *)0;
    uint64_t len = 0;
    return _arm64_str_view(value, &p, &len) ? 1 : 0;
}

int64_t rt_text_validate_utf8(int64_t value) { return rt_utf8_validate(value); }

static int64_t _arm64_parse_int_lenient_raw(int64_t value)
{
    const char *s = (const char *)0;
    uint64_t slen = 0;
    if (!_arm64_str_view(value, &s, &slen) || slen == 0) return 0;
    uint64_t i = 0;
    while (i < slen && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) i++;
    int neg = 0;
    if (i < slen && s[i] == '-') { neg = 1; i++; }
    else if (i < slen && s[i] == '+') { i++; }
    int64_t acc = 0;
    while (i < slen && s[i] >= '0' && s[i] <= '9') {
        acc = acc * 10 + (int64_t)(s[i] - '0');
        i++;
    }
    return neg ? -acc : acc;
}

int64_t rt_string_parse_int(int64_t value)
{
    /* Strict integer parser returning tagged int (rt_value_int) on success or
     * NIL_VALUE (3) on failure — matches core_string.spl:1892 and callers like
     * dom_color.parse_color_value_checked / parse_supported_nonnegative_px. */
    const char *s = (const char *)0;
    uint64_t slen = 0;
    if (!_arm64_str_view(value, &s, &slen) || slen == 0) return (int64_t)NIL_VALUE;
    uint64_t begin = 0;
    uint64_t finish = slen;
    while (begin < finish && (s[begin] == ' ' || s[begin] == '\t' || s[begin] == '\n' || s[begin] == '\r')) begin++;
    while (finish > begin && (s[finish - 1] == ' ' || s[finish - 1] == '\t' || s[finish - 1] == '\n' || s[finish - 1] == '\r')) finish--;
    if (begin >= finish) return (int64_t)NIL_VALUE;
    int neg = 0;
    if (s[begin] == '-') { neg = 1; begin++; }
    else if (s[begin] == '+') { begin++; }
    if (begin >= finish) return (int64_t)NIL_VALUE;
    uint64_t limit = neg ? 9223372036854775808ULL : 9223372036854775807ULL;
    uint64_t mag = 0;
    for (uint64_t i = begin; i < finish; i++) {
        if (s[i] < '0' || s[i] > '9') return (int64_t)NIL_VALUE;
        uint64_t d = (uint64_t)(s[i] - '0');
        if (mag > (limit - d) / 10ULL) return (int64_t)NIL_VALUE;
        mag = mag * 10ULL + d;
    }
    if (neg) {
        if (mag == 9223372036854775808ULL) return (int64_t)rt_value_int((RuntimeValue)(-9223372036854775807LL - 1LL));
        return (int64_t)rt_value_int((RuntimeValue)(-(int64_t)mag));
    }
    return (int64_t)rt_value_int((RuntimeValue)(int64_t)mag);
}

int64_t rt_string_to_int_lenient(int64_t value) { return _arm64_parse_int_lenient_raw(value); }

int64_t rt_string_to_float(int64_t value)
{
    /* Parse decimal float and return tagged float (rt_value_float) on success
     * or NIL_VALUE (3) on failure — matches core_string.spl:2559. */
    const char *s = (const char *)0;
    uint64_t slen = 0;
    if (!_arm64_str_view(value, &s, &slen) || slen == 0) return (int64_t)NIL_VALUE;
    uint64_t i = 0;
    while (i < slen && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) i++;
    if (i >= slen) return (int64_t)NIL_VALUE;
    int neg = 0;
    if (s[i] == '-') { neg = 1; i++; }
    else if (s[i] == '+') { i++; }
    double acc = 0.0;
    int any_digit = 0;
    while (i < slen && s[i] >= '0' && s[i] <= '9') {
        acc = acc * 10.0 + (double)(s[i] - '0');
        any_digit = 1;
        i++;
    }
    if (i < slen && s[i] == '.') {
        i++;
        double frac = 0.1;
        while (i < slen && s[i] >= '0' && s[i] <= '9') {
            acc += (double)(s[i] - '0') * frac;
            frac *= 0.1;
            any_digit = 1;
            i++;
        }
    }
    if (!any_digit) return (int64_t)NIL_VALUE;
    if (i < slen && (s[i] == 'e' || s[i] == 'E')) {
        uint64_t exp_start = i;
        i++;
        int exp_neg = 0;
        if (i < slen && s[i] == '-') { exp_neg = 1; i++; }
        else if (i < slen && s[i] == '+') { i++; }
        int exp_val = 0;
        int exp_digits = 0;
        while (i < slen && s[i] >= '0' && s[i] <= '9') {
            if (exp_val < 1000) exp_val = exp_val * 10 + (int)(s[i] - '0');
            exp_digits = 1;
            i++;
        }
        if (!exp_digits) {
            i = exp_start;
        } else {
            double scale = 1.0;
            for (int k = 0; k < exp_val; k++) scale *= 10.0;
            if (exp_neg) acc /= scale;
            else acc *= scale;
        }
    }
    while (i < slen && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) i++;
    if (i < slen) return (int64_t)NIL_VALUE;
    if (neg) acc = -acc;
    return (int64_t)rt_value_float(acc);
}

__attribute__((weak))
int64_t rt_any_to_int(int64_t value)
{
    if (IS_INT((RuntimeValue)value)) return DECODE_INT((RuntimeValue)value);
    RuntimeString *s = _arm64_as_str(value);
    if (s) return _arm64_parse_int_lenient_raw(value);
    return value;
}

int64_t rt_value_int_wide(int64_t value) { return (int64_t)rt_value_int((RuntimeValue)value); }
int64_t rt_value_as_int_wide(int64_t value)
{
    /* nil reads as 0, as on the host */
    return IS_NIL((RuntimeValue)value) ? 0 : (int64_t)rt_value_unbox_int((RuntimeValue)value);
}

int64_t rt_raw_bool_to_string(int64_t value)
{
    return (int64_t)rt_string_from_cstr(value ? "true" : "false");
}

int64_t rt_raw_f64_to_string(double value)
{
    int64_t iv = (int64_t)value;
    char buf[32];
    int pos = 0;
    if (iv < 0) { buf[pos++] = '-'; iv = -iv; }
    char tmp[24];
    int tp = 0;
    if (iv == 0) tmp[tp++] = '0';
    while (iv > 0 && tp < 23) { tmp[tp++] = (char)('0' + (iv % 10)); iv /= 10; }
    while (tp > 0) buf[pos++] = tmp[--tp];
    buf[pos] = '\0';
    return (int64_t)rt_string_from_cstr(buf);
}

/* A user enum variant named `None`. The larger hdr.size marks it; the
 * RuntimeEnum layout the other accessors read is unchanged. */
typedef struct {
    RuntimeEnum base;
    uint64_t    named_none;
} NamedNoneEnum;

int64_t rt_enum_new_none(int32_t enum_id, int32_t discriminant, int64_t payload)
{
    NamedNoneEnum *e = (NamedNoneEnum *)malloc(sizeof(NamedNoneEnum));
    if (!e) return NIL_VALUE;
    e->base.hdr.type = HEAP_ENUM;
    e->base.hdr.size = (uint32_t)sizeof(NamedNoneEnum);
    e->base.enum_id = (uint32_t)enum_id;
    e->base.discriminant = (uint32_t)discriminant;
    e->base.payload = (RuntimeValue)payload;
    e->named_none = 1;
    return (int64_t)ENCODE_PTR(e);
}

/* 1 for nil, Option None or a user `None` variant */
int8_t rt_is_none_variant(int64_t value)
{
    if (IS_NIL((RuntimeValue)value)) return 1;
    RuntimeEnum *e = _rt_enum_cast((RuntimeValue)value);
    if (!e) return 0;
    if (e->hdr.size == (uint32_t)sizeof(NamedNoneEnum) &&
        ((NamedNoneEnum *)e)->named_none == 1) return 1;
    return e->enum_id == 1u && rt_is_none((RuntimeValue)value) ? 1 : 0;
}

/* Option payload; any other value, including a user enum or a Result, is
 * returned unchanged (hosted: runtime_native.c). */
int64_t rt_unwrap_or_self(int64_t value)
{
    RuntimeEnum *e = _rt_enum_cast((RuntimeValue)value);
    if (e && e->enum_id == 1u) return (int64_t)e->payload;
    return value;
}

int64_t rt_is_interpreter_runtime(void) { return 0; }

#include "../../common/boot/baremetal_index_stop.h"

/* Address and length: so compiled code passes a text to this function in every kernel.
 * A tagged text goes through panic(). Both numbers can be wrong when a kernel stops, so at
 * most 4096 bytes are read, and only from the memory of the kernel image, which has the heap. */
__attribute__((noreturn)) void rt_panic(const char *text, int64_t len)
{
    uintptr_t from = (uintptr_t)text, end = (uintptr_t)_kernel_end;
    panic_begin("[PANIC] ");
    if (from >= (uintptr_t)_start && from < end) {
        uint64_t count = len < 0 ? 0 : (uint64_t)len;
        if (count > 4096) count = 4096;
        if (count > end - from) count = end - from;
        for (uint64_t i = 0; i < count; i++) serial_putchar(text[i]);
    } else {
        serial_puts("no text at "); serial_put_hex(from);
    }
    panic_halt();
}
#define PANIC_WITH(text) rt_panic(text, (int64_t)sizeof(text) - 1)

void panic(RuntimeValue message)
{
    RuntimeString *s = IS_HEAP(message) ? (RuntimeString *)DECODE_PTR(message) : NULL;
    if (s && s->hdr.type == HEAP_STRING) rt_panic(s->data, (int64_t)s->len);
    PANIC_WITH("<non-string>");
}

int64_t __simple_rt_string_byte_at(int64_t str, int64_t index)
{
    return rt_string_byte_at(str, index); /* tagged or raw C string */
}

#include "../../common/boot/text_code_at.h"

/* Counts characters, as len() of a text does in code that calls this. */
int64_t __simple_rt_string_char_code_at(int64_t str, int64_t index)
{
    const char *p = (const char *)0;
    uint64_t len = 0;
    return _rt_str_view(str, &p, &len) ? simpleos_text_code_at(p, len, index) : 0;
}

int64_t spl_str_ptr(const char *s) { return (int64_t)(uintptr_t)s; }

char *spl_str_slice(const char *s, int64_t start, int64_t end)
{
    if (!s) return (char *)"";
    int64_t len = 0;
    while (s[len]) len++;
    if (start < 0) start = 0;
    if (end > len) end = len;
    if (end < start) end = start;
    int64_t n = end - start;
    char *out = (char *)malloc((size_t)n + 1);
    if (!out) return (char *)"";
    for (int64_t i = 0; i < n; i++) out[i] = s[start + i];
    out[n] = '\0';
    return out;
}

uint64_t rt_arm64_array_items_ptr(uint64_t arr_ptr)
{
    RuntimeArray *a = (RuntimeArray *)(uintptr_t)arr_ptr;
    if (!arm64_heap_contains(a, sizeof(RuntimeArray)) || a->hdr.type != HEAP_ARRAY || !_arm64_arr_has_items(a)) {
        return 0ULL;
    }
    return (uint64_t)(uintptr_t)a->items;
}

int64_t rt_arm64_array_len_ptr(uint64_t arr_ptr)
{
    RuntimeArray *a = (RuntimeArray *)(uintptr_t)arr_ptr;
    if (!arm64_heap_contains(a, sizeof(RuntimeArray)) || a->hdr.type != HEAP_ARRAY) {
        return 0;
    }
    return (int64_t)a->len;
}

__attribute__((weak))
int64_t rt_array_data_ptr(int64_t arr)
{
    RuntimeArray *a = _arm64_as_arr(arr);
    if (!a || !_arm64_arr_has_items(a)) return 0;
    return (int64_t)(uintptr_t)a->items;
}

int64_t rt_array_bytes_basis_ptr(int64_t arr) { return rt_array_data_ptr(arr); }

int64_t rt_array_bytes_basis_len(int64_t arr)
{
    RuntimeArray *a = _arm64_as_arr(arr);
    return a ? (int64_t)a->len : 0;
}

void rt_array_free(int64_t arr)
{
    RuntimeArray *a = _arm64_as_arr(arr);
    if (!a) return;
#ifdef SIMPLEOS_ARM64_HOSTED_ARRAY_ABI
    if (a->items) {
        free(a->items);
        a->items = (RuntimeValue *)0;
    }
    a->len = 0;
    a->cap = 0;
#else
    a->hdr.type = 0;
    a->len = 0;
    a->cap = 0;
    free(a);
#endif
}

int64_t rt_bytes_alloc(int64_t len)
{
    if (len < 0) rt_heap_exhausted((size_t)-1);
    return (int64_t)rt_array_repeat((RuntimeValue)0, (RuntimeValue)len);
}

int8_t rt_array_extend_i64(int64_t dst, int64_t src, int64_t count)
{
    RuntimeArray *sa = _arm64_as_arr(src);
    if (!sa) return 0;
    int64_t n = (count < 0 || count > (int64_t)sa->len) ? (int64_t)sa->len : count;
    RuntimeValue cur = (RuntimeValue)dst;
    for (int64_t i = 0; i < n; i++) {
        cur = rt_array_push(cur, sa->items[i]);
    }
    return 1;
}

/* The hosted runtime prints this and exits; a kernel stops. */
__attribute__((noreturn)) void rt_array_range_fail(void)
{
    serial_puts("[PANIC] fill_span out of range\r\n");
    for (;;) __asm__ volatile("wfi");
}

__attribute__((weak))
int64_t rt_array_fill_span(int64_t dst, int64_t dst_off, int64_t count, int64_t val)
{
    if (count <= 0) return 0;
    RuntimeArray *da = _arm64_as_arr(dst);
    if (!da || !_arm64_arr_has_items(da)) return -1;
    if (dst_off < 0 || (uint64_t)count > da->len || (uint64_t)dst_off > da->len - (uint64_t)count)
        rt_array_range_fail();
    volatile RuntimeValue *slots = (volatile RuntimeValue *)da->items + dst_off;
    RuntimeValue slot = rt_value_int((RuntimeValue)val);
    for (int64_t i = 0; i < count; i++) slots[i] = slot;
    __sync_synchronize();
    return count;
}

int8_t rt_array_set_len_known(int64_t array, int64_t len)
{
    RuntimeArray *a = _arm64_as_arr(array);
    if (!a || len < 0 || (uint64_t)len > a->cap) return 0;
    a->len = (uint32_t)len;
    return 1;
}

/* Copies count elements. Returns count; a range that does not fit copies nothing
 * and gives -1 and a message. The two ranges may overlap. */
int64_t rt_array_write_span(int64_t dst, int64_t src, int64_t dst_off, int64_t src_off, int64_t count)
{
    if (count <= 0) return 0;
    RuntimeArray *d = _arm64_as_arr(dst);
    RuntimeArray *s = _arm64_as_arr(src);
    /* Compared with len - count, so that no offset or count can wrap. */
    if (!d || !s || !_arm64_arr_has_items(d) || !_arm64_arr_has_items(s) || dst_off < 0 || src_off < 0 || (uint64_t)count > d->len || (uint64_t)count > s->len ||
        (uint64_t)dst_off > d->len - (uint64_t)count || (uint64_t)src_off > s->len - (uint64_t)count) {
        serial_puts("[rt-array] write_span refused\r\n");
        return -1;
    }
    __builtin_memmove(d->items + dst_off, s->items + src_off, (size_t)count * sizeof(RuntimeValue));
    return count;
}

int64_t rt_array_join_any(int64_t arr, int64_t sep)
{
    RuntimeArray *a = _arm64_as_arr(arr);
    if (!a || a->len == 0) return (int64_t)rt_string_from_cstr("");
    const char *sp_ptr = (const char *)0;
    uint64_t sp_len = 0;
    _rt_str_view((RuntimeValue)sep, &sp_ptr, &sp_len);
    size_t total = 0;
    for (uint64_t i = 0; i < a->len; i++) {
        const char *ep = (const char *)0;
        uint64_t el = 0;
        if (_rt_str_view(a->items[i], &ep, &el)) total += (size_t)el;
        if (i + 1 < a->len) total += (size_t)sp_len;
    }
    RuntimeString *r = (RuntimeString *)malloc(sizeof(RuntimeString) + total + 1);
    if (!r) return (int64_t)rt_string_from_cstr("");
    r->hdr.type = HEAP_STRING;
    r->hdr.size = (uint32_t)(sizeof(RuntimeString) + total + 1);
    r->len = (uint32_t)total;
    size_t pos = 0;
    for (uint64_t i = 0; i < a->len; i++) {
        const char *ep = (const char *)0;
        uint64_t el = 0;
        if (_rt_str_view(a->items[i], &ep, &el) && el > 0) {
            memcpy(r->data + pos, ep, (size_t)el);
            pos += (size_t)el;
        }
        if (i + 1 < a->len && sp_ptr && sp_len > 0) {
            memcpy(r->data + pos, sp_ptr, (size_t)sp_len);
            pos += (size_t)sp_len;
        }
    }
    r->data[pos] = '\0';
    return (int64_t)ENCODE_PTR(r);
}

int64_t rt_sort(int64_t arr)
{
    RuntimeArray *a = _arm64_as_arr(arr);
    if (!a || a->len <= 1) return arr;
    for (uint64_t i = 1; i < a->len; i++) {
        RuntimeValue key = a->items[i];
        int64_t kv = _arm64_unbox_i64(key);
        uint64_t j = i;
        while (j > 0 && _arm64_unbox_i64(a->items[j - 1]) > kv) {
            a->items[j] = a->items[j - 1];
            j--;
        }
        a->items[j] = key;
    }
    return arr;
}

int64_t rt_ptr_read_i32(int64_t addr, int64_t off) { return (int64_t)*(volatile int32_t *)(uintptr_t)(addr + off); }
int64_t rt_ptr_read_i64(int64_t addr, int64_t off) { return *(volatile int64_t *)(uintptr_t)(addr + off); }
void rt_ptr_write_i32(int64_t addr, int64_t off, int64_t v) { *(volatile int32_t *)(uintptr_t)(addr + off) = (int32_t)v; }
void rt_ptr_write_i64(int64_t addr, int64_t off, int64_t v) { *(volatile int64_t *)(uintptr_t)(addr + off) = v; }
void rt_ptr_write_u8(int64_t addr, int64_t off, int64_t v) { *(volatile uint8_t *)(uintptr_t)(addr + off) = (uint8_t)v; }

int64_t rt_u32s_from_raw(int64_t addr, int64_t count)
{
    if (addr == 0 || count <= 0 || count > 0x1000000) return (int64_t)rt_array_new((RuntimeValue)1);
    RuntimeArray *a = _arm64_array_alloc((size_t)count);
    if (!a || (uint64_t)a->cap < (uint64_t)count) return (int64_t)rt_array_new((RuntimeValue)1);
    const uint32_t *src = (const uint32_t *)(uintptr_t)addr;
    for (int64_t i = 0; i < count; i++) a->items[i] = ENCODE_INT(src[i]);
    a->len = (uint32_t)count;
    return (int64_t)ENCODE_PTR(a);
}

int64_t rt_write_u32s_to_raw(int64_t addr, int64_t arr, int64_t count)
{
    RuntimeArray *a = _arm64_as_arr(arr);
    if (addr == 0 || !a) return 0;
    int64_t n = (count < 0 || count > (int64_t)a->len) ? (int64_t)a->len : count;
    uint32_t *dst = (uint32_t *)(uintptr_t)addr;
    for (int64_t i = 0; i < n; i++) dst[i] = (uint32_t)_arm64_unbox_i64(a->items[i]);
    return n;
}

/* free() leaves an address alone that starts no live block, as rt_free of x86_64 does. */
void rt_free(int64_t p) { free((void *)(uintptr_t)p); }
void rt_sleep_nanos(int64_t ns) { (void)ns; __asm__ volatile("yield" ::: "memory"); }
int64_t rt_time_now_micros(void)
{
    uint64_t cnt = 0, frq = 0;
    __asm__ volatile("mrs %0, cntpct_el0" : "=r"(cnt));
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(frq));
    if (frq == 0) frq = 62500000ULL;
    return (int64_t)((cnt * 1000000ULL) / frq);
}
int64_t rt_signal_check(void) { return 0; }
int64_t rt_atexit_check(void) { return 0; }
int64_t rt_env_remove(int64_t k) { (void)k; return 0; }
int64_t spl_thread_cpu_count(void) { return 1; }

int64_t rt_atomic_int_new(int64_t v)
{
    int64_t *p = (int64_t *)malloc(sizeof(int64_t));
    if (!p) return 0;
    *p = v;
    return (int64_t)(uintptr_t)p;
}
int64_t rt_atomic_int_load(int64_t h) { return h ? *(volatile int64_t *)(uintptr_t)h : 0; }
void rt_atomic_int_store(int64_t h, int64_t v) { if (h) *(volatile int64_t *)(uintptr_t)h = v; }
int64_t rt_atomic_int_fetch_add(int64_t h, int64_t d)
{
    if (!h) return 0;
    int64_t *p = (int64_t *)(uintptr_t)h;
    int64_t old = *p;
    *p = old + d;
    return old;
}
int64_t rt_atomic_int_compare_exchange(int64_t h, int64_t expected, int64_t desired)
{
    if (!h) return 0;
    int64_t *p = (int64_t *)(uintptr_t)h;
    if (*p == expected) { *p = desired; return 1; }
    return 0;
}

void rt_atomic_int_free(int64_t h) { free((void *)(uintptr_t)h); }

/* The kernel is compiled code: nothing in it runs from a JIT. */
_Bool rt_is_jit_runtime(void) { return 0; }

/* Raw position, or -1. An array compares its elements as `==` does; anything
 * else is a text, and -1 when it is no text either. */
RuntimeValue rt_index_of(RuntimeValue receiver, RuntimeValue needle)
{
    if (!rt_is_array(receiver)) return rt_string_find(receiver, needle);
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(receiver);
    for (uint64_t i = 0; i < a->len; i++)
        if (rt_native_eq(a->items[i], needle)) return (RuntimeValue)i;
    return -1;
}

/* `.find(x)` where the compiler does not know the type of the receiver: the same position
 * as rt_index_of, as on x86_64. An array searched with a function answers the element
 * instead; rt_array_find, which is not written yet, says so and stops. */
RuntimeValue rt_find(RuntimeValue receiver, RuntimeValue needle)
{
    if (rt_is_array(receiver) && rt_closure_func_ptr(needle)) return rt_array_find(receiver, needle);
    return rt_index_of(receiver, needle);
}

RuntimeValue rt_value_is_array(RuntimeValue v) { return rt_is_array(v); }

/* -1 for a value that is no tuple, as in runtime_native.c. */
int64_t rt_tuple_len(int64_t tuple)
{
    if (!IS_HEAP(tuple)) return -1;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(tuple);
    if (!arm64_heap_contains(a, sizeof(RuntimeArray)) || a->hdr.type != HEAP_ARRAY) return -1;
    return (int64_t)a->len;
}

int64_t rt_value_not_callable(RuntimeValue callee)
{
    (void)callee;
    PANIC_WITH("call of a value that is not a function");
    return 0;
}

/* value_runtime_owner.c has the same function. A minimal image is linked
 * without that file, so this one is weak. */
__attribute__((weak)) RuntimeValue rt_raw_i64_to_string(RuntimeValue raw)
{
    if (raw >= 0) return rt_raw_u64_to_string(raw);
    RuntimeValue digits = rt_raw_u64_to_string((RuntimeValue)(0 - (uint64_t)raw));
    return rt_string_concat(rt_string_from_cstr("-"), digits);
}

/* --- ARM64 NEON SIMD & Framebuffer Fast Paths --- */
static int64_t g_arm64_neon_simd_hits = 0;

int64_t rt_simd_has_neon(void) { return 1; }
int64_t rt_simd_has_avx2(void) { return 0; }
int64_t rt_simd_has_sse(void)  { return 0; }
int64_t rt_simd_has_rvv(void)  { return 0; }
int64_t rt_simd_engine2d_neon_hits(void) { return g_arm64_neon_simd_hits; }

void rt_fb_fill32(uint64_t dst_addr, uint64_t pixel_count, uint64_t color)
{
    if (dst_addr == 0 || pixel_count == 0) return;
    uint32_t *dst = (uint32_t *)(uintptr_t)dst_addr;
    uint32_t c = (uint32_t)color;
    uint64_t i = 0;
#if defined(__aarch64__)
    if (pixel_count >= 4) {
        uint64_t chunks = pixel_count >> 2;
        uint32_t *p = dst;
        __asm__ volatile(
            "dup v0.4s, %w[px]\n"
            "1:\n"
            "st1 {v0.4s}, [%[ptr]], #16\n"
            "subs %[cnt], %[cnt], #1\n"
            "b.ne 1b\n"
            : [ptr] "+r"(p), [cnt] "+r"(chunks)
            : [px] "r"(c)
            : "v0", "cc", "memory");
        i = pixel_count & ~3ULL;
        g_arm64_neon_simd_hits++;
    }
#endif
    for (; i < pixel_count; i++) dst[i] = c;
}

void rt_fb_blit32(uint64_t dst_addr, uint64_t dst_stride_pixels,
                  uint64_t src_addr, uint64_t src_stride_pixels,
                  uint64_t width, uint64_t height)
{
    if (!dst_addr || !src_addr || !width || !height) return;
    uint32_t *dst = (uint32_t *)(uintptr_t)dst_addr;
    const uint32_t *src = (const uint32_t *)(uintptr_t)src_addr;
    for (uint64_t y = 0; y < height; y++) {
        memcpy(dst + y * dst_stride_pixels, src + y * src_stride_pixels, (size_t)(width * 4ULL));
    }
}

static inline uint32_t _arm64_blend_argb_u32(uint32_t dst_px, uint32_t src_px)
{
    return _arm64_blend_pixel(src_px, dst_px);
}

int64_t rt_engine2d_simd_fill_span_u32(int64_t dst, int64_t offset, int64_t count, int64_t color)
{
    RuntimeArray *da = _arm64_as_arr(dst);
    if (!da || !_arm64_arr_has_items(da) || offset < 0 || count <= 0 || (uint64_t)offset >= (uint64_t)da->len) return dst;
    uint64_t avail = (uint64_t)da->len - (uint64_t)offset;
    uint64_t n = (uint64_t)count < avail ? (uint64_t)count : avail;
    RuntimeValue tv = ENCODE_INT((uint32_t)color);
    for (uint64_t i = 0; i < n; i++) da->items[(uint64_t)offset + i] = tv;
    g_arm64_neon_simd_hits++;
    return dst;
}

int64_t rt_engine2d_simd_fill_row_u32(int64_t count, int64_t color)
{
    if (count < 0) count = 0;
    g_arm64_neon_simd_hits++;
    return (int64_t)rt_array_repeat(ENCODE_INT((uint32_t)color), (RuntimeValue)count);
}

int64_t rt_engine2d_simd_copy_row_u32(int64_t src)
{
    RuntimeArray *sa = _arm64_as_arr(src);
    if (!sa || sa->len == 0 || !_arm64_arr_has_items(sa)) return (int64_t)rt_array_new((RuntimeValue)1);
    RuntimeArray *da = _arm64_array_alloc((size_t)sa->len);
    if (!da || !_arm64_arr_has_items(da) || (uint64_t)da->cap < (uint64_t)sa->len) return (int64_t)rt_array_new((RuntimeValue)1);
    memcpy(da->items, sa->items, (size_t)sa->len * sizeof(RuntimeValue));
    da->len = sa->len;
    g_arm64_neon_simd_hits++;
    return (int64_t)ENCODE_PTR(da);
}

int64_t rt_engine2d_simd_blend_span_u32(int64_t dst, int64_t dst_off, int64_t src, int64_t src_off, int64_t count)
{
    RuntimeArray *da = _arm64_as_arr(dst);
    RuntimeArray *sa = _arm64_as_arr(src);
    if (!da || !sa || !_arm64_arr_has_items(da) || !_arm64_arr_has_items(sa) || dst_off < 0 || src_off < 0 || count <= 0) return dst;
    if ((uint64_t)dst_off >= (uint64_t)da->len || (uint64_t)src_off >= (uint64_t)sa->len) return dst;
    uint64_t n = (uint64_t)count;
    uint64_t avail_dst = (uint64_t)da->len - (uint64_t)dst_off;
    uint64_t avail_src = (uint64_t)sa->len - (uint64_t)src_off;
    if (n > avail_dst) n = avail_dst;
    if (n > avail_src) n = avail_src;
    for (uint64_t i = 0; i < n; i++) {
        uint32_t dp = _arm64_unbox_pixel(da->items[(uint64_t)dst_off + i]);
        uint32_t sp = _arm64_unbox_pixel(sa->items[(uint64_t)src_off + i]);
        da->items[(uint64_t)dst_off + i] = ENCODE_INT(_arm64_blend_argb_u32(dp, sp));
    }
    g_arm64_neon_simd_hits++;
    return dst;
}

int64_t rt_engine2d_simd_blend_row_u32(int64_t dst, int64_t src)
{
    RuntimeArray *da = _arm64_as_arr(dst);
    RuntimeArray *sa = _arm64_as_arr(src);
    if (!da || !sa) return dst;
    int64_t n = (int64_t)(da->len < sa->len ? da->len : sa->len);
    return rt_engine2d_simd_blend_span_u32(dst, 0, src, 0, n);
}

int64_t rt_engine2d_simd_blend_const_span_u32(int64_t dst, int64_t offset, int64_t count, int64_t const_color)
{
    RuntimeArray *da = _arm64_as_arr(dst);
    if (!da || !_arm64_arr_has_items(da) || offset < 0 || count <= 0 || (uint64_t)offset >= (uint64_t)da->len) return dst;
    uint64_t avail = (uint64_t)da->len - (uint64_t)offset;
    uint64_t n = (uint64_t)count < avail ? (uint64_t)count : avail;
    uint32_t sp = (uint32_t)const_color;
    uint32_t a = (sp >> 24) & 0xFFu;
    if (a == 0u) return dst;
    if (a == 255u) return rt_engine2d_simd_fill_span_u32(dst, offset, (int64_t)n, const_color);
    for (uint64_t i = 0; i < n; i++) {
        uint32_t dp = _arm64_unbox_pixel(da->items[(uint64_t)offset + i]);
        da->items[(uint64_t)offset + i] = ENCODE_INT(simpleos_blend_pixel(sp, dp, 1));
    }
    g_arm64_neon_simd_hits++;
    return dst;
}

/* --- RuntimeValue type predicates, enum metadata & scoped-object ABI --- */
int8_t rt_value_is_int(RuntimeValue v)
{
    return IS_INT(v) ? 1 : 0;
}

int8_t rt_value_is_bool(RuntimeValue v)
{
    return (v == TRUE_VALUE || v == FALSE_VALUE) ? 1 : 0;
}

int8_t rt_value_is_float(RuntimeValue v)
{
    return IS_FLOAT(v) ? 1 : 0;
}

void rt_enum_register_name(int32_t enum_id, int32_t discriminant, const uint8_t *name_ptr, int64_t name_len, int64_t arity)
{
    (void)enum_id;
    (void)discriminant;
    (void)name_ptr;
    (void)name_len;
    (void)arity;
}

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

/* Twins of the runtime_native.c functions of the same names. */
int64_t rt_string_slice_fresh(int64_t value, int64_t start, int64_t end, int64_t step)
{
    const char *p = (const char *)0;
    uint64_t size = 0;
    if (!_rt_str_view(value, &p, &size) || step != 1)
        return rt_slice_text_bytes(value, start, end, step);
    int64_t len = (int64_t)size;
    int64_t finish = end < 0 ? 0 : (end > len ? len : end);
    int64_t begin = start < 0 ? 0 : (start > finish ? finish : start);
    return rt_string_new((RuntimeValue)(uintptr_t)(p + begin), finish - begin);
}

/* Weak: text_runtime_shims.spl owns this symbol when an entry imports it. */
__attribute__((weak)) int64_t rt_text_is_ascii(int64_t value)
{
    const char *p = (const char *)0;
    uint64_t len = 0;
    if (!_rt_str_view(value, &p, &len)) return 0;
    for (uint64_t i = 0; i < len; i++)
        if ((uint8_t)p[i] > 0x7f) return 0;
    return 1;
}

/* Little-endian read; a negative index counts from the end, and any byte
 * outside the array makes the whole read 0. */
static uint64_t arm_bytes_le(int64_t value, int64_t idx, int64_t count)
{
    RuntimeArray *a = _arm64_as_arr(value);
    if (!a || !_arm64_arr_has_items(a)) return 0;
    if (idx < 0) idx += (int64_t)a->len;
    if (idx < 0 || (uint64_t)a->len < (uint64_t)count ||
        (uint64_t)idx > (uint64_t)a->len - (uint64_t)count) return 0;
    uint64_t out = 0;
    for (int64_t i = 0; i < count; i++)
        out |= ((uint64_t)_arm64_unbox_i64(a->items[idx + i]) & 0xff) << (8 * i);
    return out;
}
int64_t rt_typed_bytes_u8_unchecked(int64_t a, int64_t idx) { return (int64_t)arm_bytes_le(a, idx, 1); }
int64_t rt_typed_bytes_u32_le_at(int64_t a, int64_t idx) { return (int64_t)arm_bytes_le(a, idx, 4); }
int64_t rt_typed_bytes_u64_le_unchecked(int64_t a, int64_t idx) { return (int64_t)arm_bytes_le(a, idx, 8); }

/* Lead-byte walk, not validation: malformed input still yields a count. */
int64_t rt_utf8_count_codepoints(int64_t value)
{
    RuntimeArray *a = _arm64_as_arr(value);
    if (!a || (a->len > 0 && !_arm64_arr_has_items(a))) return 0;
    int64_t count = 0;
    for (uint64_t i = 0; i < a->len; count++) {
        uint64_t b = arm_bytes_le(value, (int64_t)i, 1);
        i += b < 0xc0 || b >= 0xf8 ? 1 : b < 0xe0 ? 2 : b < 0xf0 ? 3 : 4;
    }
    return count;
}

/* -1 when valid, else the offset of the first invalid or truncated sequence.
 * A non-array answers 0, as in runtime_native.c. */
int64_t rt_utf8_find_invalid(int64_t value)
{
    RuntimeArray *a = _arm64_as_arr(value);
    if (!a || (a->len > 0 && !_arm64_arr_has_items(a))) return 0;
    for (uint64_t i = 0; i < a->len;) {
        uint64_t b = arm_bytes_le(value, (int64_t)i, 1);
        uint64_t width = b < 0x80 ? 1 : b < 0xc2 ? 0 : b < 0xe0 ? 2 : b < 0xf0 ? 3 : b < 0xf5 ? 4 : 0;
        if (width == 0 || i + width > a->len) return (int64_t)i;
        for (uint64_t k = 1; k < width; k++) {
            uint64_t c = arm_bytes_le(value, (int64_t)(i + k), 1);
            uint64_t low = k > 1 ? 0x80 : b == 0xe0 ? 0xa0 : b == 0xf0 ? 0x90 : 0x80;
            uint64_t high = k > 1 ? 0xbf : b == 0xed ? 0x9f : b == 0xf4 ? 0x8f : 0xbf;
            if (c < low || c > high) return (int64_t)i;
        }
        i += width;
    }
    return -1;
}

#pragma clang attribute pop

/* Return the value through a barrier the optimiser cannot see through.
 * std.common.crypto.constant_time decides on this value, so a stub that
 * returned 0 would make every comparison of secrets succeed. */
long long rt_black_box(long long value)
{
    __asm__ volatile("" : "+r"(value) : : "memory");
    return value;
}

/* ---- entropy: the RNDR instruction (FEAT_RNG) ---- */

int64_t rt_entropy_hardware_ready(void)
{
    uint64_t features;
    __asm__ volatile("mrs %0, id_aa64isar0_el1" : "=r"(features));
    return (features >> 60) != 0;
}

/* RNDR sets Z when it has no random number. 0 after ten refusals, or on a CPU
 * without RNDR: there is no weaker source to fall back to. */
static int _rndr_word(uint64_t *value)
{
    for (int attempt = 0; rt_entropy_hardware_ready() && attempt < 10; attempt++) {
        uint64_t ok;
        __asm__ volatile("mrs %0, s3_3_c2_c4_0; cset %1, ne" : "=r"(*value), "=r"(ok) :: "cc");
        if (ok) return 1;
    }
    return 0;
}

/* The kernel stops without a random number. */
uint64_t rt_rndr(void)
{
    uint64_t value;
    if (_rndr_word(&value)) return value;
    serial_puts("FATAL: no hardware random numbers\r\n");
    for (;;) __asm__ volatile("wfe");
}

/* Fill `out` with `count` bytes from RNDR. Returns 0 and volatile-wipes `out`
 * when no source works or the source repeats itself. */
int simpleos_entropy_read(uint8_t *out, uint64_t count)
{
    uint64_t word = 0, previous = 0;
    int ok = _rndr_word(&previous);
    for (uint64_t i = 0; ok && i < count; i += 8) {
        ok = _rndr_word(&word) && word != previous;
        previous = word;
        for (uint64_t k = 0; ok && k < 8 && i + k < count; k++)
            out[i + k] = (uint8_t)(word >> (k * 8));
    }
    *(volatile uint64_t *)&word = 0;
    *(volatile uint64_t *)&previous = 0;
    if (!ok) {
        volatile uint8_t *wipe = (volatile uint8_t *)out;
        for (uint64_t i = 0; i < count; i++) wipe[i] = 0;
    }
    return ok;
}

/* `count` fresh bytes as [u8], or NIL when there is no source or it is stuck on
 * one value. At most 1 MiB, as in the hosted runtime. */
RuntimeValue rt_entropy_fill(uint64_t count)
{
    if (count > (1u << 20)) return NIL_VALUE;
    RuntimeValue result = rt_byte_array_new_len((RuntimeValue)count);
    if (result == NIL_VALUE) return NIL_VALUE;
    RuntimeArray *array = (RuntimeArray *)DECODE_PTR(result);
    uint8_t block[64];
    int ok = 1;
    for (uint64_t i = 0; ok && i < count; i += 64) {
        uint64_t size = count - i < 64 ? count - i : 64;
        ok = simpleos_entropy_read(block, size);
        for (uint64_t k = 0; ok && k < size; k++)
            array->items[i + k] = ENCODE_INT(block[k]);
        for (uint64_t k = 0; k < 64; k++) ((volatile uint8_t *)block)[k] = 0;
    }
    if (!ok) {
        for (uint64_t k = 0; k < count; k++)
            ((volatile RuntimeValue *)array->items)[k] = 0;
        free(array);
        return NIL_VALUE;
    }
    return result;
}

RuntimeValue rt_random_bytes(RuntimeValue count_rv)
{
    if (!IS_INT(count_rv)) return NIL_VALUE;
    int64_t count = (count_rv < 0)
        ? (int64_t)(~((~(uint64_t)count_rv) >> 3))
        : (int64_t)((uint64_t)count_rv >> 3);
    return count < 0 ? NIL_VALUE : rt_entropy_fill((uint64_t)count);
}

RuntimeValue rt_random_bytes_c(int64_t count)
{
    uint64_t probe = 0;
    if (!simpleos_entropy_read((uint8_t *)&probe, sizeof(probe))) {
        serial_puts("FATAL: no hardware random numbers\r\n");
        for (;;) __asm__ volatile("wfe");
    }
    *(volatile uint64_t *)&probe = 0;
    RuntimeValue result = count < 0 ? NIL_VALUE : rt_entropy_fill((uint64_t)count);
    return result == NIL_VALUE ? rt_byte_array_new_len(0) : result;
}

int64_t rt_random_i64(void)
{
    return (int64_t)rt_rndr();
}

RuntimeValue rt_random_hex(RuntimeValue len_rv)
{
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

#include "../../common/boot/baremetal_value_calls.h"
