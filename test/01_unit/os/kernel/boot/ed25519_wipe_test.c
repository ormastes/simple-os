/* Ed25519 signing and key making leave no part of the seed, of the expanded key
 * or of the nonce behind: not in a block that goes back to the heap, and not on
 * the stack, also when there is no memory half way. Without memory they report a
 * failure and hand out nothing, and no signature is accepted.
 *   MODE_X86     curve25519_ring_helper.c and the wrappers of x86_64 baremetal_stubs.c
 *   MODE_RV      riscv64 ed25519_sha512_helper.c and ed25519_scalar_helper.c
 *   MODE_SHARED  shared/crypto_common.h, the code of the other architectures
 * Built and run by ed25519_wipe_test.shs. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>

static const char *step = "start";
#define CHECK(ok, what) do { if (!(ok)) { printf("FAIL: %s: %s\n", step, what); exit(1); } } while (0)

/* ---- the heap: every block that goes back is searched first ---- */
static int fail_at = 0, calls = 0, searching = 0, freed = 0;
static void search(const uint8_t *p, size_t n, const char *where);
static size_t block_bytes(const void *p) { return *(const size_t *)((const uint8_t *)p - 16); }
static void *test_malloc(size_t n) {
    if (++calls == fail_at) return NULL;
    uint8_t *p = (malloc)(n + 16);
    memcpy(p, &n, sizeof n);
    return p + 16;
}
static void test_free(void *p) {
    if (!p) return;
    if (searching) { search(p, block_bytes(p), "a freed block"); freed++; }
    (free)((uint8_t *)p - 16);
}
#define malloc test_malloc
#define free test_free

typedef long long RuntimeValue;
#define NIL_VALUE ((RuntimeValue)3)
#define ENCODE_INT(v) ((RuntimeValue)((uint64_t)(v) << 3))
#define DECODE_INT(v) ((int64_t)(v) >> 3)
#define ENCODE_PTR(p) ((RuntimeValue)((uintptr_t)(p) | 1))
#define DECODE_PTR(v) ((void *)((uint64_t)(v) & ~7ULL))
#define IS_INT(v) (((v) & 7) == 0)
#define IS_HEAP(v) (((v) & 7) == 1)
#define HAS_HEADER IS_HEAP
#define HEAP_ARRAY 2
#define rt_object_alloc(n) (calloc)(1, n)
typedef struct { union { uint32_t type, object_type; }; uint32_t size; } HeapHeader;
typedef struct { HeapHeader hdr; uint64_t len, cap; RuntimeValue *items; } RuntimeArray;

static void serial_puts(const char *s) { (void)s; }

#ifdef MODE_X86
#include RING_HELPER
static size_t _heap_block_bytes(const void *p) { return block_bytes(p); }
static int64_t simpleos_raw_or_encoded_int(RuntimeValue v) { return v; }
static uint8_t _rt_bytes_get(RuntimeArray *a, uint64_t i) { return (uint8_t)DECODE_INT(a->items[i]); }
static void _rt_bytes_set(RuntimeArray *a, uint64_t i, uint8_t b) { a->items[i] = ENCODE_INT(b); }
static RuntimeValue *runtime_array_inline_items(RuntimeArray *a) { return (RuntimeValue *)(a + 1); }
#include "x86_wrappers.c"
#define SHA512 _tls_sha512_hash
#define REDUCE(out, in) do { uint8_t t_[64]; memcpy(t_, in, 64); x25519_sc_reduce(t_); memcpy(out, t_, 32); } while (0)
#elif defined(MODE_RV)
/* Its scratch arrays stay with the collector: they are searched after the call. */
static RuntimeArray *made[32];
static int made_count = 0;
RuntimeValue rt_byte_array_new_len(RuntimeValue n) {
    if (++calls == fail_at) return NIL_VALUE;
    n = DECODE_INT(n);
    RuntimeArray *a = rt_object_alloc(sizeof *a + 8 * (size_t)n);
    a->hdr.type = HEAP_ARRAY; a->len = a->cap = n; a->items = (RuntimeValue *)(a + 1);
    if (searching) made[made_count++] = a;
    return ENCODE_PTR(a);
}
static RuntimeArray *rv_array(RuntimeValue v) { return IS_HEAP(v) ? DECODE_PTR(v) : NULL; }
RuntimeValue rt_array_len(RuntimeValue v) { return rv_array(v) ? (RuntimeValue)rv_array(v)->len : 0; }
RuntimeValue rt_array_get(RuntimeValue v, RuntimeValue i) {
    RuntimeArray *a = rv_array(v); i = DECODE_INT(i);
    return a && i >= 0 && (uint64_t)i < a->len ? a->items[i] : NIL_VALUE;
}
RuntimeValue rt_array_data_ptr(RuntimeValue v) { return rv_array(v) ? (RuntimeValue)rv_array(v)->items : 0; }
#include RV_SHA512
#include RV_SCALAR
static void SHA512(const uint8_t *p, uint32_t n, uint8_t *out) { rt_crypto_sha512_head(p, n, rt_empty_bytes(), out); }
#define REDUCE(out, in) do { uint8_t t_[64]; memcpy(t_, in, 64); x25519_sc_reduce(t_); memcpy(out, t_, 32); } while (0)
#else
#define RV_INT RuntimeValue
#define CRYPTO_ARRAY_HDR_TYPE(h) ((h)->type)
#define CRYPTO_ARRAY_ITEMS(a) ((a)->items)
static RuntimeArray *new_array(uint32_t n) {
    RuntimeArray *a = rt_object_alloc(sizeof *a + 8 * (size_t)n);
    a->hdr.type = HEAP_ARRAY; a->cap = n; a->items = (RuntimeValue *)(a + 1);
    return a;
}
#define CRYPTO_ARRAY_NEW new_array
#include SHARED_CRYPTO
#define SHA512 _crypto_sha512
#define REDUCE sc_reduce
#endif

/* ---- what may not be found: RFC 8032, 7.1, TEST 3 and a long message ---- */
static const uint8_t seed[32] = {
    0xc5,0xaa,0x8d,0xf4,0x3f,0x9f,0x83,0x7b,0xed,0xb7,0x44,0x2f,0x31,0xdc,0xb7,0xb1,
    0x66,0xd3,0x85,0x35,0x07,0x6f,0x09,0x4b,0x85,0xce,0x3a,0x2e,0x0b,0x44,0x58,0xf7 };
static const uint8_t public_key[32] = {
    0xfc,0x51,0xcd,0x8e,0x62,0x18,0xa1,0xa3,0x8d,0xa4,0x7e,0xd0,0x02,0x30,0xf0,0x58,
    0x08,0x16,0xed,0x13,0xba,0x33,0x03,0xac,0x5d,0xeb,0x91,0x15,0x48,0x90,0x80,0x25 };
static const uint8_t signature[64] = {
    0x62,0x91,0xd6,0x57,0xde,0xec,0x24,0x02,0x48,0x27,0xe6,0x9c,0x3a,0xbe,0x01,0xa3,
    0x0c,0xe5,0x48,0xa2,0x84,0x74,0x3a,0x44,0x5e,0x36,0x80,0xd7,0xdb,0x5a,0xc3,0xac,
    0x18,0xff,0x9b,0x53,0x8d,0x16,0xf2,0x90,0xae,0x67,0xf7,0x60,0x98,0x4d,0xc6,0x59,
    0x4a,0x7c,0x15,0xe9,0x71,0x6e,0xd2,0x8d,0xc0,0x27,0xbe,0xce,0xea,0x1e,0xc4,0x0a };
static uint8_t message[600] = { 0xaf, 0x82 };
static uint32_t message_len = 2;

static struct { const char *name; uint8_t bytes[64]; int len; } needles[16];
static int needle_count;
static void needle(const char *name, const uint8_t *bytes, int len) {
    needles[needle_count].name = name; needles[needle_count].len = len;
    memcpy(needles[needle_count++].bytes, bytes, len);
}
static void both_orders(const char *name, const uint8_t *bytes, int len) {
    uint8_t swapped[64];                /* as the 64-bit words of SHA-512 */
    for (int i = 0; i < len; i++) swapped[i] = bytes[i ^ 7];
    needle(name, bytes, len); needle(name, swapped, len);
}
static void digits(const char *name, const uint8_t a[32]) { /* as x25519_ge_scalarmult_base */
    int8_t e[64]; int carry = 0;
    for (int i = 0; i < 32; i++) { e[2 * i] = a[i] & 15; e[2 * i + 1] = a[i] >> 4; }
    for (int i = 0; i < 63; i++) { e[i] += carry; carry = (e[i] + 8) >> 4; e[i] -= carry * 16; }
    e[63] += carry;
    needle(name, (uint8_t *)e, 64);
}
static void prepare(void) {
    uint8_t h[64], a[32], input[632], nonce[64], r[32];
    needle_count = 0;
    SHA512(seed, 32, h);
    memcpy(input, h + 32, 32); memcpy(input + 32, message, message_len);
    SHA512(input, 32 + message_len, nonce);
    REDUCE(r, nonce);
    memcpy(a, h, 32); a[0] &= 248; a[31] &= 127; a[31] |= 64;
    both_orders("the seed", seed, 32); both_orders("the expanded key", h, 64);
    both_orders("the nonce", nonce, 64); both_orders("the nonce", r, 32);
    needle("the scalar", a, 32);
    digits("digits of the scalar", a); digits("digits of the nonce", r);
}
/* An array of bytes holds one tagged byte in each slot. */
static int slots = 0;
static int in_slots(const uint8_t *p, size_t n, const uint8_t *bytes) {
    RuntimeValue tagged[8];
    for (int i = 0; i < 8; i++) tagged[i] = ENCODE_INT(bytes[i]);
    return memmem(p, n, tagged, sizeof tagged) != NULL;
}
/* Eight bytes in a row are enough to call it left behind. */
static void search(const uint8_t *p, size_t n, const char *where) {
    for (int k = 0; k < needle_count; k++)
        for (int j = 0; j + 8 <= needles[k].len; j++)
            if (memmem(p, n, needles[k].bytes + j, 8) || (slots && in_slots(p, n, needles[k].bytes + j))) {
                printf("FAIL: %s: %s holds %s\n", step, where, needles[k].name); exit(1);
            }
}

/* ---- the calls, each on a stack of its own ---- */
static uint8_t stack[1 << 18] __attribute__((aligned(16)));
static uint8_t pk[32], sig[64], key[64];
static RuntimeValue seed_rv, key_rv, short_rv, message_rv, pk_rv, sig_rv, answer;
static RuntimeValue array(const uint8_t *p, uint32_t n) {
    RuntimeArray *a = rt_object_alloc(sizeof *a + 8 * (size_t)n);
    a->hdr.type = HEAP_ARRAY; a->len = a->cap = n; a->items = (RuntimeValue *)(a + 1);
    for (uint32_t i = 0; i < n; i++) a->items[i] = ENCODE_INT(p[i]);
    return ENCODE_PTR(a);
}
static int same(RuntimeValue v, const uint8_t *p, uint32_t n) {
    RuntimeArray *a = DECODE_PTR(v);
    for (uint32_t i = 0; i < n; i++) if (a->len != n || a->items[i] != ENCODE_INT(p[i])) return 0;
    return 1;
}
static int nothing(void) { return answer == NIL_VALUE || (IS_HEAP(answer) && ((RuntimeArray *)DECODE_PTR(answer))->len == 0); }
#ifdef MODE_RV
#define NO_MATTER(f) ((f) == 1)         /* the array without bytes: nil has none either */
#else
#define NO_MATTER(f) 0
#endif
static int refused(void) { return answer == -1; }
#ifdef MODE_RV
static void c_sign_seed(void) { answer = rt_ed25519_sign_seed(seed_rv, pk_rv, message_rv); }
static void c_long_seed(void) { answer = rt_ed25519_sign_seed(key_rv, pk_rv, message_rv); }
#else
static RuntimeValue forged_rv;
static int not_accepted(void) { return answer != VERIFIED; }
static void c_keypair(void) { answer = rt_ed25519_keypair(seed_rv, pk_rv); }
static void c_keypair_pk(void) { answer = rt_ed25519_keypair_pk(seed_rv); }
static void c_sign(void) { answer = rt_ed25519_sign(message_rv, key_rv, sig_rv); }
static void c_sign_seed(void) { answer = rt_ed25519_sign_seed(seed_rv, message_rv); }
static void c_short_key(void) { answer = rt_ed25519_sign(message_rv, seed_rv, sig_rv); }
static void c_long_seed(void) { answer = rt_ed25519_sign_seed(key_rv, message_rv); }
static void c_long_seed_pair(void) { answer = rt_ed25519_keypair(key_rv, pk_rv); }
static void c_verify(void) { answer = rt_ed25519_verify(message_rv, pk_rv, sig_rv); }
static void c_verify_forged(void) { answer = rt_ed25519_verify(message_rv, pk_rv, forged_rv); }
#endif

static ucontext_t home, away;
static int run(const char *name, void (*call)(void), int fail) {
    step = name; calls = 0; fail_at = fail;
    memset(stack, 0xa5, sizeof stack);
    getcontext(&away);
    away.uc_stack.ss_sp = stack; away.uc_stack.ss_size = sizeof stack; away.uc_link = &home;
    makecontext(&away, call, 0);
    searching = 1; swapcontext(&home, &away); searching = 0; fail_at = 0;
    search(stack, sizeof stack, "the stack");
#ifdef MODE_RV
    slots = 1;
    for (; made_count > 0; freed++) {
        RuntimeArray *a = made[--made_count];
        search((uint8_t *)a, sizeof *a + 8 * a->len, "an array");
    }
    slots = 0;
#endif
    return calls;
}
/* bad: the arguments are refused also when there is memory. */
static const struct { const char *name; void (*call)(void); int (*failed)(void); int bad; } all[] = {
    {"rt_ed25519_sign_seed", c_sign_seed, nothing, 0}, {"sign with a long seed", c_long_seed, nothing, 1},
#ifndef MODE_RV
    {"rt_ed25519_keypair", c_keypair, refused, 0}, {"rt_ed25519_sign", c_sign, refused, 0},
    {"rt_ed25519_keypair_pk", c_keypair_pk, nothing, 0},
    {"sign with a short key", c_short_key, refused, 1}, {"key from a long seed", c_long_seed_pair, refused, 1},
    {"rt_ed25519_verify", c_verify, not_accepted, 0}, {"a forged signature", c_verify_forged, not_accepted, 1},
#endif
};
int main(void) {
    int runs = 0;
#ifdef MODE_SHARED
    _ed25519_init_consts();
#endif
    memcpy(key, seed, 32); memcpy(key + 32, public_key, 32);
    for (int i = 2; i < 600; i++) message[i] = (uint8_t)(i * 31);
    for (int round = 0; round < 2; round++) {
        message_len = round ? 600 : 2;
        prepare();
        seed_rv = array(seed, 32); key_rv = array(key, 64); message_rv = array(message, message_len);
        pk_rv = array(public_key, 32); sig_rv = array(sig, 64);
#ifndef MODE_RV
        uint8_t forged[64] = {0};       /* R is the base point and S is 1: right for a hash of zeros */
        memset(forged, 0x66, 32); forged[0] = 0x58; forged[32] = 1;
        forged_rv = array(forged, 64);
        pk_rv = array(pk, 32);
        run("rt_ed25519_keypair", c_keypair, 0);
        CHECK(same(pk_rv, public_key, 32), "wrong public key");
        run("rt_ed25519_sign", c_sign, 0);
        if (!round) CHECK(answer == 0 && same(sig_rv, signature, 64), "wrong signature");
#endif
        run("rt_ed25519_sign_seed", c_sign_seed, 0);
        if (!round) CHECK(same(answer, signature, 64), "wrong signature");
#ifndef MODE_RV
        CHECK(rt_ed25519_verify(message_rv, pk_rv, answer) == VERIFIED, "signature refused");
#endif
        /* Every call, and every call with one allocation refused. */
        for (size_t i = 0; i < sizeof all / sizeof *all; i++) {
            int n = run(all[i].name, all[i].call, 0); runs++;
            CHECK(all[i].failed() == all[i].bad, "wrong answer");
            for (int f = 1; f <= n; f++, runs++) {
                run(all[i].name, all[i].call, f);
                CHECK(all[i].failed() || NO_MATTER(f), "success without memory");
            }
        }
    }
    CHECK(freed > 10, "too few blocks came back");
    printf("ok: %d calls, %d blocks searched\n", runs, freed);
    return 0;
}
