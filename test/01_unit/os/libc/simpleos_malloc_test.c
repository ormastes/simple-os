/* The libc allocator on the host: wrong requests and frees, reuse and joining
 * of blocks of all sizes, the memory limit, and constant cost. */
#define malloc simpleos_test_malloc
#define free simpleos_test_free
#define calloc simpleos_test_calloc
#define realloc simpleos_test_realloc

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>

int main(void);
static _Alignas(4096) char arena[64 << 20];
static size_t arena_used, arena_limit = sizeof arena;
int64_t simpleos_syscall(int64_t number, int64_t a, int64_t size, int64_t c, int64_t d, int64_t e)
{
    (void)a; (void)c; (void)d; (void)e;
    if (number != 10 || (size & 4095) != 0 || (size_t)size > arena_limit - arena_used) return -12;
    arena_used += (size_t)size;
    return (int64_t)(uintptr_t)(arena + arena_used - (size_t)size);
}

#include "src/os/libc/simpleos_malloc.c"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "line %d: %s\n", __LINE__, #c); return 1; } } while (0)

/* Walks every region: sizes chain up to the end mark, no two free neighbours,
 * and each free block is listed. Returns the number of blocks, -1 if broken. */
static long walk(size_t *live)
{
    long blocks = 0, unlisted = 0;
    *live = 0;
    for (int i = 0; i < region_count; i++) {
        size_t offset = 0, before = 0, end = regions[i].size - HEADER_SIZE;
        int before_free = 0;
        while (offset < end) {
            block_header *b = (block_header *)(regions[i].base + offset);
            if (!_block_ok(b) || b->prev_size != before) return -1;
            if (!BLOCK_INUSE(b)) { if (before_free) return -1; unlisted++; }
            else *live += BLOCK_SIZE(b);
            before_free = !BLOCK_INUSE(b);
            before = BLOCK_SIZE(b); offset += before; blocks++;
        }
        if (offset != end) return -1;
    }
    for (int c = 0; c < CLASSES; c++) {
        if ((lists[c] != NULL) != ((lists_used[c / 64] >> (c % 64)) & 1)) return -1;
        for (free_node *n = lists[c]; n; n = n->next) { if (!_node_ok(n, c)) return -1; unlisted--; }
    }
    return unlisted == 0 ? blocks : -1;
}

static uint32_t seed = 1;
static uint32_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }

/* Runs one step in a child: did the program end with 134 and this message? */
static void *step_pointer;
static void free_it(void) { simpleos_test_free(step_pointer); }
static void free_twice(void) { simpleos_test_free(step_pointer); simpleos_test_free(step_pointer); }
static void realloc_it(void) { if (simpleos_test_realloc(step_pointer, 128)) _exit(0); }
static void malloc_40(void) { if (simpleos_test_malloc(40)) _exit(0); }
static int stops(void (*step)(void), void *pointer, const char *want)
{
    int ends[2], status = 0; char text[200]; ssize_t got;
    step_pointer = pointer;
    if (pipe(ends) != 0) return 0;
    pid_t child = fork();
    if (child == 0) { dup2(ends[1], 2); alarm(10); step(); _exit(0); }
    close(ends[1]);
    got = read(ends[0], text, sizeof text - 1);
    close(ends[0]);
    text[got > 0 ? got : 0] = 0;
    return waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 134 && strstr(text, want);
}

int main(void)
{
    size_t live;
    CHECK(simpleos_test_malloc(0) == NULL && simpleos_test_malloc((size_t)-1) == NULL);
    CHECK(simpleos_test_malloc((size_t)-1 - 20) == NULL && simpleos_test_malloc((size_t)1 << 62) == NULL);
    CHECK(simpleos_test_calloc((size_t)-1, 2) == NULL && simpleos_test_calloc(((size_t)1 << 60) + 1, 16) == NULL);
    for (size_t k = 1; k < 9000; k++) CHECK(simpleos_test_malloc((size_t)-k) == NULL);  /* no wrap */
    for (size_t k = 0; k < 9000; k++) CHECK(simpleos_test_malloc((size_t)INT64_MAX - k) == NULL);
    {   /* a refused realloc leaves the block; growing next to free space keeps the place */
        unsigned char *p = simpleos_test_malloc(100);
        CHECK(p); p[99] = 7;
        CHECK(simpleos_test_realloc(p, (size_t)-1) == NULL && simpleos_test_realloc(p, (size_t)1 << 40) == NULL);
        CHECK(p[99] == 7 && simpleos_test_realloc(p, 5000) == p && p[99] == 7);
        CHECK(simpleos_test_realloc(p, 50) == p && simpleos_test_realloc(p, 0) == NULL);
        unsigned char *z = simpleos_test_calloc(100, 50);
        CHECK(z == p);                              /* used memory, zeroed */
        for (int k = 0; k < 5000; k++) CHECK(z[k] == 0);
        simpleos_test_free(z);
        CHECK(walk(&live) > 0 && live == 0);
    }

    /* wrong frees end the program and say why */
    unsigned char *a = simpleos_test_malloc(24), *b = simpleos_test_malloc(24), *c = simpleos_test_malloc(24);
    CHECK(a && b && c && ((uintptr_t)a & 15) == 0 && ((uintptr_t)b & 15) == 0);
    memset(b, 0, 24);
    CHECK(stops(free_it, b + 1, "malloc: not a block 0x"));
    CHECK(stops(free_it, b + 16, "not a block"));
    CHECK(stops(free_it, &live, "not a block") && stops(free_it, (void *)8, "not a block 0x0000000000000008\n"));
    CHECK(stops(realloc_it, b + 1, "not a block"));
    CHECK(stops(free_twice, b, "double free"));
    CHECK(!stops(free_it, b, ""));                  /* the right call does not */
    simpleos_test_free(a);
    CHECK(stops(free_twice, b, "not a block"));     /* joined with the one before it */
    CHECK((a = simpleos_test_malloc(24)) != NULL);
    block_header *hb = BLOCK(b);
    hb->prev_size += 16;
    CHECK(stops(free_it, b, "not a block"));        /* damaged header */
    hb->prev_size -= 16;
    simpleos_test_free(NULL);
    CHECK(walk(&live) > 0);

    /* 200,000 random calls over all sizes; contents survive, all of it joins */
    enum { SLOTS = 2000 };
    static unsigned char *p[SLOTS]; static size_t n[SLOTS];
    for (int i = 0; i < 200000; i++) {
        int s = (int)(rnd() % SLOTS);
        size_t size = 1 + rnd() % (rnd() % 64 == 0 ? 200000 : rnd() % 8 == 0 ? 5000 : 200);
        if (p[s]) for (size_t k = 0; k < n[s]; k += n[s] / 4 + 1) CHECK(p[s][k] == (unsigned char)(s + k));
        if (p[s] && rnd() % 3 == 0) {
            unsigned char *q = simpleos_test_realloc(p[s], size);
            CHECK(q);
            for (size_t k = 0; k < n[s] && k < size; k += n[s] / 4 + 1) CHECK(q[k] == (unsigned char)(s + k));
            p[s] = q;
        } else if (p[s]) { simpleos_test_free(p[s]); p[s] = NULL; continue; }
        else { p[s] = simpleos_test_malloc(size); CHECK(p[s]); }
        n[s] = size;
        for (size_t k = 0; k < size; k++) p[s][k] = (unsigned char)(s + k);
        if (i % 1000 == 0) CHECK(walk(&live) > 0);
    }
    for (int s = 0; s < SLOTS; s++) { simpleos_test_free(p[s]); p[s] = NULL; }
    simpleos_test_free(a); simpleos_test_free(b); simpleos_test_free(c);
    CHECK(walk(&live) > 0 && live == 0);

    /* the same work again takes nothing new, also at the edge of a size class */
    for (size_t size = 1; size < 300000; size += size / 7 + 1) {
        simpleos_test_free(simpleos_test_malloc(size));
        size_t used = arena_used;
        for (int i = 0; i < 50; i++) {
            void *x = simpleos_test_malloc(size), *y = simpleos_test_malloc(size);
            CHECK(x && y);
            if (i == 0) used = arena_used;
            simpleos_test_free(x); simpleos_test_free(y);
        }
        CHECK(arena_used == used);
    }

    /* constant cost: 100,000 live blocks between 100,000 free ones */
    static void *m[200000];
    for (int i = 0; i < 200000; i++) CHECK((m[i] = simpleos_test_malloc(24 + (size_t)(i % 7) * 16)));
    for (int i = 0; i < 200000; i += 2) simpleos_test_free(m[i]);
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (int i = 0; i < 100000; i++) { void *x = simpleos_test_malloc(1 + rnd() % 300); CHECK(x); simpleos_test_free(x); }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double ns = ((double)(t1.tv_sec - t0.tv_sec) * 1e9 + (double)(t1.tv_nsec - t0.tv_nsec)) / 100000;
    printf("malloc+free with 100,000 live blocks: %.0f ns\n", ns);
    CHECK(ns < 20000);
    for (int i = 1; i < 200000; i += 2) simpleos_test_free(m[i]);

    /* the limit: NULL, nothing lost, and after a free it goes on */
    void *held[4096]; int count = 0;
    while (count < 4096 && (held[count] = simpleos_test_malloc(100000)) != NULL) count++;
    CHECK(count > 100 && count < 4096);
    CHECK(simpleos_test_malloc(100000) == NULL && walk(&live) > 0);
    simpleos_test_free(held[--count]);
    CHECK((held[count++] = simpleos_test_malloc(100000)) != NULL);
    while (count > 0) simpleos_test_free(held[--count]);
    CHECK(walk(&live) > 0 && live == 0);

    /* a failed growth leaves the heap as it was: no memory, or no room in the
     * region table (then nothing is mapped either) */
    {
        unsigned char *p = simpleos_test_malloc(3000), *q = simpleos_test_malloc(24);
        CHECK(p && q);
        for (int k = 0; k < 3000; k++) p[k] = (unsigned char)k;
        size_t live_before, live_after, used = arena_used;
        long blocks_before = walk(&live_before);
        CHECK(simpleos_test_malloc(sizeof arena) == NULL && simpleos_test_realloc(p, sizeof arena) == NULL);
        CHECK(simpleos_malloc_aligned(4096, sizeof arena) == NULL);
        int count_before = region_count;
        region_count = MAX_REGIONS;
        arena_limit = sizeof arena * 2;     /* would succeed */
        CHECK(simpleos_test_malloc(sizeof arena) == NULL);
        void *small = simpleos_test_malloc(16);
        CHECK(small != NULL);               /* free blocks still serve */
        simpleos_test_free(small);
        arena_limit = sizeof arena;
        region_count = count_before;
        CHECK(arena_used == used && walk(&live_after) == blocks_before && live_after == live_before);
        for (int k = 0; k < 3000; k++) CHECK(p[k] == (unsigned char)k);
        simpleos_test_free(p); simpleos_test_free(q);
    }

    /* every alignment and size: aligned, inside its block, all of it joins again */
    for (size_t align = 16; align <= 65536; align *= 2)
        for (size_t size = 1; size < 20000; size += size / 3 + 1) {
            unsigned char *p = simpleos_malloc_aligned(align, size), *q = simpleos_malloc_aligned(align, 1);
            CHECK(p && q && ((uintptr_t)p & (align - 1)) == 0 && ((uintptr_t)q & (align - 1)) == 0);
            memset(p, 1, size); q[0] = 2;
            CHECK(walk(&live) > 0 && BLOCK_SIZE(BLOCK(p)) >= size + HEADER_SIZE);
            CHECK((p = simpleos_test_realloc(p, size + 100)) != NULL && p[size - 1] == 1 && q[0] == 2);
            simpleos_test_free(p); simpleos_test_free(q);
            CHECK(walk(&live) > 0 && live == 0);
        }
    CHECK(simpleos_malloc_aligned((size_t)1 << 63, 1) == NULL && simpleos_malloc_aligned(4096, (size_t)-1) == NULL);
    CHECK(simpleos_malloc_aligned(4096, (size_t)-5000) == NULL && simpleos_malloc_aligned(4096, 0) == NULL);
    CHECK(simpleos_malloc_aligned(0, 16) == NULL && simpleos_malloc_aligned(24, 16) == NULL && simpleos_malloc_aligned(3, 16) == NULL);

    /* a free list that points at itself ends the program, it does not spin */
    for (int k = 0; k < CLASSES; k++)
        if (lists[k]) { lists[k]->next = lists[k]; lists[k]->prev = lists[k]; }
    CHECK(stops(malloc_40, NULL, "damaged free list"));
    return 0;
}
