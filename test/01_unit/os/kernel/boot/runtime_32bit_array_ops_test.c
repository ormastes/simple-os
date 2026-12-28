/* Freestanding 32-bit unit test for baremetal_arrays.h plus extracted
 * rt_array_set_len_known and rt_typed_words_u64_push from x86_32 and riscv32.
 * Exits 0 on PASS, or the failing check number (1..255) on FAIL. */
#include <stddef.h>
#include <stdint.h>

typedef uint64_t RuntimeValue;
typedef struct {
    uint32_t type;
    uint32_t size;
} HeapHeader;

#define HEAP_STRING 1U
#define HEAP_ARRAY  2U
#define TAG_MASK    ((uintptr_t)0x7)
#define TAG_HEAP    ((uintptr_t)0x1)
#define TAG_INT     ((uintptr_t)0x0)
#define NIL_VALUE   ((RuntimeValue)0x3)
#define IS_HEAP(v)  (((uintptr_t)(v) & TAG_MASK) == TAG_HEAP)
#define DECODE_PTR(v) ((void *)((uintptr_t)(v) & ~TAG_MASK))
#define ENCODE_PTR(p) ((RuntimeValue)(uintptr_t)(p) | TAG_HEAP)
#define ENCODE_INT(v) ((RuntimeValue)(((uint64_t)(int64_t)(v) << 3) | TAG_INT))

static uint8_t _heap[1 << 20] __attribute__((aligned(16)));
static size_t _heap_off;

static __attribute__((noreturn)) void sys_exit(int code)
{
    register int r0 __asm__("r0") = code;
    register int r7 __asm__("r7") = 248; /* exit_group on arm */
    __asm__ volatile("svc #0" : : "r"(r0), "r"(r7) : "memory");
    for (;;) { }
}

__attribute__((noreturn)) void rt_heap_exhausted(size_t sz)
{
    (void)sz;
    sys_exit(250);
}

void *malloc(size_t sz)
{
    sz = (sz + 15U) & ~(size_t)15U;
    if (sz > sizeof(_heap) - _heap_off) rt_heap_exhausted(sz);
    void *p = &_heap[_heap_off];
    _heap_off += sz;
    return p;
}

static RuntimeValue rt_native_eq(RuntimeValue a, RuntimeValue b)
{
    return a == b ? 1 : 0;
}

#define ARRAY_EQUAL(a, b) rt_native_eq(a, b)
#include "boot/baremetal_arrays.h"
#include "extracted_ops.c"

#define CHECK(cond, code) do { if (!(cond)) sys_exit(code); } while (0)
#define DIRTY(v) ((RuntimeValue)(0xdeadbeef00000000ULL | (uint32_t)(v)))

void _start(void)
{
    HeapHeader fake_str = { HEAP_STRING, 16 };
    RuntimeValue str_val = ENCODE_PTR(&fake_str);

    /* --- rt_array_set_len_known --- */
    RuntimeValue a = rt_array_new(8);
    RuntimeArray *ap = array_ptr((uintptr_t)a);
    CHECK(ap != NULL, 1);
    uint32_t cap = ap->cap;
    CHECK(cap >= 8U, 2);
    for (int64_t i = 0; i < 6; i++) {
        rt_array_push((uintptr_t)a, ENCODE_INT(i + 10));
    }
    CHECK(ap->len == 6U, 3);

    /* Shrink clears trailing slots to NIL_VALUE. */
    CHECK(rt_array_set_len_known(a, 2) == 1, 4);
    CHECK(ap->len == 2U, 5);
    CHECK(ap->items[0] == ENCODE_INT(10) && ap->items[1] == ENCODE_INT(11), 6);
    for (uint32_t i = 2; i < 6; i++) {
        CHECK(ap->items[i] == NIL_VALUE, 7);
    }

    /* Grow within capacity and set 0 / cap. */
    CHECK(rt_array_set_len_known(DIRTY(a), 5) == 1, 8);
    CHECK(ap->len == 5U, 9);
    CHECK(rt_array_set_len_known(a, (int64_t)cap) == 1, 10);
    CHECK(ap->len == cap, 11);
    CHECK(rt_array_set_len_known(a, 0) == 1, 12);
    CHECK(ap->len == 0U, 13);

    /* Reject out-of-range, > UINT32_MAX, and non-array handles without mutating len. */
    CHECK(rt_array_set_len_known(a, 3) == 1, 14);
    CHECK(rt_array_set_len_known(a, -1) == 0, 15);
    CHECK(rt_array_set_len_known(a, (int64_t)cap + 1) == 0, 16);
    CHECK(rt_array_set_len_known(a, 1LL << 32) == 0, 17);
    CHECK(rt_array_set_len_known(a, (int64_t)0x7fffffffffffffffULL) == 0, 18);
    CHECK(ap->len == 3U, 19);
    CHECK(rt_array_set_len_known(NIL_VALUE, 0) == 0, 20);
    CHECK(rt_array_set_len_known(0, 0) == 0, 21);
    CHECK(rt_array_set_len_known(ENCODE_INT(5), 0) == 0, 22);
    CHECK(rt_array_set_len_known(str_val, 0) == 0, 23);

    /* --- rt_typed_words_u64_push --- */
    CHECK(rt_typed_words_u64_push((uintptr_t)NIL_VALUE, 1) == 0, 30);
    CHECK(rt_typed_words_u64_push((uintptr_t)str_val, 1) == 0, 31);
    RuntimeValue w = rt_array_new(2);
    RuntimeArray *wp = array_ptr((uintptr_t)w);
    CHECK(wp != NULL, 32);
    const int64_t samples[10] = { 0, 1, 8, -3, 40, 320, 0x1000000008LL, 7, 9, -42 };
    for (int i = 0; i < 10; i++) {
        CHECK(rt_typed_words_u64_push((uintptr_t)w, samples[i]) == 1, 33);
    }
    CHECK(wp->len == 10U && wp->cap >= 10U, 34);
    for (int i = 0; i < 10; i++) {
        CHECK(wp->items[i] == ENCODE_INT(samples[i]), 35);
    }

    /* --- rt_array_insert --- */
    RuntimeValue b = rt_array_new(2);
    RuntimeArray *bp = array_ptr((uintptr_t)b);
    CHECK(bp != NULL, 40);
    CHECK(rt_array_insert(NIL_VALUE, 0, ENCODE_INT(1)) == 0, 41);
    CHECK(rt_array_insert(str_val, 0, ENCODE_INT(1)) == 0, 42);
    CHECK(rt_array_insert(b, -1, ENCODE_INT(1)) == 0, 43);
    CHECK(rt_array_insert(b, 1, ENCODE_INT(1)) == 0, 44);
    for (int64_t i = 0; i < 10; i++) {
        CHECK(rt_array_insert(DIRTY(b), (RuntimeValue)i, ENCODE_INT(i)) == 1, 45);
    }
    CHECK(rt_array_insert(b, 0, ENCODE_INT(100)) == 1, 46);
    CHECK(rt_array_insert(b, 5, ENCODE_INT(200)) == 1, 47);
    CHECK(bp->len == 12U, 48);
    CHECK(bp->items[0] == ENCODE_INT(100), 49);
    CHECK(bp->items[5] == ENCODE_INT(200), 50);
    CHECK(bp->items[6] == ENCODE_INT(4), 51);
    CHECK(bp->items[11] == ENCODE_INT(9), 52);

    /* --- rt_array_remove --- */
    CHECK(rt_array_remove(NIL_VALUE, 0) == NIL_VALUE, 60);
    CHECK(rt_array_remove(str_val, 0) == NIL_VALUE, 61);
    CHECK(rt_array_remove(b, -1) == NIL_VALUE, 62);
    CHECK(rt_array_remove(b, 12) == NIL_VALUE, 63);
    CHECK(bp->len == 12U, 64);
    CHECK(rt_array_remove(DIRTY(b), 5) == ENCODE_INT(200), 65);
    CHECK(bp->len == 11U && bp->items[11] == NIL_VALUE, 66);
    CHECK(rt_array_remove(b, 0) == ENCODE_INT(100), 67);
    CHECK(bp->len == 10U && bp->items[10] == NIL_VALUE, 68);
    CHECK(rt_array_remove(b, 9) == ENCODE_INT(9), 69);
    CHECK(bp->len == 9U && bp->items[9] == NIL_VALUE, 70);
    for (uint32_t i = 0; i < 9; i++) {
        CHECK(bp->items[i] == ENCODE_INT(i), 71);
    }

    /* --- rt_array_last_index_of --- */
    CHECK(rt_array_last_index_of(NIL_VALUE, ENCODE_INT(0)) == (RuntimeValue)-1, 80);
    CHECK(rt_array_last_index_of(str_val, ENCODE_INT(0)) == (RuntimeValue)-1, 81);
    CHECK(rt_array_last_index_of(b, ENCODE_INT(999)) == (RuntimeValue)-1, 82);
    CHECK(rt_array_last_index_of(b, ENCODE_INT(0)) == 0, 83);
    rt_array_push((uintptr_t)b, ENCODE_INT(3));
    CHECK(rt_array_last_index_of(DIRTY(b), ENCODE_INT(3)) == 9, 84);
    CHECK(rt_array_last_index_of(b, ENCODE_INT(8)) == 8, 85);

    sys_exit(0);
}
