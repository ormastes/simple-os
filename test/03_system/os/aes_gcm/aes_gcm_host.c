/* AES-GCM boot helper against OpenSSL, on the runtime array layout of x86_64
 * (packed [u8] in, packed out; AES-256 only, the boot file has AES-128) or of
 * riscv64 (one slot per byte; AES-128 and AES-256). */
#include <openssl/evp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef long long i64;
typedef struct { uint8_t type, flags; uint16_t r; uint32_t size; uint64_t len, cap; i64 *items; } Arr;
extern i64 rt_tls13_aes256_gcm_encrypt(i64, i64, i64, i64);
extern i64 rt_tls13_aes256_gcm_decrypt(i64, i64, i64, i64, i64);
#ifndef PACKED
extern i64 rt_tls13_aes128_gcm_encrypt(i64, i64, i64, i64);
extern i64 rt_tls13_aes128_gcm_decrypt(i64, i64, i64, i64, i64);
#endif
static i64 (*encrypt)(i64, i64, i64, i64) = rt_tls13_aes256_gcm_encrypt;
static i64 (*decrypt)(i64, i64, i64, i64, i64) = rt_tls13_aes256_gcm_decrypt;
static int key_size = 32;

static Arr *arr(i64 v) { return (Arr *)(uintptr_t)(v & ~7LL); }
i64 rt_byte_array_new_len(i64 n) {
    Arr *a = calloc(1, sizeof *a); a->type = 2; a->len = a->cap = n; a->items = calloc(n + 1, 8);
    return (i64)(uintptr_t)a | 1;
}
i64 rt_array_len(i64 v) { return arr(v)->len; }
i64 rt_array_data_ptr(i64 v) { return (i64)(uintptr_t)arr(v)->items; }
i64 rt_array_get(i64 v, i64 i) { return i >= 0 && (uint64_t)i < arr(v)->len ? arr(v)->items[i] : 3; }

static i64 make(const uint8_t *p, size_t n) {
    i64 v = rt_byte_array_new_len(n); Arr *a = arr(v);
#ifdef PACKED
    a->flags = 8; memcpy(a->items, p, n);
#else
    for (size_t i = 0; i < n; i++) a->items[i] = (i64)p[i] << 3;
#endif
    return v;
}
static uint8_t at(i64 v, size_t i) {
    return arr(v)->flags & 8 ? ((uint8_t *)arr(v)->items)[i] : (uint8_t)(arr(v)->items[i] >> 3);
}
static int same(i64 v, size_t from, const uint8_t *p, size_t n) {
    if (arr(v)->len < from + n) return 0;
    for (size_t i = 0; i < n; i++) if (at(v, from + i) != p[i]) return 0;
    return 1;
}
static int bad, print_tag;
static void check(const char *what, size_t n, size_t aad, int ok) {
    if (!ok) { bad++; printf("BAD %d %s len=%zu aad=%zu\n", key_size * 8, what, n, aad); }
}
static void one(size_t n, size_t an) {
    static uint8_t pt[40000], ct[40016], aad[40000]; uint8_t key[32], iv[12], tag[16]; int l;
    for (size_t i = 0; i < n; i++) pt[i] = (uint8_t)(i * 167 + (i >> 8) + n);
    for (size_t i = 0; i < an; i++) aad[i] = (uint8_t)(i * 59 + 3);
    for (int i = 0; i < 32; i++) key[i] = (uint8_t)(i * 7 + n); for (int i = 0; i < 12; i++) iv[i] = (uint8_t)(i * 13 + n);
    EVP_CIPHER_CTX *c = EVP_CIPHER_CTX_new();
    if (EVP_EncryptInit_ex(c, key_size == 16 ? EVP_aes_128_gcm() : EVP_aes_256_gcm(), 0, key, iv) != 1) exit(2);
    if (an) EVP_EncryptUpdate(c, 0, &l, aad, an);
    if (n) EVP_EncryptUpdate(c, ct, &l, pt, n);
    EVP_EncryptFinal_ex(c, ct + n, &l); EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_GET_TAG, 16, tag); EVP_CIPHER_CTX_free(c);
    memcpy(ct + n, tag, 16);
    if (print_tag) { for (int i = 0; i < 16; i++) printf("%02x", tag[i]); puts(""); return; }
    i64 k = make(key, key_size), v = make(iv, 12), a = make(aad, an), t = make(tag, 16), body = make(ct, n);
    i64 enc = encrypt(k, v, make(pt, n), a);
    check("encrypt", n, an, arr(enc)->len == n + 16 && same(enc, 0, ct, n + 16));
    i64 dec = decrypt(k, v, body, a, t);
    check("decrypt", n, an, arr(dec)->len == n + 1 && at(dec, 0) == 1 && same(dec, 1, pt, n));
    for (int b = 0; b < 128; b += 9) {
        tag[b / 8] ^= 1 << (b % 8);
        i64 r = decrypt(k, v, body, a, make(tag, 16));
        check("altered tag", n, an, arr(r)->len == 1 && at(r, 0) == 0);
        tag[b / 8] ^= 1 << (b % 8);
    }
    if (n) {
        ct[n - 1] ^= 0x80;
        i64 r = decrypt(k, v, make(ct, n), a, t);
        check("altered last byte", n, an, arr(r)->len == 1 && at(r, 0) == 0);
    }
    if (an) {
        aad[an - 1] ^= 1;
        i64 r = decrypt(k, v, body, make(aad, an), t);
        check("altered aad", n, an, arr(r)->len == 1 && at(r, 0) == 0);
    }
    check("short tag", n, an, arr(decrypt(k, v, body, a, make(tag, 15)))->len == 0);
    check("short key", n, an, arr(encrypt(make(key, key_size - 1), v, body, a))->len == 0);
    check("long nonce", n, an, arr(encrypt(k, make(ct, n + 13), body, a))->len == 0);
}
/* With a length as argument: print the tag that OpenSSL computes for it. */
int main(int argc, char **argv) {
    if (argc > 1) { print_tag = 1; one((size_t)atoi(argv[1]), 4); return 0; }
    static const size_t sizes[] = {0, 1, 15, 16, 17, 4095, 4096, 4097, 32768, 35000};
    int n = 0;
    for (;;) {
        for (size_t i = 0; i < sizeof sizes / sizeof *sizes; i++) {
            one(sizes[i], 4); one(sizes[i], 0); n += 2;
        }
        one(17, 5000); n++;
#ifndef PACKED
        if (key_size == 32) { encrypt = rt_tls13_aes128_gcm_encrypt; decrypt = rt_tls13_aes128_gcm_decrypt; key_size = 16; continue; }
#endif
        break;
    }
    printf("%s aes-gcm %d message(s), %d wrong\n", bad ? "FAIL" : "PASS", n, bad);
    return bad != 0;
}
