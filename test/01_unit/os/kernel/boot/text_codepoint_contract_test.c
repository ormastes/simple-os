/* Runs arch/common/boot/text_codepoint_runtime.h on the host. */
#include <stdint.h>
#include <string.h>
typedef int64_t RuntimeValue;
#define NIL_VALUE ((RuntimeValue)3)
static char bytes[8];
static int64_t count;
static RuntimeValue rt_string_new(RuntimeValue data, RuntimeValue len)
{
    count = len;
    memcpy(bytes, (const void *)(uintptr_t)data, (size_t)len);
    return 1;
}
#include HEADER

static int gives(int64_t code, const char *expected)
{
    count = -1;
    if (text_dot_from_char_code(code) != 1) return 0;
    return count == (int64_t)strlen(expected) && memcmp(bytes, expected, (size_t)count) == 0;
}

int main(void)
{
    if (!gives('0', "0") || !gives(0x7f, "\x7f")) return 1;
    if (!gives(0x80, "\xc2\x80") || !gives(0xe9, "\xc3\xa9") || !gives(0x7ff, "\xdf\xbf")) return 2;
    if (!gives(0x800, "\xe0\xa0\x80") || !gives(0xac00, "\xea\xb0\x80") || !gives(0xffff, "\xef\xbf\xbf")) return 3;
    if (!gives(0x10000, "\xf0\x90\x80\x80") || !gives(0x10ffff, "\xf4\x8f\xbf\xbf")) return 4;
    static const int64_t invalid[] = {-1, 0xd800, 0xdfff, 0x110000};
    for (int i = 0; i < 4; i++) if (text_dot_from_char_code(invalid[i]) != NIL_VALUE) return 5;
    return 0;
}
