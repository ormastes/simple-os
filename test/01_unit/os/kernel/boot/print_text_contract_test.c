/* Compiled code calls rt_print_str and its siblings with (address, length).
 * RUNTIME is the source under test. With CHECK_TYPES only the signatures are
 * checked; otherwise the functions run and their output is compared. */
#include <stdint.h>
#ifdef CHECK_OUTPUT_SERIAL
static char out[256];
static unsigned used;
static void serial_putchar(char c) { if (used < sizeof(out)) out[used++] = c; }
#endif
#ifdef CHECK_OUTPUT_FD
/* The test's own unistd.h sends the runtime's writes here on every host. */
#include <stddef.h>
static char out[3][64];
static unsigned used[3];
static long test_write(int fd, const void *data, size_t len)
{
    for (size_t i = 0; i < len && used[fd] < sizeof(out[fd]); i++) out[fd][used[fd]++] = ((const char *)data)[i];
    return (long)len;
}
static int wrote(int fd, const char *expected)
{
    unsigned n = 0;
    for (; expected[n]; n++) if (n >= used[fd] || out[fd][n] != expected[n]) return 0;
    return n == used[fd];
}
#endif
#include RUNTIME

#define SAME_TYPE(function) \
    _Static_assert(__builtin_types_compatible_p(__typeof__(&function), void (*)(const char *, int64_t)), \
                   #function " does not take (address, length)")
SAME_TYPE(rt_print_str);
SAME_TYPE(rt_println_str);
SAME_TYPE(rt_eprint_str);
SAME_TYPE(rt_eprintln_str);

#ifndef CHECK_TYPES
/* The odd address has the heap tag in its low bits, and nothing after the
 * length may be printed. */
static _Alignas(16) const char text[] = "?abcdefgh";

int main(void)
{
    rt_print_str(text + 1, 3);
    rt_print_str(text + 1, 0);
    rt_print_str(0, 4);
    rt_print_str(text + 1, -1);
    rt_println_str(text + 2, 2);
    rt_eprint_str(text + 7, 1);
    rt_eprintln_str(text + 4, 4);
#ifdef CHECK_OUTPUT_SERIAL
    static const char expected[] = "abcbc\r\ngdefg\r\n";
    if (used != sizeof(expected) - 1) return 1;
    for (unsigned i = 0; i < used; i++) if (out[i] != expected[i]) return 2;
#endif
#ifdef CHECK_OUTPUT_FD
    if (!wrote(1, "abcbc\n")) return 3;
    if (!wrote(2, "gdefg\n")) return 4;
#endif
    return 0;
}
#endif
