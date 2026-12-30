/* Freestanding RV64 AES-GCM helper for SSH/TLS live paths, AES-128 and AES-256. */

#include <stdint.h>
#include <stddef.h>
extern void *memcpy(void *, const void *, size_t);
extern void *memset(void *, int, size_t);
#include "../../shared/aes_gcm.h"

typedef long long spl_i64;
typedef unsigned long long spl_u64;
typedef unsigned int spl_u32;
typedef unsigned char spl_u8;

#ifndef rt_byte_array_new_len
extern spl_i64 rt_byte_array_new_len(spl_i64 len_value);
#endif
#ifndef rt_array_len
extern spl_i64 rt_array_len(spl_i64 array_value);
#endif
#ifndef rt_array_get
extern spl_i64 rt_array_get(spl_i64 collection, spl_i64 index_value);
#endif
#ifndef rt_array_data_ptr
extern spl_i64 rt_array_data_ptr(spl_i64 collection);
#endif

/* A sanity limit, far above an SSH packet (35000 bytes) or a TLS record. */
#define AES256_GCM_MAX_INPUT 0x1000000ULL

#include "rv64_crypto_array_abi.h"

static int rt_copy_bytes_in(spl_i64 array_value, spl_u8 *out, spl_u64 cap, spl_u64 *len_out) {
    spl_u64 len = (spl_u64)rt_array_len(array_value);
    if (len > cap) {
        return 0;
    }
    for (spl_u64 i = 0ULL; i < len; i = i + 1ULL) {
        spl_i64 value = rt_crypto_array_get(array_value, (spl_i64)i);
        out[i] = (spl_u8)((spl_u64)rt_index_arg(value) & 0xffULL);
    }
    *len_out = len;
    return 1;
}

#ifndef rt_crypto_out_new
/* A new byte array of `len` bytes, or 0 when there is no memory for it. */
static spl_i64 rt_crypto_out_new(spl_u64 len) {
    spl_i64 out = rt_crypto_byte_array_new_len((spl_i64)len);
    return rt_array_data_ptr(out) ? out : 0;
}

static void rt_crypto_out_set(spl_i64 out, spl_u64 index, spl_u8 value) {
    ((spl_i64 *)(spl_u64)rt_array_data_ptr(out))[index] = rt_int((spl_i64)value);
}
#endif

/* The next piece of an array, at most `cap` bytes from `off`; returns its length. */
static spl_u64 rt_load_piece(spl_i64 array_value, spl_u64 off, spl_u64 len, spl_u8 *piece, spl_u64 cap) {
    spl_u64 take = len - off < cap ? len - off : cap;
    for (spl_u64 i = 0ULL; i < take; i = i + 1ULL) {
        piece[i] = (spl_u8)((spl_u64)rt_index_arg(rt_crypto_array_get(array_value, (spl_i64)(off + i))) & 0xffULL);
    }
    return take;
}

/* The input is read, and the output written, one batch of blocks at a time, so no
 * message is ever on the stack. */
static void gcm_hash_array(AesGcm *st, spl_i64 array_value, spl_u64 len) {
    spl_u8 piece[AES_GCM_BATCH];
    for (spl_u64 off = 0ULL; off < len; off = off + AES_GCM_BATCH) {
        aes_gcm_hash(st, piece, rt_load_piece(array_value, off, len, piece, AES_GCM_BATCH));
    }
}

/* ciphertext || tag, or an empty array when an argument is refused. */
static spl_i64 gcm_seal_array(spl_u64 key_want, spl_i64 key_value, spl_i64 nonce_value, spl_i64 plaintext_value, spl_i64 aad_value) {
    spl_u8 key[32], nonce[12], tag[16], piece[AES_GCM_BATCH];
    spl_u64 key_len = 0ULL, nonce_len = 0ULL;
    spl_u64 pt_len = (spl_u64)rt_array_len(plaintext_value);
    spl_u64 aad_len = (spl_u64)rt_array_len(aad_value);
    AesGcm st;
    spl_i64 out = 0;
    if (rt_copy_bytes_in(key_value, key, 32ULL, &key_len) &&
        rt_copy_bytes_in(nonce_value, nonce, 12ULL, &nonce_len) &&
        key_len == key_want && nonce_len == 12ULL &&
        pt_len <= AES256_GCM_MAX_INPUT && aad_len <= AES256_GCM_MAX_INPUT) {
        out = rt_crypto_out_new(pt_len + 16ULL);
    }
    if (out) {
        aes_gcm_start(&st, key, (uint32_t)key_want * 8U, nonce);
        gcm_hash_array(&st, aad_value, aad_len);
        for (spl_u64 off = 0ULL; off < pt_len; off = off + AES_GCM_BATCH) {
            spl_u64 take = rt_load_piece(plaintext_value, off, pt_len, piece, AES_GCM_BATCH);
            aes_gcm_crypt(&st, piece, piece, take);
            aes_gcm_hash(&st, piece, take);
            for (spl_u64 i = 0ULL; i < take; i = i + 1ULL) {
                rt_crypto_out_set(out, off + i, piece[i]);
            }
        }
        aes_gcm_tag(&st, aad_len, pt_len, tag);
        for (spl_u64 i = 0ULL; i < 16ULL; i = i + 1ULL) {
            rt_crypto_out_set(out, pt_len + i, tag[i]);
        }
    }
    aes_gcm_wipe(key, sizeof(key));
    aes_gcm_end(&st);
    return out ? out : rt_empty_bytes();
}

/* [1] || plaintext, [0] when the tag is wrong, or an empty array when an
 * argument is refused. Nothing is decrypted before the tag is accepted. */
static spl_i64 gcm_open_array(spl_u64 key_want, spl_i64 key_value, spl_i64 nonce_value, spl_i64 ciphertext_value, spl_i64 aad_value, spl_i64 tag_value) {
    spl_u8 key[32], nonce[12], tag[16], expected[16], piece[AES_GCM_BATCH];
    spl_u64 key_len = 0ULL, nonce_len = 0ULL, tag_len = 0ULL;
    spl_u64 ct_len = (spl_u64)rt_array_len(ciphertext_value);
    spl_u64 aad_len = (spl_u64)rt_array_len(aad_value);
    AesGcm st;
    spl_i64 out = 0;
    if (rt_copy_bytes_in(key_value, key, 32ULL, &key_len) &&
        rt_copy_bytes_in(nonce_value, nonce, 12ULL, &nonce_len) &&
        rt_copy_bytes_in(tag_value, tag, 16ULL, &tag_len) &&
        key_len == key_want && nonce_len == 12ULL && tag_len == 16ULL &&
        ct_len <= AES256_GCM_MAX_INPUT && aad_len <= AES256_GCM_MAX_INPUT) {
        aes_gcm_start(&st, key, (uint32_t)key_want * 8U, nonce);
        gcm_hash_array(&st, aad_value, aad_len);
        gcm_hash_array(&st, ciphertext_value, ct_len);
        aes_gcm_tag(&st, aad_len, ct_len, expected);
        int accepted = aes_gcm_tag_matches(expected, tag);
        out = rt_crypto_out_new(accepted ? ct_len + 1ULL : 1ULL);
        if (out) {
            rt_crypto_out_set(out, 0ULL, accepted ? 1U : 0U);
        }
        for (spl_u64 off = 0ULL; out && accepted && off < ct_len; off = off + AES_GCM_BATCH) {
            spl_u64 take = rt_load_piece(ciphertext_value, off, ct_len, piece, AES_GCM_BATCH);
            aes_gcm_crypt(&st, piece, piece, take);
            for (spl_u64 i = 0ULL; i < take; i = i + 1ULL) {
                rt_crypto_out_set(out, off + i + 1ULL, piece[i]);
            }
        }
        aes_gcm_wipe(expected, sizeof(expected));
        aes_gcm_wipe(piece, sizeof(piece));
    }
    aes_gcm_wipe(key, sizeof(key));
    aes_gcm_end(&st);
    return out ? out : rt_empty_bytes();
}

spl_i64 rt_tls13_aes256_gcm_encrypt(spl_i64 key_value, spl_i64 nonce_value, spl_i64 plaintext_value, spl_i64 aad_value) {
    return gcm_seal_array(32ULL, key_value, nonce_value, plaintext_value, aad_value);
}

spl_i64 rt_tls13_aes256_gcm_decrypt(spl_i64 key_value, spl_i64 nonce_value, spl_i64 ciphertext_value, spl_i64 aad_value, spl_i64 tag_value) {
    return gcm_open_array(32ULL, key_value, nonce_value, ciphertext_value, aad_value, tag_value);
}

#ifndef AES128_GCM_ELSEWHERE /* the x86_64 boot file has its own */
spl_i64 rt_tls13_aes128_gcm_encrypt(spl_i64 key_value, spl_i64 nonce_value, spl_i64 plaintext_value, spl_i64 aad_value) {
    return gcm_seal_array(16ULL, key_value, nonce_value, plaintext_value, aad_value);
}

spl_i64 rt_tls13_aes128_gcm_decrypt(spl_i64 key_value, spl_i64 nonce_value, spl_i64 ciphertext_value, spl_i64 aad_value, spl_i64 tag_value) {
    return gcm_open_array(16ULL, key_value, nonce_value, ciphertext_value, aad_value, tag_value);
}
#endif
