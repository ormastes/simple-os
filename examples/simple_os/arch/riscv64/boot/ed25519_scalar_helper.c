/* Freestanding RV64 Ed25519 scalar helpers.
 *
 * This keeps the live SSH lane on native scalar reduction for the nonce/challenge
 * paths while preserving the pure-Simple scalar code elsewhere.
 */

typedef long long spl_i64;
typedef unsigned long long spl_u64;
typedef unsigned char spl_u8;

extern spl_i64 rt_byte_array_new_len(spl_i64 len_value);
extern spl_i64 rt_array_len(spl_i64 array_value);
extern spl_i64 rt_array_get(spl_i64 collection, spl_i64 index_value);
extern spl_i64 rt_array_data_ptr(spl_i64 collection);
extern void rt_crypto_sha512_head(const spl_u8 *head, spl_u64 head_len, spl_i64 data_value, spl_u8 out[64]);

#include "rv64_crypto_array_abi.h"

static int rt_copy_64_bytes_in(spl_i64 array_value, spl_u8 out[64]) {
    if ((spl_u64)rt_array_len(array_value) != 64ULL) {
        return 0;
    }
    for (spl_u64 i = 0; i < 64ULL; i = i + 1ULL) {
        spl_i64 value = rt_crypto_array_get(array_value, (spl_i64)i);
        out[i] = (spl_u8)((spl_u64)rt_index_arg(value) & 0xffULL);
    }
    return 1;
}

static int rt_copy_32_bytes_in(spl_i64 array_value, spl_u8 out[32]) {
    if ((spl_u64)rt_array_len(array_value) != 32ULL) {
        return 0;
    }
    for (spl_u64 i = 0; i < 32ULL; i = i + 1ULL) {
        spl_i64 value = rt_crypto_array_get(array_value, (spl_i64)i);
        out[i] = (spl_u8)((spl_u64)rt_index_arg(value) & 0xffULL);
    }
    return 1;
}

static spl_i64 rt_copy_32_bytes_out(const spl_u8 in[32]) {
    spl_i64 out = rt_crypto_byte_array_new_len(32);
    spl_i64 *data = (spl_i64 *)(spl_u64)rt_array_data_ptr(out);
    if (!data) {
        return rt_empty_bytes();
    }
    for (spl_u64 i = 0; i < 32ULL; i = i + 1ULL) {
        data[i] = rt_int((spl_i64)in[i]);
    }
    return out;
}

static spl_i64 rt_copy_64_bytes_out(const spl_u8 in[64]) {
    spl_i64 out = rt_crypto_byte_array_new_len(64);
    spl_i64 *data = (spl_i64 *)(spl_u64)rt_array_data_ptr(out);
    if (!data) {
        return rt_empty_bytes();
    }
    for (spl_u64 i = 0; i < 64ULL; i = i + 1ULL) {
        data[i] = rt_int((spl_i64)in[i]);
    }
    return out;
}

/* The curve and hash code keeps digits of the scalar and message words in its own
 * frames. Call this from the function that called it: this frame covers those. */
static __attribute__((noinline)) void ed25519_wipe_stack(void) {
    spl_u8 frames[4096];
    rt_crypto_wipe(frames, sizeof(frames));
}

static void ed25519_clamp_scalar(spl_u8 a[32]) {
    a[0] &= 248u;
    a[31] &= 127u;
    a[31] |= 64u;
}

#include "../../../../../../src/compiler_rust/vendor/ring/crypto/mem.c"
#include "../../../../../../src/compiler_rust/vendor/ring/crypto/curve25519/curve25519.c"

static void ed25519_encode_point(spl_u8 out[32], const ge_p3 *p) {
    fe recip;
    fe x;
    fe y;
    fe_invert(&recip, &p->Z);
    fe_mul_ttt(&x, &p->X, &recip);
    fe_mul_ttt(&y, &p->Y, &recip);
    fe_tobytes(out, &y);
    out[31] ^= fe_isnegative(&x) << 7;
}

spl_i64 rt_ed25519_sc_reduce_64(spl_i64 scalar64_value) {
    spl_u8 scalar[64];
    if (!rt_copy_64_bytes_in(scalar64_value, scalar)) {
        return rt_empty_bytes();
    }
    x25519_sc_reduce(scalar);
    spl_i64 result = rt_copy_32_bytes_out(scalar);
    rt_crypto_wipe(scalar, sizeof(scalar));
    ed25519_wipe_stack();
    return result;
}

spl_i64 rt_ed25519_sc_muladd(spl_i64 a_value, spl_i64 b_value, spl_i64 c_value) {
    spl_u8 a[32];
    spl_u8 b[32];
    spl_u8 c[32];
    spl_u8 out[32];
    spl_i64 result;
    if (rt_copy_32_bytes_in(a_value, a) &&
        rt_copy_32_bytes_in(b_value, b) &&
        rt_copy_32_bytes_in(c_value, c)) {
        x25519_sc_muladd(out, a, b, c);
        result = rt_copy_32_bytes_out(out);
    } else {
        result = rt_empty_bytes();
    }
    rt_crypto_wipe(a, sizeof(a));
    rt_crypto_wipe(b, sizeof(b));
    rt_crypto_wipe(c, sizeof(c));
    ed25519_wipe_stack();
    return result;
}

/* An empty array when an argument is refused or there is no memory. */
spl_i64 rt_ed25519_sign_seed(spl_i64 seed_value, spl_i64 public_key_value, spl_i64 message_value) {
    spl_u8 seed[32];
    spl_u8 h[64];
    spl_u8 nonce[64];
    spl_u8 head[64]; /* R, then the public key */
    spl_u8 k[64];
    spl_u8 sig[64];
    ge_p3 r_point;
    spl_i64 no_bytes = rt_empty_bytes();
    spl_i64 result = no_bytes;
    if (rt_copy_32_bytes_in(seed_value, seed) && rt_copy_32_bytes_in(public_key_value, head + 32)) {
        rt_crypto_sha512_head(seed, 32ULL, no_bytes, h);
        ed25519_clamp_scalar(h);
        rt_crypto_sha512_head(h + 32, 32ULL, message_value, nonce);
        x25519_sc_reduce(nonce);
        x25519_ge_scalarmult_base(&r_point, nonce, 0);
        ed25519_encode_point(head, &r_point);

        rt_crypto_sha512_head(head, 64ULL, message_value, k);
        x25519_sc_reduce(k);
        x25519_sc_muladd(sig + 32, k, h, nonce);
        for (spl_u64 i = 0; i < 32ULL; i = i + 1ULL) {
            sig[i] = head[i];
        }
        result = rt_copy_64_bytes_out(sig);
    }
    rt_crypto_wipe(seed, sizeof(seed));
    rt_crypto_wipe(h, sizeof(h));
    rt_crypto_wipe(nonce, sizeof(nonce));
    /* The point as well: its Z belongs to the scalar. */
    rt_crypto_wipe(&r_point, sizeof(r_point));
    ed25519_wipe_stack();
    return result;
}
