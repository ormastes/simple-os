/* The three counters of the kernel heap against a walk over all its blocks,
 * after each of many random allocations, frees and size changes. */
#include <stdio.h>
#include <string.h>
#include "simpleos_reclaim_heap.h"

static _Alignas(16) unsigned char storage[1 << 20];
static SimpleosReclaimHeap heap = {storage, sizeof storage, 0, NULL, {NULL}};
static void *held[64];
static unsigned seed = 1;

static unsigned dice(unsigned n)
{
    seed = seed * 1103515245u + 12345u;
    return (seed >> 8) % n;
}

static int right_heap(const SimpleosReclaimHeap *h)
{
    size_t live = 0, object = 0, objects = 0;
    for (size_t at = 0; at < h->used;) {
        SimpleosHeapBlock *block = (SimpleosHeapBlock *)(h->storage + at);
        size_t span = simpleos_reclaim_span(block);
        if (block->span_flags & SIMPLEOS_HEAP_LIVE) {
            live += span;
            if (block->span_flags & SIMPLEOS_HEAP_OBJECT) { object += span; ++objects; }
        }
        at += span;
    }
    return live == h->live_bytes && object == h->object_bytes && objects == h->objects;
}

static int right(void) { return right_heap(&heap); }

#ifdef SIMPLEOS_HEAP_POISON_FREE
static int test_poison_overwrite(void)
{
    static _Alignas(16) unsigned char pbuf[8192];
    SimpleosReclaimHeap ph = {pbuf, sizeof pbuf, 0, NULL, {NULL}};
    unsigned char *a = simpleos_reclaim_alloc(&ph, 128);
    unsigned char *b = simpleos_reclaim_alloc(&ph, 256);
    unsigned char *c = simpleos_reclaim_alloc(&ph, 128);
    unsigned char *d = simpleos_reclaim_alloc(&ph, 64);
    if (!a || !b || !c || !d) return 1;
    memset(a, 0x11, 128);
    memset(b, 0x22, 256);
    memset(c, 0x33, 128);
    memset(d, 0x44, 64);
    if (!simpleos_reclaim_block(&ph, b) || simpleos_reclaim_block(&ph, b + 8) ||
        simpleos_reclaim_block(&ph, NULL) || simpleos_reclaim_block(&ph, pbuf))
        return 2;
    /* Free middle block b; verify payload is poisoned and live neighbours survive. */
    simpleos_reclaim_free(&ph, b);
    if (simpleos_reclaim_block(&ph, b)) return 3;
    for (size_t i = 0; i < 256; ++i)
        if (b[i] != (unsigned char)(SIMPLEOS_HEAP_POISON_FREE)) return 4;
    for (size_t i = 0; i < 128; ++i)
        if (a[i] != 0x11 || c[i] != 0x33) return 5;
    for (size_t i = 0; i < 64; ++i)
        if (d[i] != 0x44) return 6;
    /* Free neighbour c so b+c coalesce; absorbed header of c must also be poisoned. */
    size_t combined_span = simpleos_reclaim_span((SimpleosHeapBlock *)b - 1) +
                           simpleos_reclaim_span((SimpleosHeapBlock *)c - 1);
    simpleos_reclaim_free(&ph, c);
    for (size_t i = 0; i < combined_span - sizeof(SimpleosHeapBlock); ++i)
        if (b[i] != (unsigned char)(SIMPLEOS_HEAP_POISON_FREE)) return 7;
    /* Reallocate inside the coalesced poisoned region and write new data. */
    unsigned char *r = simpleos_reclaim_alloc(&ph, 256);
    if (r != b) return 8;
    for (size_t i = 0; i < 256; ++i)
        if (r[i] != (unsigned char)(SIMPLEOS_HEAP_POISON_FREE)) return 9;
    memset(r, 0x77, 256);
    for (size_t i = 0; i < 128; ++i)
        if (a[i] != 0x11) return 10;
    for (size_t i = 0; i < 64; ++i)
        if (d[i] != 0x44) return 11;
    /* Shrink r via realloc and verify freed tail is poisoned while prefix survives. */
    unsigned char *rs = simpleos_reclaim_realloc(&ph, r, 64);
    if (rs != r) return 12;
    for (size_t i = 0; i < 64; ++i)
        if (rs[i] != 0x77) return 13;
    for (size_t i = 64 + sizeof(SimpleosHeapBlock); i < 256; ++i)
        if (rs[i] != (unsigned char)(SIMPLEOS_HEAP_POISON_FREE)) return 14;
    if (!right_heap(&ph)) return 15;
    simpleos_reclaim_free(&ph, a);
    simpleos_reclaim_free(&ph, rs);
    simpleos_reclaim_free(&ph, d);
    if (ph.used || ph.live_bytes || ph.object_bytes || ph.objects) return 16;
    return 0;
}
#endif

#ifdef SIMPLEOS_HEAP_FRAME_MIN
static int test_frame_bin_isolation(void)
{
    static _Alignas(16) unsigned char fbuf[16u * 1024u * 1024u];
    SimpleosReclaimHeap fh = {fbuf, sizeof fbuf, 0, NULL, {NULL}};
    const size_t fb_sz = 6606028u; /* ~6.3 MiB framebuffer */
    unsigned char *fb1 = simpleos_reclaim_alloc(&fh, fb_sz);
    unsigned char *pin = simpleos_reclaim_alloc(&fh, 128);
    if (!fb1 || !pin) return 1;
    memset(fb1, 0x5A, 4096);
    memset(pin, 0x3C, 128);
    simpleos_reclaim_free(&fh, fb1);
    /* Medium 512 KiB..2 MiB scratch allocs must not split the freed 6.3 MiB fb. */
    unsigned char *s1 = simpleos_reclaim_alloc(&fh, 512u * 1024u);
    unsigned char *s2 = simpleos_reclaim_alloc(&fh, 1024u * 1024u);
    unsigned char *s3 = simpleos_reclaim_alloc(&fh, 2u * 1024u * 1024u);
    if (!s1 || !s2 || !s3) return 2;
    if (s1 == fb1 || s2 == fb1 || s3 == fb1) return 3;
    if (s1 > fb1 && s1 < fb1 + fb_sz) return 4;
    if (s2 > fb1 && s2 < fb1 + fb_sz) return 5;
    if (s3 > fb1 && s3 < fb1 + fb_sz) return 6;
    unsigned char *fb2 = simpleos_reclaim_alloc(&fh, fb_sz);
    if (fb2 != fb1) return 7;
    for (size_t i = 0; i < 128; ++i)
        if (pin[i] != 0x3C) return 8;
    if (!right_heap(&fh)) return 9;
    /* Fallback: fill remaining top space with < 4 MiB chunks so top cannot fit
     * a 1 MiB block, then verify allocating 1 MiB splits the freed >= 4 MiB fb. */
    simpleos_reclaim_free(&fh, fb2);
    unsigned char *fillers[16] = {NULL};
    size_t nfill = 0;
    while (fh.capacity - fh.used >= 1024u * 1024u && nfill < 16) {
        size_t chunk = fh.capacity - fh.used;
        if (chunk > 2u * 1024u * 1024u) chunk = 2u * 1024u * 1024u;
        else chunk = chunk > 256 ? chunk - 256 : chunk;
        fillers[nfill] = simpleos_reclaim_alloc(&fh, chunk);
        if (!fillers[nfill]) return 10;
        ++nfill;
    }
    unsigned char *spill = simpleos_reclaim_alloc(&fh, 1024u * 1024u);
    if (!spill || spill != fb1) return 11;
    if (!right_heap(&fh)) return 12;
    simpleos_reclaim_free(&fh, spill);
    for (size_t i = 0; i < nfill; ++i) simpleos_reclaim_free(&fh, fillers[i]);
    simpleos_reclaim_free(&fh, s3);
    simpleos_reclaim_free(&fh, s2);
    simpleos_reclaim_free(&fh, s1);
    simpleos_reclaim_free(&fh, pin);
    if (fh.used || fh.live_bytes || fh.object_bytes || fh.objects) return 13;
    return 0;
}
#endif

int main(void)
{
    unsigned marked = 0;
    for (int i = 0; i < 200000; ++i) {
        void **one = &held[dice(64)];
        switch (dice(3)) {
        case 0:
            if (*one) break;
            *one = simpleos_reclaim_alloc(&heap, dice(3000));
            if (*one && dice(2)) { simpleos_reclaim_mark_object(&heap, *one); ++marked; }
            break;
        case 1:
            simpleos_reclaim_free(&heap, *one);
            *one = NULL;
            break;
        default: {
            void *moved = simpleos_reclaim_realloc(&heap, *one, 1 + dice(3000));
            if (moved) *one = moved;
        }
        }
        if (!right()) { printf("FAIL: step %d\n", i); return 1; }
    }
    for (int i = 0; i < 64; ++i) simpleos_reclaim_free(&heap, held[i]);
    if (heap.live_bytes || heap.object_bytes || heap.objects || marked < 1000) {
        printf("FAIL: at the end %zu %zu %zu, marked %u\n", heap.live_bytes, heap.object_bytes, heap.objects, marked);
        return 1;
    }
#ifdef SIMPLEOS_HEAP_POISON_FREE
    {
        int rc = test_poison_overwrite();
        if (rc != 0) { printf("FAIL: poison overwrite %d\n", rc); return 1; }
    }
#endif
#ifdef SIMPLEOS_HEAP_FRAME_MIN
    {
        int rc = test_frame_bin_isolation();
        if (rc != 0) { printf("FAIL: frame bin isolation %d\n", rc); return 1; }
    }
#endif
    printf("PASS: 200000 steps, %u objects\n", marked);
    return 0;
}
