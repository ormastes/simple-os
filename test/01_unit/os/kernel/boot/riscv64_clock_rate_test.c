#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint64_t test_ticks;
int64_t rt_time_now_unix_micros(void);
int64_t rt_time_now_monotonic_ms(void);
/* A runtime without it cannot learn the rate. */
void __attribute__((weak)) rv64_clock_start(unsigned long dtb) { (void)dtb; }

static int bad, checks;

static void want(const char *what, int64_t got, int64_t right)
{
    checks++;
    if (got == right) return;
    bad++;
    printf("FAIL %s: %lld, not %lld\n", what, (long long)got, (long long)right);
}

static uint8_t *load(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(2); }
    uint8_t *data = malloc(1 << 20);
    *size = fread(data, 1, 1 << 20, f);
    fclose(f);
    return realloc(data, *size);
}

static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }

static int64_t at(const uint8_t *tree, uint64_t ticks)
{
    rv64_clock_start((unsigned long)tree);
    test_ticks = ticks;
    return rt_time_now_unix_micros();
}

int main(int argc, char **argv)
{
    size_t size, n;
    if (argc != 4) return 2;
    uint8_t *qemu = load(argv[1], &size), *soc = load(argv[2], &n), *vf2 = load(argv[3], &n);

    want("QEMU, 3 s at 10 MHz", at(qemu, 30000000), 3000000);
    want("in milliseconds", rt_time_now_monotonic_ms(), 3000);
    want("soc_virt, 3 s at 25 MHz", at(soc, 75000000), 3000000);
    want("a year, no wrap", at(qemu, 10000000ULL * 31536000ULL + 5), 31536000000000LL);
    want("the first tick is not 'no clock'", at(qemu, 0), 1);
    want("no device tree", at(0, 30000000), 0);
    want("a tree without a rate", at(vf2, 30000000), 0);

    /* The only 10,000,000 of the tree is the rate: make it 4 MHz. */
    uint8_t *four = malloc(size);
    memcpy(four, qemu, size);
    int places = 0;
    for (size_t i = 0; i + 4 <= size; i += 4)
        if (memcmp(four + i, "\x00\x98\x96\x80", 4) == 0) { put32(four + i, 4000000); places++; }
    want("places of the rate", places, 1);
    want("3 s at 4 MHz", at(four, 12000000), 3000000);

    /* A cut tree, its size told truly, in memory of exactly that size. */
    int64_t none = 0, right = 0;
    for (size_t cut = 40; cut < size; cut += 4) {
        uint8_t *part = malloc(cut);
        memcpy(part, qemu, cut);
        put32(part + 4, (uint32_t)cut);
        int64_t got = at(part, 30000000);
        if (got == 0) none++; else if (got == 3000000) right++;
        free(part);
    }
    want("cut trees give no clock or the right one", none + right, (int64_t)((size - 40 + 3) / 4));
    /* A changed byte may change the answer, never the memory that is read. */
    for (size_t i = 0; i < size; i++) {
        uint8_t *part = malloc(size);
        memcpy(part, qemu, size);
        part[i] = 0xff;
        if (i >= 8 || i < 4) (void)at(part, 1);
        free(part);
    }
    free(qemu); free(soc); free(vf2); free(four);
    printf("%s riscv64 clock rate: %d checks, %d wrong\n", bad ? "FAIL" : "PASS", checks, bad);
    return bad != 0;
}
