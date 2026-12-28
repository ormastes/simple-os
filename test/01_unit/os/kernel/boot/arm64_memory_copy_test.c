#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#if defined(__has_feature) && __has_feature(address_sanitizer)
#include <sanitizer/asan_interface.h>
#define POISON_MEM(p, sz)   ASAN_POISON_MEMORY_REGION((p), (sz))
#define UNPOISON_MEM(p, sz) ASAN_UNPOISON_MEMORY_REGION((p), (sz))
#else
#define POISON_MEM(p, sz)   ((void)0)
#define UNPOISON_MEM(p, sz) ((void)0)
#endif

void *os_memcpy(void *dst, const void *src, size_t n);
void *os_memmove(void *dst, const void *src, size_t n);
void *os_memset(void *dst, int c, size_t n);

enum { SIDE = 64, MAX_N = 4096, AREA = SIDE + 128 + MAX_N + SIDE, BIG = 1 << 20 };
static _Alignas(64) unsigned char now[AREA], want[AREA], start[AREA];
static _Alignas(64) unsigned char big[BIG + 64], other[BIG + 64];
static _Alignas(64) unsigned char sbuf[SIDE + 64 + MAX_N + SIDE];
static _Alignas(64) unsigned char dbuf[SIDE + 64 + MAX_N + SIDE];
static long checks;

static int same_buf(const char *what, int n, int to, int from,
                    const unsigned char *buf, const unsigned char *ref,
                    size_t len, const void *got)
{
    checks++;
    if (got == buf + to && memcmp(buf, ref, len) == 0) return 1;
    printf("FAIL %s n=%d to=%d from=%d\n", what, n, to, from);
    return 0;
}

static void init_pattern(unsigned char *p, size_t len, unsigned seed)
{
    for (size_t i = 0; i < len; i++) {
        p[i] = (unsigned char)((i * 37U + seed) & 0xFFU);
    }
}

static unsigned char start_byte(size_t i, unsigned seed)
{
    return (unsigned char)((i * 37U + seed) & 0xFFU);
}

static int test_size(int n)
{
    /* Disjoint memcpy with byte-exact ASan poisoning around both src and dst. */
    for (int dst_off = 0; dst_off < 8; dst_off++) {
        for (int src_off = 0; src_off < 8; src_off++) {
            int s_pos = SIDE + src_off;
            int d_pos = SIDE + dst_off;
            size_t slen = (size_t)s_pos + (size_t)n + SIDE;
            size_t dlen = (size_t)d_pos + (size_t)n + SIDE;

            init_pattern(sbuf, slen, 11U);
            init_pattern(dbuf, dlen, 97U);
            memcpy(want, dbuf, dlen);
            for (int i = 0; i < n; i++) want[d_pos + i] = sbuf[s_pos + i];

            POISON_MEM(sbuf, (size_t)s_pos);
            POISON_MEM(sbuf + s_pos + n, SIDE);
            POISON_MEM(dbuf, (size_t)d_pos);
            POISON_MEM(dbuf + d_pos + n, SIDE);

            void *got = os_memcpy(dbuf + d_pos, sbuf + s_pos, (size_t)n);

            UNPOISON_MEM(sbuf, (size_t)s_pos);
            UNPOISON_MEM(sbuf + s_pos + n, SIDE);
            UNPOISON_MEM(dbuf, (size_t)d_pos);
            UNPOISON_MEM(dbuf + d_pos + n, SIDE);

            if (!same_buf("memcpy", n, d_pos, s_pos, dbuf, want, dlen, got)) return 1;
        }
    }

    /* memmove: dst == src, forward overlap (dst < src), and backward overlap (dst > src),
     * covering every (dst_off 0..7) x (src_off 0..7) pair. */
    for (int src_off = 0; src_off < 8; src_off++) {
        /* dst == src */
        {
            int from = SIDE + 32 + src_off;
            size_t total = (size_t)from + (size_t)n + SIDE;
            init_pattern(now, total, 23U);
            memcpy(want, now, total);
            POISON_MEM(now, (size_t)from);
            POISON_MEM(now + from + n, SIDE);
            void *got = os_memmove(now + from, now + from, (size_t)n);
            UNPOISON_MEM(now, (size_t)from);
            UNPOISON_MEM(now + from + n, SIDE);
            if (!same_buf("memmove-eq", n, from, from, now, want, total, got)) return 1;
        }

        for (int dst_off = 0; dst_off < 8; dst_off++) {
            /* Forward overlap: dst < src with small gap covering exact (dst_off, src_off). */
            int fwd_gap = -((src_off - dst_off + 8) % 8);
            if (fwd_gap == 0) fwd_gap = -8;
            /* Test both minimal gap (-1..-8) and wider overlap (-17..-24 or -9..-16). */
            for (int k = 0; k < 2; k++) {
                int gap = fwd_gap - k * 16;
                int from = SIDE + 40 + src_off;
                int to = from + gap;
                size_t total = (size_t)from + (size_t)n + SIDE;
                init_pattern(now, total, 13U);
                memcpy(want, now, total);
                for (int i = 0; i < n; i++) want[to + i] = start_byte((size_t)(from + i), 13U);
                /* Only poison outside the union [to, from + n). */
                POISON_MEM(now, (size_t)to);
                POISON_MEM(now + from + n, SIDE);
                void *got = os_memmove(now + to, now + from, (size_t)n);
                UNPOISON_MEM(now, (size_t)to);
                UNPOISON_MEM(now + from + n, SIDE);
                if (!same_buf("memmove-fwd", n, to, from, now, want, total, got)) return 1;
            }

            /* Backward overlap: dst > src with small gap covering exact (dst_off, src_off). */
            int bwd_gap = (dst_off - src_off + 8) % 8;
            if (bwd_gap == 0) bwd_gap = 8;
            for (int k = 0; k < 2; k++) {
                int gap = bwd_gap + k * 16;
                int from = SIDE + src_off;
                int to = from + gap;
                size_t total = (size_t)to + (size_t)n + SIDE;
                init_pattern(now, total, 29U);
                memcpy(want, now, total);
                for (int i = 0; i < n; i++) want[to + i] = start_byte((size_t)(from + i), 29U);
                POISON_MEM(now, (size_t)from);
                POISON_MEM(now + to + n, SIDE);
                void *got = os_memmove(now + to, now + from, (size_t)n);
                UNPOISON_MEM(now, (size_t)from);
                UNPOISON_MEM(now + to + n, SIDE);
                if (!same_buf("memmove-bwd", n, to, from, now, want, total, got)) return 1;
            }
        }
    }

    return 0;
}

static int contents(void)
{
    for (int n = 0; n <= 128; n++) {
        if (test_size(n) != 0) return 1;
    }
    if (test_size(4096) != 0) return 1;

    /* Exhaustive gap sweep -40..40 for lengths 0..64 across src_off 0..7. */
    init_pattern(start, AREA, 11U);
    for (int n = 0; n <= 64; n++) {
        for (int a = 0; a < 8; a++) {
            for (int gap = -40; gap <= 40; gap++) {
                int from = SIDE + 40 + a;
                int to = from + gap;
                size_t lo = (size_t)(from < to ? from : to);
                size_t hi = (size_t)(from > to ? from : to) + (size_t)n;
                memcpy(now, start, hi + SIDE);
                memcpy(want, start, hi + SIDE);
                for (int i = 0; i < n; i++) want[to + i] = start[from + i];
                POISON_MEM(now, lo);
                POISON_MEM(now + hi, SIDE);
                void *got = os_memmove(now + to, now + from, (size_t)n);
                UNPOISON_MEM(now, lo);
                UNPOISON_MEM(now + hi, SIDE);
                if (!same_buf("memmove-sweep", n, to, from, now, want, hi + SIDE, got)) return 1;
            }
        }
    }

    printf("%ld checks\n", checks);
    long expected = 130L * (64 + 8 + 64 * 4) + 65L * 8 * 81;
    return checks == expected ? 0 : 1;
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
        { "memcpy, same alignment",  os_memcpy,  other,     big },
        { "memcpy, other alignment", os_memcpy,  other + 1, big + 4 },
        { "memmove down, overlap",   os_memmove, big + 1,   big + 14 },
        { "memmove up, overlap",     os_memmove, big + 14,  big + 1 },
        { "memmove, no overlap",     os_memmove, other,     big },
    };
    int bad = 0;
    for (int i = 0; i < 5; i++) {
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
