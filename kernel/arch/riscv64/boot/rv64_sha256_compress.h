/* The SHA-256 round function: TLS/SSH hashes and the conditioning of the Zkr seed. */
#pragma once
#include <stdint.h>

typedef uint32_t rv64_u32;

static rv64_u32 rotr32(rv64_u32 x, rv64_u32 n) {
    return (x >> n) | (x << (32U - n));
}

static rv64_u32 ch32(rv64_u32 x, rv64_u32 y, rv64_u32 z) {
    return (x & y) ^ ((~x) & z);
}

static rv64_u32 maj32(rv64_u32 x, rv64_u32 y, rv64_u32 z) {
    return (x & y) ^ (x & z) ^ (y & z);
}

static rv64_u32 bsig0(rv64_u32 x) {
    return rotr32(x, 2U) ^ rotr32(x, 13U) ^ rotr32(x, 22U);
}

static rv64_u32 bsig1(rv64_u32 x) {
    return rotr32(x, 6U) ^ rotr32(x, 11U) ^ rotr32(x, 25U);
}

static rv64_u32 ssig0(rv64_u32 x) {
    return rotr32(x, 7U) ^ rotr32(x, 18U) ^ (x >> 3U);
}

static rv64_u32 ssig1(rv64_u32 x) {
    return rotr32(x, 17U) ^ rotr32(x, 19U) ^ (x >> 10U);
}

static const rv64_u32 k256[64] = {
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U,
    0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
    0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U,
    0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
    0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
    0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
    0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U,
    0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
    0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U,
    0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
    0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U,
    0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
    0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U,
    0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
    0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
    0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U
};

static void sha256_compress(rv64_u32 state[8], const uint8_t block[64]) {
    rv64_u32 w[64];
    rv64_u32 a, b, c, d, e, f, g, h;
    rv64_u32 t1, t2;
    rv64_u32 i;

    for (i = 0; i < 16U; i++) {
        rv64_u32 j = i * 4U;
        w[i] = ((rv64_u32)block[j] << 24) |
               ((rv64_u32)block[j + 1U] << 16) |
               ((rv64_u32)block[j + 2U] << 8) |
               (rv64_u32)block[j + 3U];
    }
    for (i = 16U; i < 64U; i++) {
        w[i] = ssig1(w[i - 2U]) + w[i - 7U] + ssig0(w[i - 15U]) + w[i - 16U];
    }

    a = state[0];
    b = state[1];
    c = state[2];
    d = state[3];
    e = state[4];
    f = state[5];
    g = state[6];
    h = state[7];

    for (i = 0; i < 64U; i++) {
        t1 = h + bsig1(e) + ch32(e, f, g) + k256[i] + w[i];
        t2 = bsig0(a) + maj32(a, b, c);
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
}
