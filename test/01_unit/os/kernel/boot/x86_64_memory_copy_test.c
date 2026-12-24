#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

void *os_memcpy(void *dst, const void *src, size_t n);
void *os_memmove(void *dst, const void *src, size_t n);
void *os_memset(void *dst, int c, size_t n);

enum { SIDE = 64, AREA = 320, BIG = 1 << 20 };
static unsigned char now[AREA], want[AREA], start[AREA];
static unsigned char big[BIG + 64], other[BIG + 64];
static long checks;

static int same(const char *what, int n, int to, int from, void *got)
{
    checks++;
    if (got == now + to && memcmp(now, want, AREA) == 0) return 1;
    printf("FAIL %s n=%d to=%d from=%d\n", what, n, to, from);
    return 0;
}

static int contents(void)
{
    for (int i = 0; i < AREA; i++) start[i] = (unsigned char)(i * 37 + 11);
    for (int n = 0; n <= 100; n++)
        for (int a = 0; a < 8; a++) {
            for (int gap = -40; gap <= 40; gap++) {
                int from = SIDE + a, to = from + gap;
                memcpy(now, start, AREA); memcpy(want, start, AREA);
                for (int i = 0; i < n; i++) want[to + i] = start[from + i];
                if (!same("memmove", n, to, from, os_memmove(now + to, now + from, (size_t)n))) return 1;
            }
            for (int b = 0; b < 8; b++) {
                int from = SIDE + a, to = SIDE + 128 + b;
                memcpy(now, start, AREA); memcpy(want, start, AREA);
                for (int i = 0; i < n; i++) want[to + i] = start[from + i];
                if (!same("memcpy", n, to, from, os_memcpy(now + to, now + from, (size_t)n))) return 1;
            }
            memcpy(now, start, AREA); memcpy(want, start, AREA);
            for (int i = 0; i < n; i++) want[SIDE + a + i] = 0xA5;
            if (!same("memset", n, SIDE + a, 0, os_memset(now + SIDE + a, 0x1A5, (size_t)n))) return 1;
        }
    printf("%ld checks\n", checks);
    return checks == 101L * 8 * (81 + 8 + 1) ? 0 : 1;
}

static void *byte_loop(void *dst, const void *src, size_t n)
{
    unsigned char *d = dst;
    const unsigned char *s = src;
    for (size_t i = 0; i < n; i++) d[i] = s[i];
    return dst;
}

static double best(void *(*copy)(void *, const void *, size_t), void *dst, const void *src)
{
    double least = 1e9;
    for (int i = 0; i < 9; i++) {
        struct timespec a, b;
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &a);
        copy(dst, src, BIG);
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &b);
        double t = (double)(b.tv_sec - a.tv_sec) * 1e3 + (double)(b.tv_nsec - a.tv_nsec) / 1e6;
        if (t < least) least = t;
    }
    return least;
}

static int speed(void)
{
    double bytes = best(byte_loop, other, big);
    struct { const char *name; void *(*copy)(void *, const void *, size_t); void *dst; const void *src; } way[] = {
        { "memcpy, other alignment", os_memcpy, other + 1, big + 4 },
        { "memmove down, overlap", os_memmove, big + 1, big + 14 },
        { "memmove up, overlap", os_memmove, big + 14, big + 1 },
        { "memmove, no overlap", os_memmove, other, big },
    };
    int bad = 0;
    for (int i = 0; i < 4; i++) {
        double t = best(way[i].copy, way[i].dst, way[i].src);
        int ok = t * 3 <= bytes;
        printf("%s: %.2f ms per MiB, byte loop %.2f%s\n", way[i].name, t, bytes, ok ? "" : " TOO SLOW");
        bad |= !ok;
    }
    return bad;
}

int main(int argc, char **argv)
{
    return argc > 1 && strcmp(argv[1], "speed") == 0 ? speed() : contents();
}
