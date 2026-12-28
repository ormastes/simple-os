/* Host unit test for _crypto_make_byte_array and Ed25519 array helpers
 * across 4 runtime ABI configurations:
 *   MODE_ARM64_HOST  (examples/simple_os/arch/arm64/boot/baremetal_stubs.c,
 *                     -DSIMPLEOS_ARM64_HOSTED_ARRAY_ABI)
 *   MODE_ARM64_FAM   (examples/simple_os/arch/arm64/boot/baremetal_stubs.c,
 *                     default FAM inline items[])
 *   MODE_X86_HELPER  (links real examples/simple_os/arch/x86_64/boot/ed25519_verify_helper.c)
 *   MODE_BM_ARRAYS32 (exercises SIMPLEOS_BAREMETAL_ARRAYS_H branch with RV_INT = int32_t)
 *
 * Built and run by crypto_byte_array_abi_test.shs. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (line %d)\n", (msg), __LINE__); \
        return 1; \
    } \
} while (0)

static const uint8_t TEST_SEED[32] = {
    0x9d,0x61,0xb1,0x9d,0xef,0xfd,0x5a,0x60,
    0xba,0x84,0x4a,0xf4,0x92,0xec,0x2c,0xc4,
    0x44,0x49,0xc5,0x69,0x7b,0x32,0x69,0x19,
    0x70,0x3b,0xac,0x03,0x1c,0xae,0x7f,0x60
};

static const uint8_t TEST_MSG[3] = { 0x48, 0x69, 0x21 }; /* "Hi!" */
static const uint8_t BAD_MSG[3]  = { 0x48, 0x69, 0x22 };

#if defined(MODE_ARM64_HOST) || defined(MODE_ARM64_FAM)

typedef int64_t RuntimeValue;
#define RV_INT int64_t
#define TAG_MASK 0x7ULL
#define TAG_INT  0x0ULL
#define TAG_HEAP 0x1ULL
#define TAG_SPECIAL 0x3ULL
#define ENCODE_INT(v) ((RuntimeValue)(((uint64_t)(int64_t)(v) << 3) | TAG_INT))
#define DECODE_INT(v) ((int64_t)((uint64_t)(v) >> 3))
#define ENCODE_PTR(p) ((RuntimeValue)((uint64_t)(uintptr_t)(p) | TAG_HEAP))
#define DECODE_PTR(v) ((void *)((uint64_t)(v) & ~TAG_MASK))
#define IS_INT(v)  (((uint64_t)(v) & TAG_MASK) == TAG_INT)
#define IS_HEAP(v) (((uint64_t)(v) & TAG_MASK) == TAG_HEAP)
#define NIL_VALUE  ((RuntimeValue)TAG_SPECIAL)
#define HEAP_ARRAY 2u

typedef struct {
    uint32_t type;
    uint32_t size;
} HeapHeader;

#ifdef SIMPLEOS_ARM64_HOSTED_ARRAY_ABI
typedef struct {
    HeapHeader hdr;
    uint64_t len;
    uint64_t cap;
    RuntimeValue *items;
} RuntimeArray;
#else
typedef struct {
    HeapHeader hdr;
    uint32_t len;
    uint32_t cap;
    RuntimeValue items[];
} RuntimeArray;
#endif

static unsigned char _heap[4 * 1024 * 1024];
static int arm64_heap_contains(const void *p, size_t n) { (void)n; return p != NULL; }
static int _arm64_arr_has_items(const RuntimeArray *a) {
#ifdef SIMPLEOS_ARM64_HOSTED_ARRAY_ABI
    return a && a->items != NULL;
#else
    return a != NULL;
#endif
}
static void rt_heap_exhausted(size_t n) {
    fprintf(stderr, "FAIL: unexpected heap exhaustion (%zu)\n", n);
    exit(1);
}
static void serial_puts(const char *s) { (void)s; }
static void serial_put_dec(int64_t v) { (void)v; }
static void serial_puthex(uint64_t v) { (void)v; }
static void *rt_object_alloc(size_t n) {
    /* Zero-fill so an unset hosted items pointer is deterministically NULL. */
    return calloc(1, n ? n : 1);
}

#include "extracted_alloc.c"
#include "extracted_crypto_new.h"
#define CRYPTO_ARRAY_HDR_TYPE(hdr_ptr) ((hdr_ptr)->type)
#include "../../../../../examples/simple_os/arch/shared/crypto_common.h"

static RuntimeValue make_rv(const uint8_t *src, uint32_t n) {
    return _crypto_make_byte_array(src, n);
}

static void free_test_rv(RuntimeValue rv) {
    if (!IS_HEAP(rv)) return;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(rv);
#ifdef SIMPLEOS_ARM64_HOSTED_ARRAY_ABI
    if (a->items) free(a->items);
#endif
    free(a);
}

int main(void) {
    _ed25519_init_consts();

    uint8_t exp_pk[32], exp_sk[64];
    _ed25519_create_keypair(TEST_SEED, exp_pk, exp_sk);

    RuntimeValue seed_rv = make_rv(TEST_SEED, 32);
    RuntimeValue msg_rv = make_rv(TEST_MSG, sizeof(TEST_MSG));
    RuntimeValue empty_rv = make_rv((const uint8_t *)"", 0);
    RuntimeValue bad_rv = make_rv(BAD_MSG, sizeof(BAD_MSG));
    CHECK(IS_HEAP(seed_rv) && IS_HEAP(msg_rv) && IS_HEAP(empty_rv) && IS_HEAP(bad_rv),
          "input byte arrays must be heap objects");

    RuntimeValue pk_rv = rt_ed25519_keypair_pk(seed_rv);
    CHECK(IS_HEAP(pk_rv), "rt_ed25519_keypair_pk returned non-heap");
    RuntimeArray *pk_arr = (RuntimeArray *)DECODE_PTR(pk_rv);
    CHECK(pk_arr->hdr.type == HEAP_ARRAY, "pk hdr.type must be HEAP_ARRAY");
    CHECK(pk_arr->len == 32 && pk_arr->cap >= 32, "pk len/cap invalid");
#ifdef SIMPLEOS_ARM64_HOSTED_ARRAY_ABI
    CHECK(pk_arr->items != NULL, "hosted pk->items must be non-NULL");
    CHECK((void *)pk_arr->items != (void *)(pk_arr + 1),
          "hosted pk->items must be out-of-line so rt_array_push can free it");
#endif
    for (uint32_t i = 0; i < 32; i++) {
        CHECK((uint8_t)DECODE_INT(pk_arr->items[i]) == exp_pk[i], "pk byte mismatch");
    }

    RuntimeValue sig_rv = rt_ed25519_sign_seed(seed_rv, msg_rv);
    CHECK(IS_HEAP(sig_rv), "rt_ed25519_sign_seed(msg) returned non-heap");
    RuntimeArray *sig_arr = (RuntimeArray *)DECODE_PTR(sig_rv);
    CHECK(sig_arr->hdr.type == HEAP_ARRAY && sig_arr->len == 64 && sig_arr->cap >= 64,
          "sig len/cap invalid");
#ifdef SIMPLEOS_ARM64_HOSTED_ARRAY_ABI
    CHECK(sig_arr->items != NULL, "hosted sig->items must be non-NULL");
#endif
    CHECK(rt_ed25519_verify(msg_rv, pk_rv, sig_rv) == 0, "valid sig rejected");
    CHECK(rt_ed25519_verify(bad_rv, pk_rv, sig_rv) != 0, "tampered msg accepted");

    /* Empty message sign+verify roundtrip (verifies len=0 handling). */
    RuntimeValue esig_rv = rt_ed25519_sign_seed(seed_rv, empty_rv);
    CHECK(IS_HEAP(esig_rv), "rt_ed25519_sign_seed(empty) returned non-heap");
    CHECK(rt_ed25519_verify(empty_rv, pk_rv, esig_rv) == 0, "empty-msg valid sig rejected");
    CHECK(rt_ed25519_verify(msg_rv, pk_rv, esig_rv) != 0, "empty-msg sig accepted non-empty");

    /* Force capacity growth via rt_array_push (frees old_items on hosted ABI). */
    pk_rv = rt_array_push(pk_rv, ENCODE_INT(0x55));
    CHECK(IS_HEAP(pk_rv), "rt_array_push returned non-heap");
    pk_arr = (RuntimeArray *)DECODE_PTR(pk_rv);
    CHECK(pk_arr->len == 33, "grown pk len must be 33");
    for (uint32_t i = 0; i < 32; i++) {
        CHECK((uint8_t)DECODE_INT(pk_arr->items[i]) == exp_pk[i], "grown pk byte corrupted");
    }
    CHECK((uint8_t)DECODE_INT(pk_arr->items[32]) == 0x55, "pushed byte mismatch");

#ifdef SIMPLEOS_ARM64_HOSTED_ARRAY_ABI
    /* Malformed array with len > 0 and items == NULL must fail closed. */
    RuntimeArray malformed;
    memset(&malformed, 0, sizeof(malformed));
    malformed.hdr.type = HEAP_ARRAY;
    malformed.len = 4;
    malformed.cap = 4;
    malformed.items = NULL;
    uint32_t out_len = 0;
    CHECK(_crypto_rv_to_bytes(ENCODE_PTR(&malformed), &out_len) == NULL,
          "_crypto_rv_to_bytes must reject NULL items");
    const uint8_t src4[4] = { 1, 2, 3, 4 };
    CHECK(_crypto_bytes_to_rv(src4, 4, ENCODE_PTR(&malformed)) == -1,
          "_crypto_bytes_to_rv must reject NULL items");
    CHECK(rt_sha512_hash(ENCODE_PTR(&malformed), 0) == -1,
          "rt_sha512_hash must reject NULL items");
#endif

    free_test_rv(esig_rv);
    free_test_rv(sig_rv);
    free_test_rv(pk_rv);
    free_test_rv(bad_rv);
    free_test_rv(empty_rv);
    free_test_rv(msg_rv);
    free_test_rv(seed_rv);
    printf("ok\n");
    return 0;
}

#elif defined(MODE_X86_HELPER)

#include "../../../../../examples/simple_os/arch/common/x86_64_array_layout.h"

typedef int64_t RuntimeValue;
#define TAG_MASK 0x7ULL
#define TAG_INT  0x0ULL
#define TAG_HEAP 0x1ULL
#define ENCODE_INT(v) ((RuntimeValue)(((uint64_t)(int64_t)(v) << 3) | TAG_INT))
#define DECODE_INT(v) ((int64_t)((uint64_t)(v) >> 3))
#define ENCODE_PTR(p) ((RuntimeValue)((uint64_t)(uintptr_t)(p) | TAG_HEAP))
#define DECODE_PTR(v) ((void *)((uint64_t)(v) & ~TAG_MASK))
#define IS_HEAP(v) (((uint64_t)(v) & TAG_MASK) == TAG_HEAP)

typedef struct {
    uint8_t  type;
    uint8_t  gc_flags;
    uint16_t reserved;
    uint32_t size;
} HeapHeader;

typedef struct {
    HeapHeader   hdr;
    uint64_t     len;
    uint64_t     cap;
    RuntimeValue *items;
} RuntimeArray;
SIMPLEOS_CHECK_ARRAY_LAYOUT(RuntimeArray);

#define HEAP_ARRAY 2

void serial_puts(const char *s) { (void)s; }
void serial_puthex(uint8_t v) { (void)v; }
int64_t rt_tls13_ring_ed25519_verify_raw(const uint8_t *msg, uint32_t msg_len,
                                         const uint8_t pk[32], const uint8_t sig[64]) {
    (void)msg; (void)msg_len; (void)pk; (void)sig;
    return -1;
}

extern int64_t tls13_ed25519_helper_rt_ed25519_keypair_pk(int64_t seed_rv);
extern int64_t tls13_ed25519_helper_rt_ed25519_sign_seed(int64_t seed_rv, int64_t msg_rv);
extern int64_t rt_tls13_ed25519_verify(RuntimeValue msg_rv, RuntimeValue pk_rv, RuntimeValue sig_rv);

static RuntimeValue make_host_array(const uint8_t *src, uint32_t n) {
    size_t bytes = sizeof(RuntimeArray) + (size_t)n * sizeof(RuntimeValue);
    RuntimeArray *a = (RuntimeArray *)calloc(1, bytes);
    a->hdr.type = HEAP_ARRAY;
    a->hdr.size = (uint32_t)bytes;
    a->len = n;
    a->cap = n;
    a->items = (RuntimeValue *)((uint8_t *)a + sizeof(RuntimeArray));
    for (uint32_t i = 0; i < n; i++) a->items[i] = ENCODE_INT(src[i]);
    return ENCODE_PTR(a);
}

int main(void) {
    RuntimeValue seed_rv = make_host_array(TEST_SEED, 32);
    RuntimeValue msg_rv = make_host_array(TEST_MSG, sizeof(TEST_MSG));
    RuntimeValue bad_rv = make_host_array(BAD_MSG, sizeof(BAD_MSG));
    RuntimeValue empty_rv = make_host_array((const uint8_t *)"", 0);

    RuntimeValue pk_rv = tls13_ed25519_helper_rt_ed25519_keypair_pk(seed_rv);
    CHECK(IS_HEAP(pk_rv), "x86_64 helper pk non-heap");
    RuntimeArray *pk_arr = (RuntimeArray *)DECODE_PTR(pk_rv);
    CHECK(pk_arr->hdr.type == HEAP_ARRAY && pk_arr->len == 32 && pk_arr->cap == 32,
          "x86_64 helper pk header/len/cap invalid");
    CHECK(pk_arr->items == (RuntimeValue *)((uint8_t *)pk_arr + sizeof(RuntimeArray)),
          "x86_64 helper pk->items must point inline after header");

    RuntimeValue sig_rv = tls13_ed25519_helper_rt_ed25519_sign_seed(seed_rv, msg_rv);
    CHECK(IS_HEAP(sig_rv), "x86_64 helper sig non-heap");
    RuntimeArray *sig_arr = (RuntimeArray *)DECODE_PTR(sig_rv);
    CHECK(sig_arr->len == 64 && sig_arr->cap == 64 &&
          sig_arr->items == (RuntimeValue *)((uint8_t *)sig_arr + sizeof(RuntimeArray)),
          "x86_64 helper sig layout invalid");

    CHECK(rt_tls13_ed25519_verify(msg_rv, pk_rv, sig_rv) == 0, "x86_64 helper valid sig rejected");
    CHECK(rt_tls13_ed25519_verify(bad_rv, pk_rv, sig_rv) != 0, "x86_64 helper tampered msg accepted");

    RuntimeValue esig_rv = tls13_ed25519_helper_rt_ed25519_sign_seed(seed_rv, empty_rv);
    CHECK(IS_HEAP(esig_rv), "x86_64 helper empty-msg sig non-heap");
    CHECK(rt_tls13_ed25519_verify(empty_rv, pk_rv, esig_rv) == 0, "x86_64 helper empty-msg verify failed");

    free(DECODE_PTR(esig_rv));
    free(DECODE_PTR(sig_rv));
    free(DECODE_PTR(pk_rv));
    free(DECODE_PTR(empty_rv));
    free(DECODE_PTR(bad_rv));
    free(DECODE_PTR(msg_rv));
    free(DECODE_PTR(seed_rv));
    printf("ok\n");
    return 0;
}

#elif defined(MODE_BM_ARRAYS32)

/* Exercises the #elif defined(SIMPLEOS_BAREMETAL_ARRAYS_H) branch of
 * crypto_common.h with RV_INT = int32_t on 64-bit host (32-bit
 * baremetal_arrays.h itself has a _Static_assert(sizeof(void*) == 4),
 * covered by the arm32/x86_32 freestanding cross-compiles). */
typedef int32_t RuntimeValue;
#define RV_INT int32_t
#define TAG_MASK 0x7U
#define TAG_INT  0x0U
#define TAG_HEAP 0x1U
#define TAG_SPECIAL 0x3U
#define ENCODE_INT(v) ((RuntimeValue)(((uint32_t)(int32_t)(v) << 3) | TAG_INT))
#define DECODE_INT(v) ((int32_t)((uint32_t)(v) >> 3))
#define NIL_VALUE ((RuntimeValue)TAG_SPECIAL)
#define HEAP_ARRAY 2u

typedef struct {
    uint32_t type;
    uint32_t size;
} HeapHeader;

typedef struct {
    HeapHeader hdr;
    uint32_t len;
    uint32_t cap;
    RuntimeValue *items;
} RuntimeArray;

#define MAX_OBJS 32
static RuntimeArray *g_objs[MAX_OBJS];
static uint32_t g_obj_count = 1;
static RuntimeValue ENCODE_PTR(RuntimeArray *p) {
    uint32_t id = g_obj_count++;
    g_objs[id] = p;
    return (RuntimeValue)((id << 3) | TAG_HEAP);
}
static RuntimeArray *DECODE_PTR(RuntimeValue v) {
    return g_objs[((uint32_t)v) >> 3];
}
#define IS_HEAP(v) (((uint32_t)(v) & TAG_MASK) == TAG_HEAP)
static int HAS_HEADER(RuntimeValue v) {
    return IS_HEAP(v) && (((uint32_t)v) >> 3) > 0 && (((uint32_t)v) >> 3) < g_obj_count;
}
#define _CRYPTO_HAS_OWN_HAS_HEADER 1
static void serial_puts(const char *s) { (void)s; }

#define SIMPLEOS_BAREMETAL_ARRAYS_H 1
static RuntimeArray *array_new(uint32_t cap) {
    RuntimeArray *a = (RuntimeArray *)calloc(1, sizeof(RuntimeArray));
    if (!a) return NULL;
    a->hdr.type = HEAP_ARRAY;
    a->hdr.size = (uint32_t)sizeof(RuntimeArray);
    a->cap = cap;
    a->items = (RuntimeValue *)calloc(cap ? cap : 1, sizeof(RuntimeValue));
    if (!a->items) { free(a); return NULL; }
    return a;
}
#define CRYPTO_ARRAY_HDR_TYPE(hdr_ptr) ((hdr_ptr)->type)
#include "../../../../../examples/simple_os/arch/shared/crypto_common.h"

int main(void) {
    _ed25519_init_consts();
    RuntimeValue seed_rv = _crypto_make_byte_array(TEST_SEED, 32);
    RuntimeValue msg_rv = _crypto_make_byte_array(TEST_MSG, sizeof(TEST_MSG));
    RuntimeValue bad_rv = _crypto_make_byte_array(BAD_MSG, sizeof(BAD_MSG));
    RuntimeValue pk_rv = rt_ed25519_keypair_pk(seed_rv);
    CHECK(IS_HEAP(pk_rv), "bm32 pk non-heap");
    RuntimeArray *pk_arr = DECODE_PTR(pk_rv);
    CHECK(pk_arr->len == 32 && pk_arr->items != NULL, "bm32 pk layout invalid");
    RuntimeValue sig_rv = rt_ed25519_sign_seed(seed_rv, msg_rv);
    CHECK(IS_HEAP(sig_rv), "bm32 sig non-heap");
    CHECK(rt_ed25519_verify(msg_rv, pk_rv, sig_rv) == 0, "bm32 valid sig rejected");
    CHECK(rt_ed25519_verify(bad_rv, pk_rv, sig_rv) != 0, "bm32 tampered msg accepted");
    for (uint32_t i = 1; i < g_obj_count; i++) {
        if (g_objs[i]) { free(g_objs[i]->items); free(g_objs[i]); }
    }
    printf("ok\n");
    return 0;
}

#else
#error "Define MODE_ARM64_HOST, MODE_ARM64_FAM, MODE_X86_HELPER, or MODE_BM_ARRAYS32"
#endif
