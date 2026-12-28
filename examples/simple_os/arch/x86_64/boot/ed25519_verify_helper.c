#include <stdint.h>
#include <stddef.h>
#include "../../common/x86_64_array_layout.h"

typedef int64_t RuntimeValue;

#define RV_INT int64_t

#define TAG_MASK    0x7ULL
#define TAG_INT     0x0ULL
#define TAG_HEAP    0x1ULL
#define TAG_SPECIAL 0x3ULL

#define ENCODE_INT(v)  ((RuntimeValue)(((uint64_t)(int64_t)(v) << 3) | TAG_INT))
#define ENCODE_PTR(p)  ((RuntimeValue)((uint64_t)(uintptr_t)(p) | TAG_HEAP))
#define DECODE_PTR(v)  ((void*)((uint64_t)(v) & ~TAG_MASK))
#define DECODE_INT(v)  ((int64_t)((uint64_t)(v) >> 3))
#define IS_INT(v)      (((uint64_t)(v) & TAG_MASK) == TAG_INT)
#define IS_HEAP(v)     (((uint64_t)(v) & TAG_MASK) == TAG_HEAP)
#include "../../common/object_header.h"
#define NIL_VALUE      ((RuntimeValue)TAG_SPECIAL)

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
#define CRYPTO_ARRAY_HDR_TYPE(hdr_ptr) ((hdr_ptr)->type)
#define CRYPTO_ARRAY_ITEMS(arr_ptr) ((arr_ptr)->items)

extern void *malloc(size_t size);
extern void free(void *ptr);
extern void *memcpy(void *dst, const void *src, size_t n);
extern void serial_puts(const char *s);
extern void serial_puthex(uint8_t v);
extern int64_t rt_tls13_ring_ed25519_verify_raw(const uint8_t *msg, uint32_t msg_len,
                                                const uint8_t pk[32], const uint8_t sig[64]);

static RuntimeArray *_ed_array_alloc(uint32_t cap)
{
    if ((size_t)cap > (SIZE_MAX - sizeof(RuntimeArray)) / sizeof(RuntimeValue))
        return NULL;
    size_t bytes = sizeof(RuntimeArray) + (size_t)cap * sizeof(RuntimeValue);
    RuntimeArray *arr = (RuntimeArray *)malloc(bytes);
    if (!arr) return NULL;
    arr->hdr.type = HEAP_ARRAY;
    arr->hdr.gc_flags = 0;
    arr->hdr.reserved = 0;
    arr->hdr.size = (uint32_t)bytes;
    arr->len = 0;
    arr->cap = (uint64_t)cap;
    arr->items = (RuntimeValue *)((uint8_t *)arr + sizeof(RuntimeArray));
    return arr;
}
#define CRYPTO_ARRAY_NEW(cap) _ed_array_alloc((uint32_t)(cap))

/*
 * Import the shared portable Ed25519 implementation under helper-local names
 * so x86_64 baremetal can expose a known-good TLS CertificateVerify verifier
 * without colliding with any other runtime implementation.
 */
#define rt_sha512_K tls13_ed25519_helper_rt_sha512_K
#define rt_sha512_H tls13_ed25519_helper_rt_sha512_H
#define rt_sha256_K tls13_ed25519_helper_rt_sha256_K
#define rt_sha256_H tls13_ed25519_helper_rt_sha256_H
#define rt_aes_sbox tls13_ed25519_helper_rt_aes_sbox
#define rt_aes_inv_sbox tls13_ed25519_helper_rt_aes_inv_sbox
#define rt_aes_rcon tls13_ed25519_helper_rt_aes_rcon
#define rt_sha512_hash tls13_ed25519_helper_rt_sha512_hash
#define rt_sha512_byte tls13_ed25519_helper_rt_sha512_byte
#define rt_aes128_encrypt_block_into tls13_ed25519_helper_rt_aes128_encrypt_block_into
#define rt_ed25519_keypair tls13_ed25519_helper_rt_ed25519_keypair
#define rt_ed25519_sign tls13_ed25519_helper_rt_ed25519_sign
#define rt_ed25519_verify tls13_ed25519_helper_rt_ed25519_verify
#define rt_ed25519_self_test tls13_ed25519_helper_rt_ed25519_self_test
#define rt_ed25519_keypair_pk tls13_ed25519_helper_rt_ed25519_keypair_pk
#define rt_ed25519_sign_seed tls13_ed25519_helper_rt_ed25519_sign_seed
#include "../../shared/crypto_common.h"
#undef rt_sha512_K
#undef rt_sha512_H
#undef rt_sha256_K
#undef rt_sha256_H
#undef rt_aes_sbox
#undef rt_aes_inv_sbox
#undef rt_aes_rcon
#undef rt_sha512_hash
#undef rt_sha512_byte
#undef rt_aes128_encrypt_block_into
#undef rt_ed25519_keypair
#undef rt_ed25519_sign
#undef rt_ed25519_verify
#undef rt_ed25519_self_test
#undef rt_ed25519_keypair_pk
#undef rt_ed25519_sign_seed
#undef RV_INT

static uint8_t _ed_rv_byte(RuntimeValue rv)
{
    return IS_INT(rv) ? (uint8_t)DECODE_INT(rv) : 0;
}

static uint8_t *_ed_rv_to_bytes(RuntimeValue rv, uint32_t *out_len)
{
    *out_len = 0;
    if (!HAS_HEADER(rv)) return NULL;
    RuntimeArray *arr = (RuntimeArray *)DECODE_PTR(rv);
    if (!arr || CRYPTO_ARRAY_HDR_TYPE(&arr->hdr) != HEAP_ARRAY) return NULL;
    uint32_t len = arr->len;
    uint8_t *buf = (uint8_t *)malloc(len > 0 ? len : 1);
    if (!buf) return NULL;
    for (uint32_t i = 0; i < len; i++) 
        buf[i] = (arr->hdr.gc_flags & 0x08) ? ((const uint8_t *)arr->items)[i] : _ed_rv_byte(arr->items[i]);
    *out_len = len;
    return buf;
}

int64_t rt_tls13_ed25519_verify_raw(const uint8_t *msg, uint32_t msg_len,
                                    const uint8_t pk[32], const uint8_t sig[64])
{
    if (!pk || !sig) return -1;
    return _ed25519_verify(msg ? msg : (const uint8_t *)"", msg_len, pk, sig);
}

int64_t rt_tls13_ed25519_verify(RuntimeValue msg_rv, RuntimeValue pk_rv, RuntimeValue sig_rv)
{
    uint32_t msg_len = 0, pk_len = 0, sig_len = 0;
    uint8_t *msg = _ed_rv_to_bytes(msg_rv, &msg_len);
    uint8_t *pk = _ed_rv_to_bytes(pk_rv, &pk_len);
    uint8_t *sig = _ed_rv_to_bytes(sig_rv, &sig_len);
    if (!pk || pk_len != 32 || !sig || sig_len != 64) {
        if (msg) free(msg);
        if (pk) free(pk);
        if (sig) free(sig);
        return -1;
    }
    int64_t rc = rt_tls13_ed25519_verify_raw(msg ? msg : (const uint8_t *)"", msg_len, pk, sig);
    if (msg) free(msg);
    free(pk);
    free(sig);
    return rc;
}
