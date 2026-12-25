#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void expect_array_bytes(RuntimeValue rv, const uint8_t *expected, uint32_t expected_len)
{
    assert(IS_HEAP(rv));
    RuntimeArray *arr = (RuntimeArray *)DECODE_PTR(rv);
    assert(arr != NULL);
    assert(arr->hdr.type == HEAP_ARRAY);
    assert(arr->hdr.gc_flags == 0);
    assert(arr->len == expected_len);
    for (uint32_t i = 0; i < expected_len; i++) {
        assert(_rt_bytes_get(arr, i) == expected[i]);
    }
}

/* This harness has no curve helper of its own file: the C ladder is used. */
int64_t rt_tls13_ring_x25519_shared_secret_into_raw(const uint8_t scalar[32], const uint8_t point[32], uint8_t out[32])
{
    (void)scalar; (void)point; (void)out;
    return -1;
}

#undef malloc
#undef free
#define SECRETS 24
static struct { const uint8_t *bytes; size_t len; } secrets[SECRETS];
static int secret_count = 0;
static int freed = 0;

static void secret(const uint8_t *bytes, size_t len)
{
    assert(secret_count < SECRETS && len >= 8);
    secrets[secret_count].bytes = bytes;
    secrets[secret_count++].len = len;
}

static size_t _heap_block_bytes(const void *p) { return *(const size_t *)(const void *)((const uint8_t *)p - 16); }

static void *checked_malloc(size_t size)
{
    size_t *block = (size_t *)malloc(size + 16);
    assert(block);
    block[0] = size;
    return (uint8_t *)block + 16;
}

static void checked_free(void *p)
{
    if (!p) return;
    const uint8_t *bytes = (const uint8_t *)p;
    size_t size = _heap_block_bytes(p);
    for (int k = 0; k < secret_count; k++) {
        /* Eight bytes in a row are enough to call it left behind. */
        for (size_t i = 0; i + 8 <= size; i++)
            for (size_t j = 0; j + 8 <= secrets[k].len; j++)
                assert(memcmp(bytes + i, secrets[k].bytes + j, 8) != 0 && "a freed block holds a secret");
    }
    freed++;
    free((uint8_t *)p - 16);
}

static RuntimeValue packed(const uint8_t *bytes, uint32_t len) { return _rt_bytes_new(bytes, len); }

/* RFC 7748, section 6.1 */
static const uint8_t alice[32] = {
    0x77, 0x07, 0x6d, 0x0a, 0x73, 0x18, 0xa5, 0x7d, 0x3c, 0x16, 0xc1, 0x72, 0x51, 0xb2, 0x66, 0x45,
    0xdf, 0x4c, 0x2f, 0x87, 0xeb, 0xc0, 0x99, 0x2a, 0xb1, 0x77, 0xfb, 0xa5, 0x1d, 0xb9, 0x2c, 0x2a };
static const uint8_t bob_public[32] = {
    0xde, 0x9e, 0xdb, 0x7d, 0x7b, 0x7d, 0xc1, 0xb4, 0xd3, 0x5b, 0x61, 0xc2, 0xec, 0xe4, 0x35, 0x37,
    0x3f, 0x83, 0x43, 0xc8, 0x5b, 0x78, 0x67, 0x4d, 0xad, 0xfc, 0x7e, 0x14, 0x6f, 0x88, 0x2b, 0x4f };

static void test_x25519(void)
{
    static const uint8_t alice_public[32] = {
        0x85, 0x20, 0xf0, 0x09, 0x89, 0x30, 0xa7, 0x54, 0x74, 0x8b, 0x7d, 0xdc, 0xb4, 0x3e, 0xf7, 0x5a,
        0x0d, 0xbf, 0x3a, 0x0d, 0x26, 0x38, 0x1a, 0xf4, 0xeb, 0xa4, 0xa9, 0x8e, 0xaa, 0x9b, 0x4e, 0x6a };
    static const uint8_t shared[32] = {
        0x4a, 0x5d, 0x9d, 0x5b, 0xa4, 0xce, 0x2d, 0xe1, 0x72, 0x8e, 0x3b, 0xf4, 0x80, 0x35, 0x0f, 0x25,
        0xe0, 0x7e, 0x21, 0xc9, 0x47, 0xd1, 0x9e, 0x33, 0x76, 0xf0, 0x9b, 0x3c, 0x1e, 0x16, 0x17, 0x42 };
    secret(alice, 32);
    secret(shared, 32);
    expect_array_bytes(rt_tls13_x25519_public_key(packed(alice, 32)), alice_public, 32);
    expect_array_bytes(rt_tls13_x25519_shared_secret(packed(alice, 32), packed(bob_public, 32)), shared, 32);
    /* A refused call gives its copy of the key back clean, too. */
    expect_array_bytes(rt_tls13_x25519_shared_secret(packed(alice, 32), packed(bob_public, 31)), bob_public, 0);
    expect_array_bytes(rt_tls13_x25519_public_key(packed(alice, 31)), bob_public, 0);
}

static void test_key_derivation(void)
{
    /* RFC 8448, section 3: early secret, "derived", handshake secret. */
    static const uint8_t zeros[32] = {0};
    static const uint8_t early[32] = {
        0x33, 0xad, 0x0a, 0x1c, 0x60, 0x7e, 0xc0, 0x3b, 0x09, 0xe6, 0xcd, 0x98, 0x93, 0x68, 0x0c, 0xe2,
        0x10, 0xad, 0xf3, 0x00, 0xaa, 0x1f, 0x26, 0x60, 0xe1, 0xb2, 0x2e, 0x10, 0xf1, 0x70, 0xf9, 0x2a };
    static const uint8_t empty_hash[32] = {
        0xe3, 0xb0, 0xc4, 0x42, 0x98, 0xfc, 0x1c, 0x14, 0x9a, 0xfb, 0xf4, 0xc8, 0x99, 0x6f, 0xb9, 0x24,
        0x27, 0xae, 0x41, 0xe4, 0x64, 0x9b, 0x93, 0x4c, 0xa4, 0x95, 0x99, 0x1b, 0x78, 0x52, 0xb8, 0x55 };
    static const uint8_t derived[32] = {
        0x6f, 0x26, 0x15, 0xa1, 0x08, 0xc7, 0x02, 0xc5, 0x67, 0x8f, 0x54, 0xfc, 0x9d, 0xba, 0xb6, 0x97,
        0x16, 0xc0, 0x76, 0x18, 0x9c, 0x48, 0x25, 0x0c, 0xeb, 0xea, 0xc3, 0x57, 0x6c, 0x36, 0x11, 0xba };
    RuntimeValue out = packed(zeros, 32), none = packed(zeros, 0);
    secret(early, 32);
    secret(derived, 32);
    assert(rt_tls13_hkdf_extract_into(none, packed(zeros, 32), out) == 1);
    for (uint32_t i = 0; i < 32; i++) assert(_rt_bytes_get((RuntimeArray *)DECODE_PTR(out), i) == early[i]);
    RuntimeValue label = packed((const uint8_t *)"derived", 7);
    assert(rt_tls13_hkdf_expand_label_into(packed(early, 32), label, packed(empty_hash, 32), out, 32) == 1);
    for (uint32_t i = 0; i < 32; i++) assert(_rt_bytes_get((RuntimeArray *)DECODE_PTR(out), i) == derived[i]);
    /* A salt and a secret above the stack buffers go to the heap. */
    uint8_t large[300];
    memset(large, 0, sizeof(large));
    memcpy(large, derived, 32);
    assert(rt_tls13_hkdf_extract_into(packed(large, 300), packed(large, 300), out) == 1);
    assert(rt_tls13_hkdf_extract_into(NIL_VALUE, packed(large, 300), out) == 0);
    /* The info of an expansion fills its buffer at 1023 bytes. */
    static uint8_t info[1024];
    memset(info, 7, sizeof(info));
    RuntimeValue twice = packed(info, 64);
    assert(rt_tls13_hkdf_expand_into(packed(early, 32), packed(info, 1023), twice, 64) == 1);
    assert(rt_tls13_hkdf_expand_into(packed(early, 32), packed(info, 1024), twice, 64) == 0);
    /* The encoded label has one byte for the length of the context, which is no secret. */
    memset(large, 7, sizeof(large));
    assert(rt_tls13_hkdf_expand_label_into(packed(early, 32), label, packed(large, 255), out, 32) == 1);
    assert(rt_tls13_hkdf_expand_label_into(packed(early, 32), label, packed(large, 256), out, 32) == 0);
    assert(rt_tls13_hkdf_expand_label_into(packed(early, 32), packed(large, 250), none, out, 32) == 0);
}

static const uint8_t *array_bytes(RuntimeValue rv, uint32_t len)
{
    static uint8_t out[4][64];
    static int next = 0;
    uint8_t *to = out[next++ & 3];
    RuntimeArray *arr = (RuntimeArray *)DECODE_PTR(rv);
    assert(IS_HEAP(rv) && arr->len == len && len <= 64);
    for (uint32_t i = 0; i < len; i++) to[i] = _rt_bytes_get(arr, i);
    return to;
}

static void test_key_schedule(void)
{
    /* `hs` is the handshake secret of RFC 8448, section 3. The others were
     * computed from it with the HMAC of Python, for the transcript hash below. */
    static const uint8_t hs[32] = { 0x1d, 0xc8, 0x26, 0xe9, 0x36, 0x06, 0xaa, 0x6f, 0xdc, 0x0a, 0xad, 0xc1, 0x2f, 0x74, 0x1b, 0x01, 0x04, 0x6a, 0xa6, 0xb9, 0x9f, 0x69, 0x1e, 0xd2, 0x21, 0xa9, 0xf0, 0xca, 0x04, 0x3f, 0xbe, 0xac };
    static const uint8_t client_hs[32] = { 0x2d, 0xf4, 0x8f, 0x0f, 0x9b, 0xcf, 0x3a, 0xf5, 0xc3, 0x0c, 0xd4, 0x00, 0x4c, 0xc7, 0x2f, 0x9c, 0x92, 0x47, 0xdb, 0x72, 0x87, 0x5f, 0xe2, 0x3b, 0xc9, 0x8c, 0xa1, 0x26, 0x3a, 0xa8, 0x15, 0x27 };
    static const uint8_t server_hs[32] = { 0xbe, 0xe8, 0x6d, 0x95, 0x47, 0x6a, 0xa7, 0x24, 0x4b, 0xfc, 0x7a, 0x66, 0x53, 0x85, 0xf8, 0x6e, 0xbd, 0x9e, 0x74, 0x35, 0x58, 0x03, 0x05, 0x7c, 0xfa, 0xe2, 0x0f, 0xb6, 0xa1, 0x95, 0x51, 0xea };
    static const uint8_t key[16] = { 0x95, 0x5f, 0x64, 0xd5, 0x0a, 0xc4, 0xe8, 0x3c, 0x59, 0xcc, 0x9f, 0x39, 0xd2, 0x0d, 0x02, 0xe0 };
    static const uint8_t iv[12] = { 0x07, 0x44, 0xbe, 0x8a, 0x5f, 0x2f, 0x3a, 0x17, 0x8c, 0x22, 0xee, 0x30 };
    static const uint8_t fin[32] = { 0xf4, 0x6f, 0x77, 0x5e, 0xe3, 0xa4, 0xad, 0xd4, 0x3b, 0xdb, 0x92, 0x66, 0xa7, 0x02, 0xca, 0xca, 0x4c, 0xcf, 0xe2, 0xdf, 0x90, 0xa2, 0xaf, 0xb8, 0xd7, 0x4c, 0x44, 0x9f, 0x49, 0xae, 0x45, 0xfb };
    static const uint8_t client_app[32] = { 0x5f, 0x71, 0x9c, 0xd7, 0xbb, 0x7b, 0x52, 0x47, 0xab, 0x87, 0x63, 0x58, 0x4d, 0xd1, 0xf2, 0xc6, 0xc9, 0xb2, 0x12, 0x36, 0x7c, 0x3f, 0x0e, 0x1f, 0x5a, 0x2d, 0x2e, 0x27, 0x31, 0x05, 0xb2, 0x02 };
    static const uint8_t server_app[32] = { 0xf8, 0x41, 0x90, 0x38, 0xe1, 0xed, 0xd1, 0x0e, 0x82, 0x85, 0x74, 0x29, 0x6d, 0x36, 0xf7, 0xd3, 0x29, 0xe9, 0x5d, 0xf5, 0xdf, 0xeb, 0x16, 0x41, 0xa6, 0x53, 0x30, 0x28, 0x06, 0x47, 0xfb, 0x0b };
    static const uint8_t thash[32] = { 0x86, 0x0c, 0x06, 0xed, 0xc0, 0x78, 0x58, 0xee, 0x8e, 0x78, 0xf0, 0xe7, 0x42, 0x8c, 0x58, 0xed, 0xd6, 0xb4, 0x3f, 0x2c, 0xa3, 0xe6, 0xe9, 0x5f, 0x02, 0xf0, 0x63, 0xcf, 0x0e, 0x1c, 0xad, 0x80 };
    uint8_t large[256] = {0};
    RuntimeValue hs_rv = packed(hs, 32), context = packed(thash, 32), none = packed(large, 0);
    secret(hs, 32);
    secret(client_hs, 32);
    secret(server_hs, 32);
    secret(key, 16);
    secret(iv, 12);
    secret(fin, 32);
    secret(client_app, 32);
    secret(server_app, 32);
    expect_array_bytes(rt_tls13_hkdf_expand_label_client_hs(hs_rv, context), client_hs, 32);
    expect_array_bytes(rt_tls13_hkdf_expand_label_server_hs(hs_rv, context), server_hs, 32);
    expect_array_bytes(rt_tls13_hkdf_expand_label_key(packed(server_hs, 32)), key, 16);
    expect_array_bytes(rt_tls13_hkdf_expand_label_iv(packed(server_hs, 32)), iv, 12);
    expect_array_bytes(rt_tls13_hkdf_expand_label_finished(packed(server_hs, 32)), fin, 32);
    /* The general call agrees, and no length may leave its byte. */
    RuntimeValue label = packed((const uint8_t *)"s hs traffic", 12);
    expect_array_bytes(rt_tls13_hkdf_expand_label(hs_rv, label, context, 32), server_hs, 32);
    assert(rt_tls13_hkdf_expand_label(hs_rv, label, packed(large, 256), 32) == NIL_VALUE);
    assert(rt_tls13_hkdf_expand_label(hs_rv, packed(large, 250), context, 32) == NIL_VALUE);
    assert(rt_tls13_hkdf_expand_label(hs_rv, label, context, 256) == NIL_VALUE);
    assert(rt_tls13_hkdf_expand_label_derived(hs_rv, packed(large, 256)) == NIL_VALUE);
    assert(rt_tls13_hkdf_expand_label_client_app(NIL_VALUE, context) == NIL_VALUE);

    /* Application secrets over seven messages of one byte each: 0, 1, .. 6. */
    uint8_t m[7] = {0, 1, 2, 3, 4, 5, 6};
#define SEVEN packed(m, 1), packed(m + 1, 1), packed(m + 2, 1), packed(m + 3, 1), packed(m + 4, 1), packed(m + 5, 1), packed(m + 6, 1)
    assert(rt_tls13_prepare_app_secrets_7(hs_rv, SEVEN) == (32 | (32 << 16)));
    expect_array_bytes(rt_tls13_take_cached_client_app_secret(), client_app, 32);
    assert(rt_tls13_take_cached_client_app_secret() == NIL_VALUE);
    /* The server secret was not taken: the next handshake clears it. */
    RuntimeValue left = _tls_cached_server_app_secret;
    expect_array_bytes(left, server_app, 32);
    assert(rt_tls13_prepare_app_secrets_7(NIL_VALUE, SEVEN) == 0);
    expect_array_bytes(left, large, 32);
    assert(rt_tls13_take_cached_server_app_secret() == NIL_VALUE);

    /* A handshake message comes back out of record 0x31. The nonce is the XOR
     * of IV and number; adding would give another one, as the IV ends in 0x30. */
    static const uint8_t message[6] = { 0x08, 0, 0, 2, 0xaa, 0xbb };
    RuntimeValue record = rt_tls13_record_encrypt(packed(key, 16), packed(iv, 12), 0x31, 0x16, packed(message, 6));
    expect_array_bytes(rt_tls13_record_find_handshake_message(record, packed(key, 16), packed(iv, 12), 0x31, 8), message, 6);
    expect_array_bytes(rt_tls13_record_find_handshake_message(record, packed(key, 16), packed(iv, 12), 0x32, 8), message, 0);
    expect_array_bytes(rt_tls13_record_find_handshake_message(record, packed(key, 15), packed(iv, 12), 0x31, 8), message, 0);
    expect_array_bytes(rt_tls13_record_find_handshake_message(NIL_VALUE, packed(key, 16), packed(iv, 12), 0x31, 8), message, 0);

    /* The calls that do several steps at once agree with the single steps. */
    uint8_t ch[8] = { 0x16, 3, 1, 0, 3, 7, 8, 9 };
    uint8_t sh[5 + 40] = { 0x16, 3, 3, 0, 40, 0, 0x33, 0, 0x24, 0, 0x1d, 0, 0x20 };
    memcpy(sh + 13, bob_public, 32);
    RuntimeValue ch_rv = packed(ch, 8), sh_rv = packed(sh, 45), scalar = packed(alice, 32);
    static const uint8_t early[32] = {
        0x33, 0xad, 0x0a, 0x1c, 0x60, 0x7e, 0xc0, 0x3b, 0x09, 0xe6, 0xcd, 0x98, 0x93, 0x68, 0x0c, 0xe2,
        0x10, 0xad, 0xf3, 0x00, 0xaa, 0x1f, 0x26, 0x60, 0xe1, 0xb2, 0x2e, 0x10, 0xf1, 0x70, 0xf9, 0x2a };
    RuntimeValue derived = rt_tls13_hkdf_expand_label_derived(packed(early, 32), rt_tls13_sha256(none));
    static uint8_t steps[4][32];
    RuntimeValue hs2 = rt_tls13_hkdf_extract(derived, rt_tls13_x25519_shared_secret(scalar, packed(bob_public, 32)));
    secret(memcpy(steps[0], array_bytes(hs2, 32), 32), 32);
    expect_array_bytes(rt_tls13_handshake_secret_from_record(derived, scalar, sh_rv), steps[0], 32);
    RuntimeValue server2 = rt_tls13_hkdf_expand_label_server_hs(hs2, rt_tls13_transcript_hash_record_payloads(ch_rv, sh_rv));
    secret(memcpy(steps[1], array_bytes(server2, 32), 32), 32);
    record = rt_tls13_record_encrypt(rt_tls13_hkdf_expand_label_key(server2), rt_tls13_hkdf_expand_label_iv(server2), 0, 0x16, packed(message, 6));
    expect_array_bytes(rt_tls13_record_find_handshake_message_fd(ch_rv, sh_rv, record, scalar, 0, 8), message, 6);
    expect_array_bytes(rt_tls13_record_find_handshake_message_fd(ch_rv, sh_rv, record, packed(alice, 31), 0, 8), message, 0);
    RuntimeValue hash = rt_tls13_transcript_hash_finished_fd(ch_rv, sh_rv, packed(m, 1), packed(m + 1, 1), packed(m + 2, 1), packed(m + 3, 1));
    RuntimeValue verify = rt_tls13_verify_data_hmac(rt_tls13_hkdf_expand_label_finished(server2), hash);
    memcpy(steps[2], array_bytes(verify, 32), 32);
    expect_array_bytes(rt_tls13_server_finished_verify_data_fd(ch_rv, sh_rv, scalar, packed(m, 1), packed(m + 1, 1), packed(m + 2, 1), packed(m + 3, 1)), steps[2], 32);
    assert(rt_tls13_bytes_equal(verify, packed(steps[2], 32)) == 1);
    assert(rt_tls13_bytes_equal(verify, packed(steps[2], 31)) == 0);
    steps[2][31] ^= 1;
    assert(rt_tls13_bytes_equal(verify, packed(steps[2], 32)) == 0);
    assert(rt_tls13_bytes_equal(NIL_VALUE, NIL_VALUE) == 0);
}

int main(void)
{
    test_x25519();
    test_key_derivation();
    test_key_schedule();

    /* 1. NIST SP 800-38D AES-128-GCM Test Case 1: empty plaintext & empty AAD */
    const uint8_t zero_key[16] = {0};
    const uint8_t zero_nonce[12] = {0};
    const uint8_t nist_tc1_tag[16] = {
        0x58, 0xe2, 0xfc, 0xce, 0xfa, 0x7e, 0x30, 0x61,
        0x36, 0x7f, 0x1d, 0x57, 0xa4, 0xe7, 0x45, 0x5a
    };

    RuntimeValue rv_zero_key_packed = _rt_bytes_new(zero_key, 16);
    RuntimeValue rv_zero_nonce_packed = _rt_bytes_new(zero_nonce, 12);
    RuntimeValue rv_empty = _tls_runtime_array_from_bytes((const uint8_t *)"", 0);
    RuntimeValue rv_tc1_tag = _rt_bytes_new(nist_tc1_tag, 16);

    RuntimeValue dec_tc1 = rt_tls13_aes128_gcm_decrypt(
        rv_zero_key_packed, rv_zero_nonce_packed, rv_empty, rv_empty, rv_tc1_tag
    );
    const uint8_t expected_tc1[1] = {0x01U};
    expect_array_bytes(dec_tc1, expected_tc1, 1);

    /* 2. Round-trip encrypt -> decrypt with BYTE_PACKED inputs and AAD */
    const uint8_t key[16] = {
        0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
        0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f
    };
    const uint8_t nonce[12] = {
        0xa0, 0xa1, 0xa2, 0xa3, 0xa4, 0xa5,
        0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xab
    };
    const uint8_t aad[5] = {0x17, 0x03, 0x03, 0x00, 0x1a};
    const uint8_t pt[10] = {'S', 'i', 'm', 'p', 'l', 'e', 'O', 'S', '!', 0x17};

    secret(key, 16);
    secret(pt, 10);
    RuntimeValue rv_key = _rt_bytes_new(key, 16);
    RuntimeValue rv_nonce = _rt_bytes_new(nonce, 12);
    RuntimeValue rv_aad = _rt_bytes_new(aad, 5);
    RuntimeValue rv_pt = _rt_bytes_new(pt, 10);

    RuntimeValue ct_and_tag = rt_tls13_aes128_gcm_encrypt(rv_key, rv_nonce, rv_pt, rv_aad);
    assert(IS_HEAP(ct_and_tag));
    RuntimeArray *ct_tag_arr = (RuntimeArray *)DECODE_PTR(ct_and_tag);
    assert(ct_tag_arr->len == 26U);

    uint8_t ct_buf[10];
    uint8_t tag_buf[16];
    for (uint32_t i = 0; i < 10U; i++) ct_buf[i] = _rt_bytes_get(ct_tag_arr, i);
    for (uint32_t i = 0; i < 16U; i++) tag_buf[i] = _rt_bytes_get(ct_tag_arr, 10U + i);

    RuntimeValue rv_ct_tagged = _tls_runtime_array_from_bytes(ct_buf, 10);
    RuntimeValue rv_tag_tagged = _tls_runtime_array_from_bytes(tag_buf, 16);

    RuntimeValue dec_ok = rt_tls13_aes128_gcm_decrypt(
        rv_key, rv_nonce, rv_ct_tagged, rv_aad, rv_tag_tagged
    );
    uint8_t expected_ok[11];
    expected_ok[0] = 0x01U;
    memcpy(expected_ok + 1, pt, 10);
    expect_array_bytes(dec_ok, expected_ok, 11);

    /* The same bytes as a TLS record with number 0: header, ciphertext, tag. */
    uint8_t record[31];
    memcpy(record, aad, 5);
    memcpy(record + 5, ct_buf, 10);
    memcpy(record + 15, tag_buf, 16);
    uint8_t inner[10];
    inner[0] = 0x17U;
    memcpy(inner + 1, pt, 9);
    expect_array_bytes(rt_tls13_record_decrypt_compact(rv_key, rv_nonce, 0, _rt_bytes_new(record, 31)), inner, 10);
    expect_array_bytes(rt_tls13_record_decrypt_compact(rv_key, rv_nonce, 1, _rt_bytes_new(record, 31)), inner, 0);

    /* One block, and the same call with a block that is too short. */
    assert(rt_aes128_encrypt_block_into(rv_key, _rt_bytes_new(pt, 10), rv_empty) == -1);
    assert(rt_aes128_encrypt_block_into(rv_key, rv_key, rv_empty) == 0);

    /* 3. Forged tag (1-bit flip) -> [0x00] */
    uint8_t bad_tag[16];
    memcpy(bad_tag, tag_buf, 16);
    bad_tag[15] ^= 0x01U;
    RuntimeValue rv_bad_tag = _rt_bytes_new(bad_tag, 16);
    RuntimeValue dec_forged = rt_tls13_aes128_gcm_decrypt(
        rv_key, rv_nonce, rv_ct_tagged, rv_aad, rv_bad_tag
    );
    const uint8_t expected_forged[1] = {0x00U};
    expect_array_bytes(dec_forged, expected_forged, 1);

    /* 4. Wrong key/nonce/tag lengths (short & oversized) -> [] */
    const uint8_t key17[17] = {0};
    const uint8_t nonce13[13] = {0};
    const uint8_t tag17[17] = {0};
    RuntimeValue rv_short_key = _rt_bytes_new(key, 15);
    RuntimeValue rv_long_key = _rt_bytes_new(key17, 17);
    RuntimeValue rv_short_nonce = _rt_bytes_new(nonce, 11);
    RuntimeValue rv_long_nonce = _rt_bytes_new(nonce13, 13);
    RuntimeValue rv_short_tag = _rt_bytes_new(tag_buf, 15);
    RuntimeValue rv_long_tag = _rt_bytes_new(tag17, 17);

    expect_array_bytes(
        rt_tls13_aes128_gcm_decrypt(rv_short_key, rv_nonce, rv_ct_tagged, rv_aad, rv_tag_tagged),
        (const uint8_t *)"", 0
    );
    expect_array_bytes(
        rt_tls13_aes128_gcm_decrypt(rv_long_key, rv_nonce, rv_ct_tagged, rv_aad, rv_tag_tagged),
        (const uint8_t *)"", 0
    );
    expect_array_bytes(
        rt_tls13_aes128_gcm_decrypt(rv_key, rv_short_nonce, rv_ct_tagged, rv_aad, rv_tag_tagged),
        (const uint8_t *)"", 0
    );
    expect_array_bytes(
        rt_tls13_aes128_gcm_decrypt(rv_key, rv_long_nonce, rv_ct_tagged, rv_aad, rv_tag_tagged),
        (const uint8_t *)"", 0
    );
    expect_array_bytes(
        rt_tls13_aes128_gcm_decrypt(rv_key, rv_nonce, rv_ct_tagged, rv_aad, rv_short_tag),
        (const uint8_t *)"", 0
    );
    expect_array_bytes(
        rt_tls13_aes128_gcm_decrypt(rv_key, rv_nonce, rv_ct_tagged, rv_aad, rv_long_tag),
        (const uint8_t *)"", 0
    );
    expect_array_bytes(
        rt_tls13_aes128_gcm_decrypt(NIL_VALUE, rv_nonce, rv_ct_tagged, rv_aad, rv_tag_tagged),
        (const uint8_t *)"", 0
    );

    /* 5. Invalid/oversized ciphertext_rv paired with valid TC1 tag -> [] (never [0x01] or [0x00]) */
    expect_array_bytes(
        rt_tls13_aes128_gcm_decrypt(rv_zero_key_packed, rv_zero_nonce_packed, NIL_VALUE, rv_empty, rv_tc1_tag),
        (const uint8_t *)"", 0
    );
    expect_array_bytes(
        rt_tls13_aes128_gcm_decrypt(rv_zero_key_packed, rv_zero_nonce_packed, ENCODE_INT(42), rv_empty, rv_tc1_tag),
        (const uint8_t *)"", 0
    );
    RuntimeArray wrong_type_obj;
    memset(&wrong_type_obj, 0, sizeof(wrong_type_obj));
    wrong_type_obj.hdr.object_type = 1U; /* HEAP_STRING != HEAP_ARRAY */
    wrong_type_obj.len = 0U;
    expect_array_bytes(
        rt_tls13_aes128_gcm_decrypt(rv_zero_key_packed, rv_zero_nonce_packed, ENCODE_PTR(&wrong_type_obj), rv_empty, rv_tc1_tag),
        (const uint8_t *)"", 0
    );
    RuntimeArray wrap_len_obj;
    memset(&wrap_len_obj, 0, sizeof(wrap_len_obj));
    wrap_len_obj.hdr.object_type = HEAP_ARRAY;
    wrap_len_obj.len = 1ULL << 32; /* Must fail 64-bit cap before narrowing to uint32_t(0) */
    expect_array_bytes(
        rt_tls13_aes128_gcm_decrypt(rv_zero_key_packed, rv_zero_nonce_packed, ENCODE_PTR(&wrap_len_obj), rv_empty, rv_tc1_tag),
        (const uint8_t *)"", 0
    );
    /* Valid empty [] + valid TC1 tag still returns [0x01] */
    expect_array_bytes(
        rt_tls13_aes128_gcm_decrypt(rv_zero_key_packed, rv_zero_nonce_packed, rv_empty, rv_empty, rv_tc1_tag),
        expected_tc1, 1
    );
    /* Invalid plaintext_rv to encrypt fails closed with NIL_VALUE */
    assert(rt_tls13_aes128_gcm_encrypt(rv_key, rv_nonce, NIL_VALUE, rv_aad) == NIL_VALUE);
    assert(rt_tls13_aes128_gcm_encrypt(rv_key, rv_nonce, ENCODE_PTR(&wrap_len_obj), rv_aad) == NIL_VALUE);

    assert(freed > 100);
    printf("PASS rt_tls13_aes128_gcm_decrypt host C harness (8 test groups), %d freed blocks without a secret\n", freed);
    return 0;
}
