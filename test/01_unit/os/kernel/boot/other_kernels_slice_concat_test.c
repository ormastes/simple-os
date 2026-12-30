/* Host unit test and benchmark for slice/concat/clone across the four
 * non-x86_64 boot runtimes:
 *   MODE_ARM64      (examples/simple_os/arch/arm64/boot/baremetal_stubs.c, FAM)
 *   MODE_ARM64_HOST (same, -DSIMPLEOS_ARM64_HOSTED_ARRAY_ABI)
 *   MODE_RV64_CORE  (examples/simple_os/arch/riscv64/boot/baremetal_runtime_core.inc.c)
 *   MODE_AARCH64    (examples/simple_os/arch/aarch64/boot/freestanding_runtime.c)
 *   MODE_RV64_FREE  (kernel/arch/riscv64/boot/freestanding_runtime.c)
 * Built and run by other_kernels_slice_concat_test.shs. */
#define _POSIX_C_SOURCE 200809L
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static jmp_buf g_exhaust_jmp;
static int g_exhaust_caught;
static size_t g_alloc_calls;

#if defined(MODE_ARM64) || defined(MODE_ARM64_HOST)
typedef int64_t RuntimeValue;
typedef struct { uint32_t type; uint32_t size; } HeapHeader;
#define HEAP_ARRAY  2u
#define HEAP_STRING 1u
#define NIL_VALUE   ((RuntimeValue)3)
#define IS_HEAP(v)  (((v) & 7LL) == 1LL)
#define ENCODE_PTR(p) ((RuntimeValue)((uintptr_t)(p) | 1ULL))
#define DECODE_PTR(v) ((void *)((uintptr_t)(v) & ~7ULL))
#define ENCODE_INT(n) ((RuntimeValue)((uint64_t)(int64_t)(n) << 3))
#define DECODE_INT(v) ((int64_t)(v) >> 3)

#ifdef SIMPLEOS_ARM64_HOSTED_ARRAY_ABI
typedef struct { HeapHeader hdr; uint64_t len; uint64_t cap; RuntimeValue *items; } RuntimeArray;
#else
typedef struct { HeapHeader hdr; uint32_t len; uint32_t cap; RuntimeValue items[]; } RuntimeArray;
#endif
typedef struct { HeapHeader hdr; uint32_t len; char data[]; } RuntimeString;

static unsigned char _heap[32 * 1024 * 1024];
static int arm64_heap_contains(const void *p, size_t n) { (void)n; return p != NULL; }
static int _arm64_arr_has_items(const RuntimeArray *a) {
#ifdef SIMPLEOS_ARM64_HOSTED_ARRAY_ABI
    return a && (a->cap == 0 || a->items != NULL);
#else
    return a != NULL;
#endif
}
static void rt_heap_exhausted(size_t n) { (void)n; g_exhaust_caught = 1; longjmp(g_exhaust_jmp, 1); }
static void serial_puts(const char *s) { (void)s; }
static void serial_put_dec(int64_t v) { (void)v; }
static void serial_puthex(uint64_t v) { (void)v; }
static uintptr_t g_array_ctor_caller_lr __attribute__((unused));
static RuntimeValue rt_string_slice(RuntimeValue v, RuntimeValue s, RuntimeValue e) { (void)v; (void)s; (void)e; return NIL_VALUE; }
static void *host_malloc(size_t n) { g_alloc_calls++; return malloc(n ? n : 1); }
#define malloc(n) host_malloc(n)
#include "extracted.c"
#undef malloc

static RuntimeValue make_filled(size_t n) {
    RuntimeValue a = rt_array_new((RuntimeValue)(n > 0 ? n : 1));
    for (size_t i = 0; i < n; i++) a = rt_array_push(a, ENCODE_INT((int64_t)(i * 7 + 3)));
    return a;
}
static size_t arr_len(RuntimeValue a) { return (size_t)((RuntimeArray *)DECODE_PTR(a))->len; }
static RuntimeValue arr_get(RuntimeValue a, size_t i) { return ((RuntimeArray *)DECODE_PTR(a))->items[i]; }
static void arr_set(RuntimeValue a, size_t i, RuntimeValue v) { ((RuntimeArray *)DECODE_PTR(a))->items[i] = v; }
static void *arr_buf(RuntimeValue a) { return (void *)((RuntimeArray *)DECODE_PTR(a))->items; }
static void test_overflow(void) {
    RuntimeArray fake;
    memset(&fake, 0, sizeof(fake));
    fake.hdr.type = HEAP_ARRAY;
    fake.len = 0xFFFFFFFFu;
    fake.cap = 0xFFFFFFFFu;
#ifdef SIMPLEOS_ARM64_HOSTED_ARRAY_ABI
    RuntimeValue dummy = 0;
    fake.items = &dummy;
#endif
    RuntimeValue fa = ENCODE_PTR(&fake);
    g_exhaust_caught = 0;
    if (setjmp(g_exhaust_jmp) == 0) {
        (void)rt_array_concat(fa, fa);
    }
    if (!g_exhaust_caught) {
        fprintf(stderr, "FAIL: arm64 concat overflow did not trigger rt_heap_exhausted\n");
        exit(1);
    }
}
static int test_extra(void) {
    RuntimeValue a = make_filled(64);
    RuntimeValue c = rt_array_clone(a);
    if (arr_len(c) != 64 || arr_buf(c) == arr_buf(a)) return 1;
    for (size_t i = 0; i < 64; i++) if (arr_get(c, i) != arr_get(a, i)) return 1;
    arr_set(c, 5, ENCODE_INT(999));
    if (arr_get(a, 5) == ENCODE_INT(999)) return 1;
    RuntimeValue r = rt_slice(a, 10, 20, 2);
    if (arr_len(r) != 5) return 1;
    for (size_t i = 0; i < 5; i++) if (arr_get(r, i) != arr_get(a, 10 + i * 2)) return 1;
    return 0;
}

#elif defined(MODE_RV64_CORE)
typedef int64_t RuntimeValue;
typedef struct { uint32_t type; uint32_t size; } HeapHeader;
#define HEAP_ARRAY  2u
#define HEAP_STRING 1u
#define NIL_VALUE   ((RuntimeValue)3)
#define IS_HEAP(v)  (((v) & 7LL) == 1LL)
#define ENCODE_PTR(p) ((RuntimeValue)((uintptr_t)(p) | 1ULL))
#define DECODE_PTR(v) ((void *)((uintptr_t)(v) & ~7ULL))
#define ENCODE_INT(n) ((RuntimeValue)((uint64_t)(int64_t)(n) << 3))
#define RV_HEAP_SIZE (64u * 1024u * 1024u)
typedef struct { HeapHeader hdr; uint64_t len; uint64_t cap; RuntimeValue *items; } RuntimeArray;
typedef struct { HeapHeader hdr; uint32_t len; char data[]; } RuntimeString;
static RuntimeValue *runtime_array_inline_items(RuntimeArray *a) { return (RuntimeValue *)(a + 1); }
static RuntimeValue *runtime_array_items(RuntimeArray *a) { return a->items ? a->items : runtime_array_inline_items(a); }
static uint64_t simpleos_raw_or_encoded_int(RuntimeValue v) { return ((v & 7LL) == 0) ? (uint64_t)((int64_t)v >> 3) : (uint64_t)v; }
static void rt_heap_exhausted(size_t n) { (void)n; g_exhaust_caught = 1; longjmp(g_exhaust_jmp, 1); }
static void *rv_alloc(size_t n) { g_alloc_calls++; return malloc(n ? n : 1); }
static RuntimeArray *simpleos_array_from_handle(RuntimeValue v) { return IS_HEAP(v) && ((HeapHeader *)DECODE_PTR(v))->type == HEAP_ARRAY ? (RuntimeArray *)DECODE_PTR(v) : NULL; }
static RuntimeValue rt_string_new(RuntimeValue data, RuntimeValue len) {
    uint32_t n = (uint32_t)len;
    RuntimeString *s = (RuntimeString *)rv_alloc(sizeof(RuntimeString) + n + 1);
    s->hdr.type = HEAP_STRING; s->hdr.size = (uint32_t)(sizeof(RuntimeString) + n + 1);
    s->len = n;
    if (n) memcpy(s->data, (const void *)(uintptr_t)data, n);
    s->data[n] = '\0';
    return ENCODE_PTR(s);
}
#include "extracted.c"

static RuntimeValue make_filled(size_t n) {
    RuntimeValue a = rt_array_new(ENCODE_INT((int64_t)(n > 0 ? n : 1)));
    for (size_t i = 0; i < n; i++) a = rt_array_push_handle(a, ENCODE_INT((int64_t)(i * 7 + 3)));
    return a;
}
static size_t arr_len(RuntimeValue a) { return (size_t)((RuntimeArray *)DECODE_PTR(a))->len; }
static RuntimeValue arr_get(RuntimeValue a, size_t i) { return runtime_array_items((RuntimeArray *)DECODE_PTR(a))[i]; }
static void arr_set(RuntimeValue a, size_t i, RuntimeValue v) { runtime_array_items((RuntimeArray *)DECODE_PTR(a))[i] = v; }
static void *arr_buf(RuntimeValue a) { return (void *)runtime_array_items((RuntimeArray *)DECODE_PTR(a)); }
static void test_overflow(void) {
    RuntimeArray fake;
    memset(&fake, 0, sizeof(fake));
    fake.hdr.type = HEAP_ARRAY;
    fake.len = UINT64_MAX - 1ULL;
    fake.cap = UINT64_MAX - 1ULL;
    RuntimeValue fa = ENCODE_PTR(&fake);
    g_exhaust_caught = 0;
    if (setjmp(g_exhaust_jmp) == 0) {
        (void)rt_array_concat(fa, fa);
    }
    if (!g_exhaust_caught) {
        fprintf(stderr, "FAIL: rv64 core concat overflow did not trigger rt_heap_exhausted\n");
        exit(1);
    }
}
static int test_extra(void) {
    RuntimeValue s = rt_string_new((RuntimeValue)(uintptr_t)"abcdef", 6);
    RuntimeValue sub = rt_slice(s, 1, 4, 1);
    RuntimeString *ss = (RuntimeString *)DECODE_PTR(sub);
    if (!ss || ss->len != 3 || memcmp(ss->data, "bcd", 3) != 0) return 1;
    RuntimeValue a = make_filled(64);
    RuntimeValue rev = rt_slice(a, 10, 4, -2);
    if (arr_len(rev) != 3 || arr_get(rev, 0) != arr_get(a, 10) || arr_get(rev, 2) != arr_get(a, 6)) return 1;
    RuntimeValue st3 = rt_slice(a, 0, 10, 3);
    if (arr_len(st3) != 4 || arr_get(st3, 3) != arr_get(a, 9)) return 1;
    return 0;
}

#elif defined(MODE_AARCH64) || defined(MODE_RV64_FREE)
typedef int64_t spl_i64;
typedef uint64_t spl_u64;
typedef uint32_t spl_u32;
typedef uint8_t spl_u8;
typedef struct RtHeapHeader { spl_u32 object_type; spl_u8 gc_flags; spl_u8 reserved; spl_u32 size; } RtHeapHeader;
#define RT_HEAP_ARRAY  2u
#define RT_HEAP_STRING 1u
#define RT_NIL         3LL
typedef struct RtString { RtHeapHeader header; spl_u64 len; char data[]; } RtString;
#ifdef MODE_AARCH64
typedef struct RtArray { RtHeapHeader header; spl_u32 len; spl_u32 capacity; spl_i64 data[]; } RtArray;
#else
typedef struct RtArray { RtHeapHeader header; spl_u64 len; spl_u64 capacity; spl_i64 *data; } RtArray;
#endif
static spl_i64 rt_nil(void) { return RT_NIL; }
static spl_i64 rt_heap(void *p) { return (spl_i64)((uintptr_t)p | 1ULL); }
static RtArray *rt_as_array(spl_i64 v) {
    if ((v & 7LL) != 1LL) return NULL;
    RtHeapHeader *h = (RtHeapHeader *)((uintptr_t)v & ~7ULL);
    return h->object_type == RT_HEAP_ARRAY ? (RtArray *)h : NULL;
}
static RtString *rt_as_string(spl_i64 v) {
    if ((v & 7LL) != 1LL) return NULL;
    RtHeapHeader *h = (RtHeapHeader *)((uintptr_t)v & ~7ULL);
    return h->object_type == RT_HEAP_STRING ? (RtString *)h : NULL;
}
static void rt_heap_header_init(RtHeapHeader *h, spl_u32 t, spl_u64 sz) {
    h->object_type = t; h->gc_flags = 0; h->reserved = 0; h->size = (spl_u32)sz;
}
static void rt_heap_exhausted(spl_u64 n) { (void)n; g_exhaust_caught = 1; longjmp(g_exhaust_jmp, 1); }
static spl_i64 rt_slots_size(spl_u64 base, spl_u64 count) { return (spl_i64)(base + count * sizeof(spl_i64)); }
static void *rt_alloc(spl_i64 n) { g_alloc_calls++; return malloc(n > 0 ? (size_t)n : 1); }
static spl_i64 rt_string_new(spl_i64 data, spl_i64 len) {
    RtString *s = (RtString *)rt_alloc((spl_i64)(sizeof(RtString) + (size_t)len + 1));
    rt_heap_header_init(&s->header, RT_HEAP_STRING, sizeof(RtString) + (size_t)len + 1);
    s->len = (spl_u64)len;
    if (len > 0) memcpy(s->data, (const void *)(uintptr_t)data, (size_t)len);
    s->data[len] = '\0';
    return rt_heap(s);
}
#ifdef MODE_RV64_FREE
static void rt_fill_nil(spl_i64 *d, spl_u64 from, spl_u64 to) { for (spl_u64 i = from; i < to; i++) d[i] = RT_NIL; }
static spl_i64 rt_seq_resolve_index(spl_i64 idx, spl_u64 len) {
    if (idx < 0) idx += (spl_i64)len;
    return (idx < 0 || (spl_u64)idx >= len) ? -1 : idx;
}
#endif
#include "extracted.c"

static spl_i64 make_filled(size_t n) {
    spl_i64 a = rt_array_new((spl_i64)(n > 0 ? n : 1));
    for (size_t i = 0; i < n; i++) {
#ifdef MODE_AARCH64
        a = rt_array_push(a, (spl_i64)(i * 7 + 3) << 3);
#else
        rt_array_push(a, (spl_i64)(i * 7 + 3) << 3);
#endif
    }
    return a;
}
static size_t arr_len(spl_i64 a) { return (size_t)rt_as_array(a)->len; }
static spl_i64 arr_get(spl_i64 a, size_t i) { return rt_as_array(a)->data[i]; }
static void arr_set(spl_i64 a, size_t i, spl_i64 v) { rt_as_array(a)->data[i] = v; }
static void *arr_buf(spl_i64 a) { return (void *)rt_as_array(a)->data; }
static void test_overflow(void) {
    RtArray fake;
    memset(&fake, 0, sizeof(fake));
    fake.header.object_type = RT_HEAP_ARRAY;
#ifdef MODE_AARCH64
    fake.len = 0xFFFFFFFFu;
    fake.capacity = 0xFFFFFFFFu;
#else
    fake.len = UINT64_MAX - 1ULL;
    fake.capacity = UINT64_MAX - 1ULL;
#endif
    spl_i64 fa = rt_heap(&fake);
    g_exhaust_caught = 0;
    if (setjmp(g_exhaust_jmp) == 0) {
        (void)rt_array_concat(fa, fa);
    }
    if (!g_exhaust_caught) {
        fprintf(stderr, "FAIL: freestanding concat overflow did not trigger rt_heap_exhausted\n");
        exit(1);
    }
}
static int test_extra(void) {
    spl_i64 s = rt_string_new((spl_i64)(uintptr_t)"abcdef", 6);
    spl_i64 sub = rt_slice(s, 1, 4, 1);
    RtString *ss = rt_as_string(sub);
    if (!ss || ss->len != 3 || memcmp(ss->data, "bcd", 3) != 0) return 1;
    spl_i64 a = make_filled(64);
    spl_i64 bs = rt_bytes_slice(a, 10, 20);
    if (arr_len(bs) != 20 || arr_buf(bs) == arr_buf(a)) return 1;
    for (size_t i = 0; i < 20; i++) if (arr_get(bs, i) != arr_get(a, 10 + i)) return 1;
    spl_i64 rev = rt_slice(a, 10, 4, -2);
    if (arr_len(rev) != 3 || arr_get(rev, 0) != arr_get(a, 10) || arr_get(rev, 2) != arr_get(a, 6)) return 1;
    spl_i64 st3 = rt_slice(a, 0, 10, 3);
    if (arr_len(st3) != 4 || arr_get(st3, 3) != arr_get(a, 9)) return 1;
    return 0;
}
#endif

static uint64_t now_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)ts.tv_nsec / 1000ULL;
}

int main(int argc, char **argv) {
    int bench_only = argc > 1 && strcmp(argv[1], "--bench") == 0;
    if (!bench_only) {
        int64_t a = make_filled(64), b = make_filled(32);
#if defined(MODE_ARM64) || defined(MODE_ARM64_HOST)
        int64_t sl = rt_array_slice(a, 8, 40);
#else
        int64_t sl = rt_slice(a, 8, 40, 1);
#endif
        if (arr_len(sl) != 32 || arr_buf(sl) == arr_buf(a)) {
            fprintf(stderr, "FAIL: slice len=%zu\n", sl == 3 ? 0 : arr_len(sl));
            return 1;
        }
        for (size_t i = 0; i < 32; i++) {
            if (arr_get(sl, i) != arr_get(a, 8 + i)) {
                fprintf(stderr, "FAIL: slice mismatch at %zu\n", i);
                return 1;
            }
        }
        arr_set(sl, 0, 0x12340);
        if (arr_get(a, 8) == 0x12340) {
            fprintf(stderr, "FAIL: slice aliased source\n");
            return 1;
        }
        int64_t cc = rt_array_concat(a, b);
        if (arr_len(cc) != 96 || arr_buf(cc) == arr_buf(a) || arr_buf(cc) == arr_buf(b)) {
            fprintf(stderr, "FAIL: concat len=%zu\n", arr_len(cc));
            return 1;
        }
        for (size_t i = 0; i < 64; i++) if (arr_get(cc, i) != arr_get(a, i)) return 1;
        for (size_t i = 0; i < 32; i++) if (arr_get(cc, 64 + i) != arr_get(b, i)) return 1;
        arr_set(cc, 0, 0x56780);
        if (arr_get(a, 0) == 0x56780) return 1;
        /* Self-hosted compilers copy a [u8] with rt_array_clone. */
        const size_t clone_sizes[] = { 0, 1, 64, 4096, (1u << 20) + 1 };
        for (size_t s = 0; s < sizeof clone_sizes / sizeof *clone_sizes; s++) {
            size_t n = clone_sizes[s];
            int64_t src = make_filled(n), dup = rt_array_clone(src);
            int same = dup != 3 && arr_len(dup) == n && arr_buf(dup) != arr_buf(src);
            for (size_t i = 0; same && i < n; i++) same = arr_get(dup, i) == arr_get(src, i);
            if (same && n) {
                arr_set(dup, n - 1, 0x56780);
                same = arr_get(src, n - 1) != 0x56780;
            }
            if (!same) {
                fprintf(stderr, "FAIL: clone of %zu elements\n", n);
                return 1;
            }
        }
        if (rt_array_clone(3) != 3) {
            fprintf(stderr, "FAIL: clone of nil\n");
            return 1;
        }
        if (test_extra() != 0) {
            fprintf(stderr, "FAIL: test_extra\n");
            return 1;
        }
        test_overflow();
        /* Verify single allocation per slice/concat on 4096 elements. */
        int64_t big1 = make_filled(4096), big2 = make_filled(2048);
        g_alloc_calls = 0;
#if defined(MODE_ARM64) || defined(MODE_ARM64_HOST)
        int64_t bsl = rt_array_slice(big1, 0, 4096);
        size_t slice_allocs = g_alloc_calls;
        g_alloc_calls = 0;
        int64_t bcc = rt_array_concat(big2, big2);
        size_t concat_allocs = g_alloc_calls;
#else
        int64_t bsl = rt_slice(big1, 0, 4096, 1);
        size_t slice_allocs = g_alloc_calls;
        g_alloc_calls = 0;
        int64_t bcc = rt_array_concat(big2, big2);
        size_t concat_allocs = g_alloc_calls;
#endif
        if (arr_len(bsl) != 4096 || arr_len(bcc) != 4096) return 1;
#if defined(MODE_ARM64_HOST) || defined(MODE_RV64_FREE)
        if (slice_allocs > 2 || concat_allocs > 2) {
            fprintf(stderr, "FAIL: too many allocs slice=%zu concat=%zu\n", slice_allocs, concat_allocs);
            return 1;
        }
#else
        if (slice_allocs != 1 || concat_allocs != 1) {
            fprintf(stderr, "FAIL: expected 1 alloc slice=%zu concat=%zu\n", slice_allocs, concat_allocs);
            return 1;
        }
#endif
    }
    int64_t ssrc = make_filled(4096);
    int64_t c1 = make_filled(2048), c2 = make_filled(2048);
    volatile int64_t sink = 0;
    uint64_t t0 = now_us();
    for (int it = 0; it < 500; it++) {
#if defined(MODE_ARM64) || defined(MODE_ARM64_HOST)
        sink += rt_array_slice(ssrc, 0, 4096);
#else
        sink += rt_slice(ssrc, 0, 4096, 1);
#endif
    }
    uint64_t t1 = now_us();
    for (int it = 0; it < 500; it++) {
        sink += rt_array_concat(c1, c2);
    }
    uint64_t t2 = now_us();
    (void)sink;
    printf("slice_us=%llu concat_us=%llu\n",
           (unsigned long long)(t1 - t0),
           (unsigned long long)(t2 - t1));
    return 0;
}
