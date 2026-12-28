/* Host C unit test for the riscv64 network-stack boot runtime symbols:
 *   rt_object_unscoped, rt_object_release_ok, rt_value_bool,
 *   rt_enum_release_fresh, rt_virtq_desc_write, rt_dma_bytes_to_array.
 *
 * Extracted directly from examples/simple_os/arch/riscv64/boot/
 *   baremetal_runtime_core.inc.c and baremetal_stubs.c
 * by rv64_net_runtime_syms_test.shs.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef intptr_t RuntimeValue;

#define TAG_MASK    ((uintptr_t)0x7)
#define TAG_INT     ((uintptr_t)0x0)
#define TAG_HEAP    ((uintptr_t)0x1)
#define TAG_FLOAT   ((uintptr_t)0x2)
#define TAG_SPECIAL ((uintptr_t)0x3)
#define NIL_VALUE   ((RuntimeValue)TAG_SPECIAL)
#define TRUE_VALUE  ((RuntimeValue)11)
#define FALSE_VALUE ((RuntimeValue)19)

#define ENCODE_INT(v) ((RuntimeValue)(((uint64_t)(int64_t)(v) << 3) | TAG_INT))
#define DECODE_INT(v) ((int64_t)(v) >> 3)
#define ENCODE_PTR(p) ((RuntimeValue)((uintptr_t)(p) | TAG_HEAP))
#define DECODE_PTR(v) ((void *)((uintptr_t)(v) & ~TAG_MASK))
#define IS_INT(v)     (((uintptr_t)(v) & TAG_MASK) == TAG_INT)
#define IS_HEAP(v)    (((uintptr_t)(v) & TAG_MASK) == TAG_HEAP)

#define HEAP_ARRAY 2U
#define HEAP_ENUM  7U

typedef struct {
    uint32_t type;
    uint32_t size;
} HeapHeader;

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

#define RV_HEAP_SIZE (4U * 1024U * 1024U)
static unsigned char g_test_heap[RV_HEAP_SIZE] __attribute__((aligned(16)));
static size_t g_test_heap_off = 0;

static void *rv_alloc(size_t size)
{
    size = (size + 15U) & ~(size_t)15U;
    if (size > RV_HEAP_SIZE - g_test_heap_off) return NULL;
    void *p = g_test_heap + g_test_heap_off;
    g_test_heap_off += size;
    return p;
}

__attribute__((noreturn)) static void rt_heap_exhausted(size_t bytes)
{
    fprintf(stderr, "FAIL: heap exhausted (%zu bytes)\n", bytes);
    exit(1);
}

static RuntimeValue *runtime_array_inline_items(RuntimeArray *a)
{
    return (RuntimeValue *)((unsigned char *)a + sizeof(RuntimeArray));
}

static RuntimeValue *runtime_array_items(RuntimeArray *a)
{
    if (!a) return NULL;
    return a->items ? a->items : runtime_array_inline_items(a);
}

static uint64_t simpleos_raw_or_encoded_int(RuntimeValue v)
{
    return IS_INT(v) ? (uint64_t)DECODE_INT(v) : (uint64_t)v;
}

#include "extracted.c"

static int g_checks = 0;
static int g_failures = 0;

static void expect_true(int cond, const char *msg)
{
    g_checks++;
    if (!cond) {
        fprintf(stderr, "FAIL: %s\n", msg);
        g_failures++;
    }
}

static uint16_t read_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t read_le32(const uint8_t *p)
{
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static void test_object_unscoped_and_release_ok(void)
{
    RuntimeEnum dummy_enum;
    memset(&dummy_enum, 0, sizeof(dummy_enum));
    dummy_enum.hdr.type = HEAP_ENUM;
    dummy_enum.hdr.size = sizeof(dummy_enum);
    RuntimeValue heap_val = ENCODE_PTR(&dummy_enum);

    expect_true(rt_object_unscoped(heap_val) == 1, "heap value is unscoped");
    expect_true(rt_object_unscoped(ENCODE_INT(0)) == 0, "int 0 is not heap");
    expect_true(rt_object_unscoped(ENCODE_INT(42)) == 0, "int 42 is not heap");
    expect_true(rt_object_unscoped(NIL_VALUE) == 0, "nil is not heap");
    expect_true(rt_object_unscoped(TRUE_VALUE) == 0, "true is not heap");
    expect_true(rt_object_unscoped(FALSE_VALUE) == 0, "false is not heap");
    expect_true(rt_object_unscoped((RuntimeValue)TAG_FLOAT) == 0, "float tag is not heap");

    expect_true(rt_object_release_ok(1) == 1, "token 1 allows release");
    expect_true(rt_object_release_ok(0) == 0, "token 0 refuses release");
    expect_true(rt_object_release_ok(-1) == 0, "token -1 refuses release");
    expect_true(rt_object_release_ok(2) == 0, "token 2 refuses release");
    expect_true(rt_object_release_ok(INT64_MAX) == 0, "INT64_MAX refuses release");
}

static void test_value_bool(void)
{
    expect_true(rt_value_bool(0) == FALSE_VALUE, "rt_value_bool(0) == FALSE_VALUE (19)");
    expect_true(rt_value_bool(1) == TRUE_VALUE, "rt_value_bool(1) == TRUE_VALUE (11)");
    expect_true(rt_value_bool(42) == TRUE_VALUE, "rt_value_bool(42) == TRUE_VALUE (11)");
    expect_true(rt_value_bool(-1) == TRUE_VALUE, "rt_value_bool(-1) == TRUE_VALUE (11)");
#ifdef HAS_VALUE_AS_BOOL
    expect_true(rt_value_as_bool(rt_value_bool(0)) == 0, "as_bool(bool(0)) == 0");
    expect_true(rt_value_as_bool(rt_value_bool(1)) == 1, "as_bool(bool(1)) == 1");
    expect_true(rt_value_as_bool(rt_value_bool(99)) == 1, "as_bool(bool(99)) == 1");
#endif
}

static void test_enum_release_fresh(void)
{
    RuntimeEnum e;
    e.hdr.type = HEAP_ENUM;
    e.hdr.size = sizeof(e);
    e.enum_id = 1;
    e.discriminant = 0;
    e.payload = ENCODE_INT(77);
    RuntimeValue wrapped = ENCODE_PTR(&e);

    expect_true(rt_enum_release_fresh(NIL_VALUE) == 0, "enum_release_fresh(nil) == 0");
    expect_true(rt_enum_release_fresh(ENCODE_INT(12)) == 0, "enum_release_fresh(int) == 0");
    expect_true(rt_enum_release_fresh(wrapped) == 0, "enum_release_fresh(heap enum) == 0");
    expect_true(e.hdr.type == HEAP_ENUM && e.payload == ENCODE_INT(77),
                "enum_release_fresh preserves enum contents");
}

static void test_virtq_desc_write(void)
{
    uint8_t ring[16 * 6];
    memset(ring, 0xA5, sizeof(ring));

    /* Fail safe on null base and overflowing index. */
    expect_true(rt_virtq_desc_write(0, 0, 0x11223344, 0x55667788, 64, 1, 2) == 0,
                "virtq_desc_write(base=0) returns 0 safely");
    expect_true(rt_virtq_desc_write((RuntimeValue)(uintptr_t)ring, (RuntimeValue)UINT64_MAX,
                                    1, 2, 3, 4, 5) == 0,
                "virtq_desc_write(overflow index) returns 0 safely");

    /* Write descriptors 0, 1, and 3 leaving 2, 4, and 5 as guard bytes. */
    RuntimeValue base = (RuntimeValue)(uintptr_t)ring;
    rt_virtq_desc_write(base, 0, 0x12345678ULL, 0x9ABCDEF0ULL, 16, 0x0001, 1);
    rt_virtq_desc_write(base, 1, 0xCAFEBABEULL, 0x00000001ULL, 1514, 0x0003, 3);
    rt_virtq_desc_write(base, 3, 0x00001000ULL, 0x00000000ULL, 1, 0x0002, 0);

    expect_true(read_le32(ring + 0) == 0x12345678U, "desc0 addr_lo");
    expect_true(read_le32(ring + 4) == 0x9ABCDEF0U, "desc0 addr_hi");
    expect_true(read_le32(ring + 8) == 16U, "desc0 len");
    expect_true(read_le16(ring + 12) == 0x0001U, "desc0 flags");
    expect_true(read_le16(ring + 14) == 1U, "desc0 next");

    expect_true(read_le32(ring + 16 + 0) == 0xCAFEBABEU, "desc1 addr_lo");
    expect_true(read_le32(ring + 16 + 4) == 0x00000001U, "desc1 addr_hi");
    expect_true(read_le32(ring + 16 + 8) == 1514U, "desc1 len");
    expect_true(read_le16(ring + 16 + 12) == 0x0003U, "desc1 flags");
    expect_true(read_le16(ring + 16 + 14) == 3U, "desc1 next");

    expect_true(read_le32(ring + 48 + 0) == 0x00001000U, "desc3 addr_lo");
    expect_true(read_le32(ring + 48 + 4) == 0x00000000U, "desc3 addr_hi");
    expect_true(read_le32(ring + 48 + 8) == 1U, "desc3 len");
    expect_true(read_le16(ring + 48 + 12) == 0x0002U, "desc3 flags");
    expect_true(read_le16(ring + 48 + 14) == 0U, "desc3 next");

    int untouched = 1;
    for (size_t i = 32; i < 48; i++) {
        if (ring[i] != 0xA5) untouched = 0;
    }
    for (size_t i = 64; i < sizeof(ring); i++) {
        if (ring[i] != 0xA5) untouched = 0;
    }
    expect_true(untouched, "adjacent descriptor guard bytes untouched");
}

static void check_dma_roundtrip(const uint8_t *src, size_t len, const char *label)
{
    RuntimeValue arr = rt_dma_bytes_to_array((RuntimeValue)(uintptr_t)src, (RuntimeValue)len);
    expect_true(IS_HEAP(arr), label);
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    expect_true(a != NULL && a->hdr.type == HEAP_ARRAY, "dma array header valid");
    expect_true(a->len == len, "dma array len matches");
    expect_true(a->cap >= len, "dma array cap >= len");

    uint8_t *roundtrip = (uint8_t *)malloc(len ? len : 1);
    expect_true(roundtrip != NULL, "malloc roundtrip buffer");
    RuntimeValue *slots = runtime_array_items(a);
    int slots_ok = 1;
    for (size_t i = 0; i < len; i++) {
        RuntimeValue v = slots[i];
        if (!IS_INT(v) || DECODE_INT(v) != (int64_t)src[i]) slots_ok = 0;
        if (rt_array_get(arr, (RuntimeValue)i) != ENCODE_INT((int64_t)src[i])) slots_ok = 0;
        roundtrip[i] = (uint8_t)(DECODE_INT(v) & 0xFF);
    }
    expect_true(slots_ok, "every 8-byte slot holds exact tagged byte");
    if (len > 0) {
        expect_true(memcmp(src, roundtrip, len) == 0, "DMA round-trip bytes identical");
        /* Mutating one slot must not corrupt neighbors or source DMA buffer. */
        uint8_t saved_src0 = src[0];
        uint8_t saved_next = len > 1 ? src[1] : 0;
        expect_true(rt_array_set(arr, 0, ENCODE_INT(0x5A)) == 1, "rt_array_set slot 0");
        expect_true(DECODE_INT(rt_array_get(arr, 0)) == 0x5A, "slot 0 updated");
        if (len > 1) {
            expect_true(DECODE_INT(rt_array_get(arr, 1)) == (int64_t)saved_next,
                        "slot 1 unaffected by slot 0 write");
        }
        expect_true(src[0] == saved_src0, "source DMA buffer unaffected");
    }
    free(roundtrip);
}

static void test_dma_bytes_to_array(void)
{
    RuntimeValue null_arr = rt_dma_bytes_to_array(0, 64);
    expect_true(IS_HEAP(null_arr) && ((RuntimeArray *)DECODE_PTR(null_arr))->len == 0,
                "dma_bytes_to_array(null) returns empty array");

    uint8_t one = 0xAB;
    RuntimeValue zero_arr = rt_dma_bytes_to_array((RuntimeValue)(uintptr_t)&one, 0);
    expect_true(IS_HEAP(zero_arr) && ((RuntimeArray *)DECODE_PTR(zero_arr))->len == 0,
                "dma_bytes_to_array(len=0) returns empty array");

    RuntimeValue huge_arr = rt_dma_bytes_to_array((RuntimeValue)(uintptr_t)&one, 0x100001ULL);
    expect_true(IS_HEAP(huge_arr) && ((RuntimeArray *)DECODE_PTR(huge_arr))->len == 0,
                "dma_bytes_to_array(len>1MiB) returns empty array");

    /* Lengths divisible by 8 specifically catch ENCODE_INT vs raw capacity bugs. */
    uint8_t buf8[8] = {0x00, 0x01, 0x7F, 0x80, 0xAA, 0x55, 0xFE, 0xFF};
    check_dma_roundtrip(buf8, sizeof(buf8), "dma roundtrip 8 bytes");

    uint8_t all_bytes[256];
    for (size_t i = 0; i < sizeof(all_bytes); i++) all_bytes[i] = (uint8_t)i;
    check_dma_roundtrip(all_bytes, sizeof(all_bytes), "dma roundtrip 0x00..0xFF");

    uint8_t eth_frame[1514];
    for (size_t i = 0; i < sizeof(eth_frame); i++) eth_frame[i] = (uint8_t)((i * 37U + 13U) & 0xFFU);
    check_dma_roundtrip(eth_frame, sizeof(eth_frame), "dma roundtrip 1514-byte Ethernet frame");
}

int main(void)
{
    test_object_unscoped_and_release_ok();
    test_value_bool();
    test_enum_release_fresh();
    test_virtq_desc_write();
    test_dma_bytes_to_array();
    if (g_failures != 0) {
        fprintf(stderr, "FAIL: %d/%d checks failed\n", g_failures, g_checks);
        return 1;
    }
    printf("PASS: %d checks\n", g_checks);
    return 0;
}
