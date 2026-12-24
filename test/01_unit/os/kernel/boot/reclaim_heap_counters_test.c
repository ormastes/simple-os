/* The three counters of the kernel heap against a walk over all its blocks,
 * after each of many random allocations, frees and size changes. */
#include <stdio.h>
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

static int right(void)
{
    size_t live = 0, object = 0, objects = 0;
    for (size_t at = 0; at < heap.used;) {
        SimpleosHeapBlock *block = (SimpleosHeapBlock *)(storage + at);
        size_t span = simpleos_reclaim_span(block);
        if (block->span_flags & SIMPLEOS_HEAP_LIVE) {
            live += span;
            if (block->span_flags & SIMPLEOS_HEAP_OBJECT) { object += span; ++objects; }
        }
        at += span;
    }
    return live == heap.live_bytes && object == heap.object_bytes && objects == heap.objects;
}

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
    printf("PASS: 200000 steps, %u objects\n", marked);
    return 0;
}
