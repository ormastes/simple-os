/* Appended to the kernel's own HKDF code by rt_tls13_hkdf_extract_silent_test.shs. */

static void expect_extract(const uint8_t *salt, uint32_t salt_len,
                           const uint8_t *ikm, uint32_t ikm_len, const uint8_t prk[32])
{
    const uint8_t zeros[32] = {0};
    RuntimeValue out = _rt_bytes_new(zeros, 32);
    assert(rt_tls13_hkdf_extract_into(_rt_bytes_new(salt, salt_len), _rt_bytes_new(ikm, ikm_len), out) == 1);
    RuntimeArray *arr = (RuntimeArray *)DECODE_PTR(out);
    for (uint32_t i = 0; i < 32U; i++) assert(_rt_bytes_get(arr, i) == prk[i]);
}

int main(void)
{
    /* RFC 5869, test cases 1 and 3 (no salt) */
    uint8_t ikm[22], salt[13];
    for (uint32_t i = 0; i < 22U; i++) ikm[i] = 0x0b;
    for (uint32_t i = 0; i < 13U; i++) salt[i] = (uint8_t)i;
    const uint8_t prk1[32] = {
        0x07, 0x77, 0x09, 0x36, 0x2c, 0x2e, 0x32, 0xdf, 0x0d, 0xdc, 0x3f, 0x0d, 0xc4, 0x7b, 0xba, 0x63,
        0x90, 0xb6, 0xc7, 0x3b, 0xb5, 0x0f, 0x9c, 0x31, 0x22, 0xec, 0x84, 0x4a, 0xd7, 0xc2, 0xb3, 0xe5
    };
    const uint8_t prk3[32] = {
        0x19, 0xef, 0x24, 0xa3, 0x2c, 0x71, 0x7b, 0x16, 0x7f, 0x33, 0xa9, 0x1d, 0x6f, 0x64, 0x8b, 0xdf,
        0x96, 0x59, 0x67, 0x76, 0xaf, 0xdb, 0x63, 0x77, 0xac, 0x43, 0x4c, 0x1c, 0x29, 0x3c, 0xcb, 0x04
    };
    expect_extract(salt, 13, ikm, 22, prk1);
    expect_extract(salt, 0, ikm, 22, prk3);
    if (serial_writes != 0) {
        printf("FAIL: key derivation wrote %d times to the serial log\n", serial_writes);
        return 1;
    }
    puts("PASS: two keys derived, nothing written to the serial log");
    return 0;
}
