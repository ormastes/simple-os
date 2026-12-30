#ifndef SIMPLEOS_RECLAIM_COLLECT_H
#define SIMPLEOS_RECLAIM_COLLECT_H

#include "simpleos_reclaim_heap.h"

/* Gives back the blocks that nothing refers to any more. Compiled code releases
 * few of its temporaries (34,649 of the 35,529 objects of one desktop frame were
 * never given back), so a loop that runs for ever has to look for them.
 *
 * When in doubt a block stays. No block moves. A block goes only if it was made
 * after simpleos_reclaim_collect_arm() and no aligned word of the roots, of a
 * block from before that, or of a block that stays could be its address:
 * tagged in the low bits, in the middle of the block, in the upper half of the
 * address space, or as a boxed integer (shifted by 3).
 * A word inside a block counts for less, because pictures are full of numbers
 * that look like addresses (an opaque pixel divided by 8 is one in this heap):
 * as a boxed integer it has to be the exact address of a block, and otherwise it
 * has to lie within SIMPLEOS_COLLECT_INSIDE bytes of the start of one. That is
 * enough for a buffer that was aligned to a page by hand. A word of a global
 * counts as little: a step limit of 300,000,000 is one, and it kept a picture of
 * 7.6 MB for ever. Only a stack has addresses that a loop counts up.
 * The heap's own state is not read: its `last` would keep the last block.
 * The caller names ALL memory that can hold an address, its registers and stack
 * too, and lets nothing else use the heap meanwhile. */
#define SIMPLEOS_COLLECT_ADDRESS_BITS (((uintptr_t)1 << 46) - 1)
#define SIMPLEOS_COLLECT_INSIDE 8192u

typedef struct {
    const void *from;
    const void *to;
    size_t inside;      /* SIZE_MAX for a stack, else SIMPLEOS_COLLECT_INSIDE */
} SimpleosCollectRoots;

typedef struct {
    SimpleosReclaimHeap *heap;
    uint64_t *starts;               /* one bit for each 16 bytes of storage */
    SimpleosHeapBlock *pending;     /* marked, not read yet; linked by free_next */
} SimpleosCollector;

#define SIMPLEOS_COLLECT_MAP_WORDS(capacity) (((capacity) / 16 + 63) / 64)

static inline void simpleos_reclaim_collect_arm(SimpleosReclaimHeap *heap)
{
    heap->new_flags = SIMPLEOS_HEAP_COLLECT;
}

static inline void simpleos_collect_note(SimpleosCollector *c, uintptr_t address, size_t inside)
{
    uintptr_t at = address - (uintptr_t)c->heap->storage;
    if (at >= c->heap->used) return;
    size_t bit = at / 16, word = bit / 64;
    uint64_t seen = c->starts[word] & (~(uint64_t)0 >> (63 - bit % 64));
    while (!seen) {     /* bit 0 of the map is always set */
        /* The start is before this map word, so further away than `inside`. Without
         * this, the numbers in a picture walked back through all of it. */
        if (at - word * 1024 >= inside) return;
        seen = c->starts[--word];
    }
    size_t start = word * 64 + 63 - (size_t)__builtin_clzll(seen);
    SimpleosHeapBlock *block = (SimpleosHeapBlock *)(c->heap->storage + start * 16);
    if (at - start * 16 > inside) return;
    if ((block->span_flags & (SIMPLEOS_HEAP_LIVE | SIMPLEOS_HEAP_MARK)) != SIMPLEOS_HEAP_LIVE) return;
    block->span_flags |= SIMPLEOS_HEAP_MARK;
    block->free_next = c->pending;
    c->pending = block;
}

static inline void simpleos_collect_read(SimpleosCollector *c, const void *from, const void *to, size_t inside)
{
    const uintptr_t *p = (const uintptr_t *)(((uintptr_t)from + 7) & ~(uintptr_t)7);
    uintptr_t low = (uintptr_t)c->heap->storage, used = c->heap->used;
    for (; (uintptr_t)(p + 1) <= (uintptr_t)to; ++p) {
        if (*p < low) continue;     /* too small for either form; most words are */
        if ((const void *)p >= (const void *)c->heap && (const void *)p < (const void *)(c->heap + 1)) continue;
        uintptr_t direct = *p & SIMPLEOS_COLLECT_ADDRESS_BITS, boxed = *p >> 3;
        if (direct - low < used) simpleos_collect_note(c, direct, inside);
        if (boxed - low < used) simpleos_collect_note(c, boxed, SIMPLEOS_COLLECT_INSIDE);
    }
}

static inline void simpleos_collect_read_block(SimpleosCollector *c, SimpleosHeapBlock *b)
{
    const uintptr_t *p = (const uintptr_t *)(b + 1), *end = (const uintptr_t *)((unsigned char *)b + simpleos_reclaim_span(b));
    uintptr_t low = (uintptr_t)c->heap->storage, used = c->heap->used;
    for (; p < end; ++p) {
        if (*p < low) continue;
        uintptr_t direct = *p & SIMPLEOS_COLLECT_ADDRESS_BITS, boxed = *p >> 3;
        if (direct - low < used) simpleos_collect_note(c, direct, SIMPLEOS_COLLECT_INSIDE);
        /* Payloads start 16-byte aligned, right behind the block header. */
        if (!(*p & 127) && boxed - low < used) simpleos_collect_note(c, boxed, sizeof(SimpleosHeapBlock));
    }
}

/* `starts` has SIMPLEOS_COLLECT_MAP_WORDS(capacity) words. Returns the bytes
 * given back. */
static inline size_t simpleos_reclaim_collect(SimpleosReclaimHeap *heap, uint64_t *starts,
                                              const SimpleosCollectRoots *roots, size_t count)
{
    if (!heap->used) return 0;
    /* A heap whose addresses the mask would cut: every block would look unused. */
    if (((uintptr_t)heap->storage + heap->capacity) & ~SIMPLEOS_COLLECT_ADDRESS_BITS) return 0;
    SimpleosCollector c = {heap, starts, NULL};
    size_t before = heap->live_bytes, words = SIMPLEOS_COLLECT_MAP_WORDS(heap->used);
    for (size_t i = 0; i < words; ++i) starts[i] = 0;
    SimpleosHeapBlock *first = (SimpleosHeapBlock *)heap->storage;
    for (SimpleosHeapBlock *b = first; b; b = simpleos_reclaim_next(heap, b)) {
        size_t bit = (size_t)((unsigned char *)b - heap->storage) / 16;
        starts[bit / 64] |= (uint64_t)1 << (bit % 64);
        if ((b->span_flags & (SIMPLEOS_HEAP_LIVE | SIMPLEOS_HEAP_COLLECT)) == SIMPLEOS_HEAP_LIVE) {
            b->span_flags |= SIMPLEOS_HEAP_MARK;
            b->free_next = c.pending;
            c.pending = b;
        }
    }
    for (size_t i = 0; i < count; ++i) simpleos_collect_read(&c, roots[i].from, roots[i].to, roots[i].inside);
    while (c.pending) {
        SimpleosHeapBlock *b = c.pending;
        c.pending = b->free_next;
        b->free_next = NULL;
        simpleos_collect_read_block(&c, b);
    }
    for (SimpleosHeapBlock *b = first; b;) {
        SimpleosHeapBlock *next = simpleos_reclaim_next(heap, b);
        if (b->span_flags & SIMPLEOS_HEAP_MARK) {
            b->span_flags &= ~SIMPLEOS_HEAP_MARK;
        } else if (b->span_flags & SIMPLEOS_HEAP_LIVE) {
            /* free() joins the block with a free one behind it: go past that. */
            if (next && !(next->span_flags & SIMPLEOS_HEAP_LIVE)) next = simpleos_reclaim_next(heap, next);
            simpleos_reclaim_free(heap, b + 1);
        }
        b = next;
    }
    return before - heap->live_bytes;
}

#endif
