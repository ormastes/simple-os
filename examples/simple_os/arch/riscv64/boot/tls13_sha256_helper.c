/* Freestanding RV64 SHA-256 helper for TLS/SSH transcript hashing. */

typedef long long spl_i64;
typedef unsigned long long spl_u64;
typedef unsigned int spl_u32;
typedef unsigned char spl_u8;

extern spl_i64 rt_byte_array_new_len(spl_i64 len_value);
extern spl_i64 rt_array_len(spl_i64 array_value);
extern spl_i64 rt_array_get(spl_i64 collection, spl_i64 index_value);
extern spl_i64 rt_array_data_ptr(spl_i64 collection);

#include "rv64_crypto_array_abi.h"

#include "../../../../../../src/os/kernel/arch/riscv64/boot/rv64_sha256_compress.h"

spl_i64 rt_tls13_sha256(spl_i64 data_value) {
    spl_i64 len_i64 = rt_array_len(data_value);
    spl_u64 len = len_i64 < 0 ? 0ULL : (spl_u64)len_i64;
    spl_u64 total = ((len + 9ULL + 63ULL) / 64ULL) * 64ULL;
    spl_u8 block[64];
    spl_u32 state[8] = {
        0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
        0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U
    };
    spl_u64 offset = 0ULL;

    while (offset < total) {
        spl_u64 i;
        for (i = 0ULL; i < 64ULL; i++) {
            spl_u64 pos = offset + i;
            if (pos < len) {
                block[i] = (spl_u8)((spl_u64)rt_index_arg(rt_crypto_array_get(data_value, (spl_i64)pos)) & 0xffULL);
            } else if (pos == len) {
                block[i] = 0x80U;
            } else {
                block[i] = 0U;
            }
        }
        if (offset + 64ULL == total) {
            spl_u64 bit_len = len * 8ULL;
            block[56] = (spl_u8)((bit_len >> 56) & 0xffULL);
            block[57] = (spl_u8)((bit_len >> 48) & 0xffULL);
            block[58] = (spl_u8)((bit_len >> 40) & 0xffULL);
            block[59] = (spl_u8)((bit_len >> 32) & 0xffULL);
            block[60] = (spl_u8)((bit_len >> 24) & 0xffULL);
            block[61] = (spl_u8)((bit_len >> 16) & 0xffULL);
            block[62] = (spl_u8)((bit_len >> 8) & 0xffULL);
            block[63] = (spl_u8)(bit_len & 0xffULL);
        }
        sha256_compress(state, block);
        offset += 64ULL;
    }

    {
        spl_i64 out = rt_crypto_byte_array_new_len(32);
        spl_i64 *data = (spl_i64 *)(spl_u64)rt_array_data_ptr(out);
        if (!data) {
            return rt_empty_bytes();
        }
        for (spl_u32 i = 0U; i < 8U; i++) {
            spl_u32 word = state[i];
            data[i * 4U + 0U] = rt_int((spl_i64)((word >> 24) & 0xffU));
            data[i * 4U + 1U] = rt_int((spl_i64)((word >> 16) & 0xffU));
            data[i * 4U + 2U] = rt_int((spl_i64)((word >> 8) & 0xffU));
            data[i * 4U + 3U] = rt_int((spl_i64)(word & 0xffU));
        }
        return out;
    }
}
