/* Linked into a real x86_64 kernel by boot.shs. The wide set of checks is in
 * check.c; these show the same allocator, and its stop, on the booted machine. */
#include <stdint.h>
extern int64_t rt_alloc(int64_t bytes), rt_byte_array_new_len(int64_t len), rt_array_len(int64_t array);
extern void *realloc(void *p, unsigned long bytes);
extern void serial_puts(const char *);
#define BIG (17LL << 20)

static void check(const char *name, int ok)
{
    serial_puts("[oom] "); serial_puts(name); serial_puts(ok ? " ok\r\n" : " BAD\r\n");
}

/* Write the end of the block, fill the next one, and read the end again. */
static int whole(volatile uint8_t *p, int64_t bytes)
{
    p[bytes - 1] = 0x5c;
    volatile uint8_t *q = (volatile uint8_t *)rt_alloc(4096);
    for (int i = 0; i < 4096; i++) q[i] = 0xff;
    return p[bytes - 1] == 0x5c && (q + 4096 <= p || q >= p + bytes);
}

int64_t oom_stop_checks(void)
{
    uint8_t *p = (uint8_t *)rt_alloc(BIG);
    check("alloc", whole(p, BIG));
    p[0] = 0x5a;
    p = realloc(p, BIG + (4 << 20));
    check("realloc", p[0] == 0x5a && p[BIG - 1] == 0x5c && whole(p, BIG + (4 << 20)));
    check("bytes", rt_array_len(rt_byte_array_new_len(66LL << 20)) == 66LL << 20);
    return 0;
}

int64_t oom_stop_last(void)
{
    serial_puts("[oom] end\r\n");
    return rt_alloc(1LL << 30);
}
