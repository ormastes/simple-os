/* shared/aes_gcm.h on this host: against OpenSSL and the vectors of the GCM
 * specification, with 128 and 256 bit keys; the same steps and the same addresses
 * for other keys and texts; no key left on the stack. aes_gcm.shs builds it. */
#define _GNU_SOURCE
#include <openssl/evp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>
#include "../../../../examples/simple_os/arch/shared/aes_gcm.h"

/* Every block that runs and every address that is read or written goes in here. */
#define PLAIN __attribute__((no_sanitize("coverage")))
static uint64_t path = 1, steps;
PLAIN static void note(uint64_t v) { path = (path ^ v) * 0x100000001b3ull; path ^= path >> 29; steps++; }
PLAIN void __sanitizer_cov_trace_pc(void) { note((uintptr_t)__builtin_return_address(0)); }
#define SEEN(n) PLAIN void __sanitizer_cov_load##n(void *p) { note((uintptr_t)p); } \
                PLAIN void __sanitizer_cov_store##n(void *p) { note(~(uintptr_t)p); }
SEEN(1) SEEN(2) SEEN(4) SEEN(8) SEEN(16)

#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); puts(""); exit(1); } } while (0)
static uint8_t key[32], nonce[12], aad[600], text[600], out[600], tag[16];
static unsigned bits; static size_t aad_len, text_len, piece;
static int wipe;

static void seal(void) {
    AesGcm st;
    aes_gcm_start(&st, key, bits, nonce);
    aes_gcm_hash(&st, aad, aad_len);
    for (size_t off = 0; off < text_len; off += piece) {
        size_t n = text_len - off < piece ? text_len - off : piece;
        aes_gcm_crypt(&st, text + off, out + off, n);
        aes_gcm_hash(&st, out + off, n);
    }
    aes_gcm_tag(&st, aad_len, text_len, tag);
    if (wipe) aes_gcm_end(&st);
}
static void only_end(void) { AesGcm st; aes_gcm_end(&st); }

static void openssl(uint8_t *ct, uint8_t *want) {
    int l; EVP_CIPHER_CTX *c = EVP_CIPHER_CTX_new();
    if (EVP_EncryptInit_ex(c, bits == 128 ? EVP_aes_128_gcm() : EVP_aes_256_gcm(), 0, key, nonce) != 1) exit(2);
    if (aad_len) EVP_EncryptUpdate(c, 0, &l, aad, aad_len);
    if (text_len) EVP_EncryptUpdate(c, ct, &l, text, text_len);
    EVP_EncryptFinal_ex(c, ct + text_len, &l);
    EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_GET_TAG, 16, want); EVP_CIPHER_CTX_free(c);
}
static uint64_t seed = 88172645463325252ull;
static void fill(uint8_t *p, size_t n) {
    while (n--) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; *p++ = seed >> 32; }
}
static uint64_t path_of(void) { path = 1; steps = 0; seal(); return path; }

static uint8_t stack[1 << 16] __attribute__((aligned(16)));
static ucontext_t home, away;
static size_t depth(void (*call)(void)) {
    memset(stack, 0xa5, sizeof stack);
    getcontext(&away);
    away.uc_stack.ss_sp = stack; away.uc_stack.ss_size = sizeof stack; away.uc_link = &home;
    makecontext(&away, call, 0); swapcontext(&home, &away);
    size_t i = 0; while (stack[i] == 0xa5) i++;
    return sizeof stack - i;
}

int main(void) {
    static const struct { unsigned bits; size_t n; const char *ct, *tag; } nist[] = { /* cases 1, 2, 13, 14 */
        {128, 0, "", "\x58\xe2\xfc\xce\xfa\x7e\x30\x61\x36\x7f\x1d\x57\xa4\xe7\x45\x5a"},
        {128, 16, "\x03\x88\xda\xce\x60\xb6\xa3\x92\xf3\x28\xc2\xb9\x71\xb2\xfe\x78",
                  "\xab\x6e\x47\xd4\x2c\xec\x13\xbd\xf5\x3a\x67\xb2\x12\x57\xbd\xdf"},
        {256, 0, "", "\x53\x0f\x8a\xfb\xc7\x45\x36\xb9\xa9\x63\xb4\xf1\xc4\xcb\x73\x8b"},
        {256, 16, "\xce\xa7\x40\x3d\x4d\x60\x6b\x6e\x07\x4e\xc5\xd3\xba\xf3\x9d\x18",
                  "\xd0\xd1\xc8\xa7\x99\x99\x6b\xf0\x26\x5b\x98\xb5\xd4\x8a\xb9\x19"},
    };
    wipe = 1; piece = 64;
    for (int i = 0; i < 4; i++) {
        bits = nist[i].bits; text_len = nist[i].n; seal();
        CHECK(!memcmp(out, nist[i].ct, text_len) && !memcmp(tag, nist[i].tag, 16), "NIST vector %d", i);
    }
    static const size_t aads[] = {0, 1, 5, 13, 16, 17, 31, 64, 65, 500};
    int n = 0;
    for (bits = 128; bits <= 256; bits += 128)
        for (text_len = 0; text_len <= 600; text_len += text_len < 140 ? 1 : 23)
            for (int a = 0; a < 10; a++, n++) {
                uint8_t ct[616], want[16];
                aad_len = aads[a]; piece = n % 3 == 0 ? 16 : n % 3 == 1 ? 64 : 1024;
                fill(key, 32); fill(nonce, 12); fill(aad, aad_len); fill(text, text_len);
                openssl(ct, want); seal();
                CHECK(!memcmp(out, ct, text_len) && !memcmp(tag, want, 16), "%u bits, %zu + %zu bytes", bits, aad_len, text_len);
                CHECK(aes_gcm_tag_matches(tag, want), "the right tag is refused");
                want[n % 16] ^= 1 << (n / 16 % 8);
                CHECK(!aes_gcm_tag_matches(tag, want), "an altered tag is accepted");
            }
    int paths = 0;
    for (bits = 128; bits <= 256; bits += 128)
        for (text_len = 0; text_len <= 200; text_len += 67) {
            aad_len = 13; piece = 64;
            memset(key, 0, 32); memset(text, 0, 600); memset(aad, 0, 600);
            uint64_t first = path_of();
#ifdef TRACED
            CHECK(steps > 1000, "nothing was traced");
#endif
            for (int i = 0; i < 20; i++, paths++) {
                if (i) { fill(key, 32); fill(text, 600); fill(aad, 600); } else memset(key, 0xff, 32);
                CHECK(path_of() == first, "%u bits, %zu bytes: another path for another key", bits, text_len);
            }
        }
    text_len = 200; wipe = 0;
    size_t used = 0;
    for (bits = 128; bits <= 256; bits += 128) { size_t d = depth(seal); if (d > used) used = d; }
    size_t wiped = depth(only_end);
#ifndef TRACED /* tracing takes stack of its own */
    CHECK(wiped >= used, "the calls use %zu bytes of stack, but %zu are cleared", used, wiped);
#endif
    wipe = 1; depth(seal);
    for (int j = 0; j + 8 <= 32; j++) CHECK(!memmem(stack, sizeof stack, key + j, 8), "the stack holds the key");
    printf("%d messages, %d paths, %zu of %zu bytes of stack: ok\n", n, paths, used, wiped);
    return 0;
}
