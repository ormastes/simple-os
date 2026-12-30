/* serial_println in the build without SIMPLE_LLVM_CSTR_ABI, which is how the self-hosted
 * linker compiles the runtime: C strings and tagged texts both print, other words do not. */
#include <stdint.h>
extern int64_t serial_println(int64_t), rt_string_new(int64_t, int64_t), rt_array_new(int64_t);
extern const char *rt_interp_cstr(int64_t);
#define RAW(s) ((int64_t)(uintptr_t)(s))

int64_t spl_start(void)
{
    /* Address 1 modulo 8: the low bits of a C string that look like a heap tag. */
    static const char odd[] __attribute__((aligned(16))) = "xodd literal";
    /* The same, and the bytes before and after look like the header of a text of 3 bytes. */
    static const char header[24] __attribute__((aligned(16))) = {1, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 'B', 'A', 'D'};
    int64_t heap = rt_string_new(RAW("heap text"), 9);
    serial_println(RAW("SERIAL_TEXT_BEGIN"));
    serial_println(RAW("literal"));
    serial_println(RAW(odd + 1));
    serial_println(RAW(rt_interp_cstr(heap)));
    serial_println(RAW(rt_interp_cstr(RAW("wrapped literal"))));
    serial_println(RAW(rt_interp_cstr(RAW(odd + 1))));
    serial_println(heap);
    serial_println(rt_string_new(RAW("Z"), 1));
    serial_println(RAW(rt_interp_cstr(rt_string_new(RAW("Y"), 1))));
    /* One empty line each. */
    serial_println(RAW(header + 1));
    serial_println(0);
    serial_println(3);
    serial_println(42 << 3);
    serial_println(0x10000001);
    serial_println(-7);
    serial_println(rt_array_new(0));
    serial_println(RAW(rt_interp_cstr(3)));
    serial_println(RAW(rt_interp_cstr(0x10000001)));
    serial_println(RAW("SERIAL_TEXT_END"));
    return 0;
}
