#ifndef SIMPLEOS_RECLAIM_HEAP_H
#define SIMPLEOS_RECLAIM_HEAP_H

#include <stddef.h>
#include <stdint.h>

/* Single-owner freestanding heap. A block is released by an explicit free, or by
 * simpleos_reclaim_collect.h once nothing refers to it: retained RuntimeValue
 * objects are never reclaimed by frame-wide rewinding.
 * Physical links coalesce neighbours; size bins avoid scanning live objects.
 * The caller supplies 16-byte-aligned storage and serializes access, as it did
 * for the former bump heap. No allocation moves except explicit realloc. */
typedef struct SimpleosHeapBlock SimpleosHeapBlock;
struct SimpleosHeapBlock {
    size_t span_flags;
    SimpleosHeapBlock *previous;
    SimpleosHeapBlock *free_next;
    SimpleosHeapBlock *free_previous;
};

/* Free blocks of less than 1024 bytes: a list for each size. Larger ones: eight
 * lists for each doubling, so what a search has to pass over stays short. */
#define SIMPLEOS_HEAP_BINS 256
#define SIMPLEOS_HEAP_ALIGNMENT 16u
#define SIMPLEOS_HEAP_LIVE ((size_t)1)
/* The block starts with a HeapHeader. The span is a multiple of 16, so this and
 * three more bits are free. A move keeps it, free drops it. */
#define SIMPLEOS_HEAP_OBJECT ((size_t)2)
/* For simpleos_reclaim_collect.h: the block may be collected; it was reached. */
#define SIMPLEOS_HEAP_COLLECT ((size_t)4)
#define SIMPLEOS_HEAP_MARK ((size_t)8)
/* A text that someone else may hold too: rt_string_free refuses it. The lowest bits are
 * taken, and no heap is large enough to need the highest one for a span. */
#define SIMPLEOS_HEAP_SHARED (~(SIZE_MAX >> 1))
#define SIMPLEOS_HEAP_FLAGS (SIMPLEOS_HEAP_SHARED | (size_t)15)

typedef struct {
    unsigned char *storage;
    size_t capacity;
    size_t used;
    SimpleosHeapBlock *last;
    SimpleosHeapBlock *bins[SIMPLEOS_HEAP_BINS];
    uint32_t used_bins[SIMPLEOS_HEAP_BINS / 32];    /* a bit for each list with blocks */
    /* What is allocated now, block headers included; `used` is only the top. */
    size_t live_bytes;
    size_t object_bytes;    /* of these in blocks marked SIMPLEOS_HEAP_OBJECT */
    size_t objects;
    size_t new_flags;       /* 0, or SIMPLEOS_HEAP_COLLECT for blocks made from now on */
} SimpleosReclaimHeap;

_Static_assert(sizeof(SimpleosHeapBlock) % SIMPLEOS_HEAP_ALIGNMENT == 0,
               "heap header must preserve payload alignment");
#ifdef SIMPLEOS_HEAP_FRAME_MIN
_Static_assert((size_t)(SIMPLEOS_HEAP_FRAME_MIN) >= (SIMPLEOS_HEAP_ALIGNMENT << 1) &&
               (((size_t)(SIMPLEOS_HEAP_FRAME_MIN) & ((size_t)(SIMPLEOS_HEAP_FRAME_MIN) - 1)) == 0),
               "SIMPLEOS_HEAP_FRAME_MIN must be a power of two >= 32");
#endif

static inline size_t simpleos_reclaim_span(const SimpleosHeapBlock *block)
{
    return block->span_flags & ~SIMPLEOS_HEAP_FLAGS;
}

static inline unsigned simpleos_reclaim_bin(size_t span)
{
    if (span < 1024) return (unsigned)(span / 16);
    unsigned doublings = 0;
    for (; span >= 2048; span >>= 1) ++doublings;
    unsigned bin = 64 + doublings * 8 + (unsigned)((span - 1024) / 128);
    return bin < SIMPLEOS_HEAP_BINS ? bin : SIMPLEOS_HEAP_BINS - 1;
}

static inline SimpleosHeapBlock *simpleos_reclaim_next(
    SimpleosReclaimHeap *heap, SimpleosHeapBlock *block)
{
    unsigned char *next = (unsigned char *)block + simpleos_reclaim_span(block);
    return next < heap->storage + heap->used ? (SimpleosHeapBlock *)next : NULL;
}

static inline void simpleos_reclaim_unlink(SimpleosReclaimHeap *heap,
                                         SimpleosHeapBlock *block)
{
    unsigned bin = simpleos_reclaim_bin(simpleos_reclaim_span(block));
    if (block->free_previous) block->free_previous->free_next = block->free_next;
    else if (!(heap->bins[bin] = block->free_next))
        heap->used_bins[bin / 32] &= ~((uint32_t)1 << (bin % 32));
    if (block->free_next) block->free_next->free_previous = block->free_previous;
    block->free_previous = block->free_next = NULL;
}

static inline void simpleos_reclaim_insert(SimpleosReclaimHeap *heap,
                                         SimpleosHeapBlock *block)
{
    unsigned bin = simpleos_reclaim_bin(simpleos_reclaim_span(block));
    block->free_previous = NULL;
    block->free_next = heap->bins[bin];
    if (block->free_next) block->free_next->free_previous = block;
    heap->bins[bin] = block;
    heap->used_bins[bin / 32] |= (uint32_t)1 << (bin % 32);
}

static inline int simpleos_reclaim_needed(size_t bytes, size_t *span)
{
    if (bytes == 0) bytes = 1;
    if (bytes > SIZE_MAX - sizeof(SimpleosHeapBlock) - 15) return 0;
    *span = sizeof(SimpleosHeapBlock) + ((bytes + 15) & ~(size_t)15);
    return 1;
}

static inline void simpleos_reclaim_mark_object(SimpleosReclaimHeap *heap, void *pointer)
{
    SimpleosHeapBlock *block = (SimpleosHeapBlock *)pointer - 1;
    if (block->span_flags & SIMPLEOS_HEAP_OBJECT) return;
    block->span_flags |= SIMPLEOS_HEAP_OBJECT;
    heap->object_bytes += simpleos_reclaim_span(block);
    ++heap->objects;
}

static inline void simpleos_reclaim_poison_bytes(void *ptr, size_t bytes)
{
#ifdef SIMPLEOS_HEAP_POISON_FREE
    unsigned char *p = (unsigned char *)ptr;
    for (size_t i = 0; i < bytes; ++i)
        p[i] = (unsigned char)(SIMPLEOS_HEAP_POISON_FREE);
#else
    (void)ptr;
    (void)bytes;
#endif
}

static inline SimpleosHeapBlock *simpleos_reclaim_find_free(
    SimpleosReclaimHeap *heap, size_t needed, unsigned start_bin, unsigned end_bin)
{
    for (unsigned bin = start_bin; bin < end_bin; ++bin) {
        if (!(heap->used_bins[bin / 32] >> (bin % 32))) {
            bin |= 31;      /* no more in this word */
            continue;
        }
        for (SimpleosHeapBlock *block = heap->bins[bin]; block; block = block->free_next)
            if (simpleos_reclaim_span(block) >= needed) return block;
    }
    return NULL;
}

static inline void *simpleos_reclaim_alloc(SimpleosReclaimHeap *heap, size_t bytes)
{
    size_t needed;
    if (!simpleos_reclaim_needed(bytes, &needed)) return NULL;
    unsigned start_bin = simpleos_reclaim_bin(needed);
    SimpleosHeapBlock *block = NULL;
#ifdef SIMPLEOS_HEAP_FRAME_MIN
    /* Keep >= SIMPLEOS_HEAP_FRAME_MIN blocks intact while top space remains so
     * medium scratch allocations do not split recycled framebuffers. */
    unsigned frame_bin = simpleos_reclaim_bin((size_t)(SIMPLEOS_HEAP_FRAME_MIN));
    if (start_bin < frame_bin) {
        block = simpleos_reclaim_find_free(heap, needed, start_bin, frame_bin);
        if (!block && (heap->used > heap->capacity || needed > heap->capacity - heap->used))
            block = simpleos_reclaim_find_free(heap, needed, frame_bin, SIMPLEOS_HEAP_BINS);
    } else {
        block = simpleos_reclaim_find_free(heap, needed, start_bin, SIMPLEOS_HEAP_BINS);
    }
#else
    block = simpleos_reclaim_find_free(heap, needed, start_bin, SIMPLEOS_HEAP_BINS);
#endif
    if (block) {
        size_t available = simpleos_reclaim_span(block);
        simpleos_reclaim_unlink(heap, block);
        if (available - needed >= sizeof(SimpleosHeapBlock) + 16) {
            SimpleosHeapBlock *tail = (SimpleosHeapBlock *)((unsigned char *)block + needed);
            tail->span_flags = available - needed;
            tail->previous = block;
            block->span_flags = needed;
            SimpleosHeapBlock *after = simpleos_reclaim_next(heap, tail);
            if (after) after->previous = tail;
            else heap->last = tail;
            simpleos_reclaim_insert(heap, tail);
        }
        block->span_flags |= SIMPLEOS_HEAP_LIVE | heap->new_flags;
        heap->live_bytes += simpleos_reclaim_span(block);
        return block + 1;
    }
    if (heap->used > heap->capacity || needed > heap->capacity - heap->used) return NULL;
    block = (SimpleosHeapBlock *)(heap->storage + heap->used);
    block->span_flags = needed | SIMPLEOS_HEAP_LIVE | heap->new_flags;
    block->previous = heap->last;
    block->free_next = block->free_previous = NULL;
    heap->last = block;
    heap->used += needed;
    heap->live_bytes += needed;
    return block + 1;
}

static inline void simpleos_reclaim_free(SimpleosReclaimHeap *heap, void *pointer)
{
    if (!pointer) return;
    SimpleosHeapBlock *block = (SimpleosHeapBlock *)pointer - 1;
    heap->live_bytes -= simpleos_reclaim_span(block);
    if (block->span_flags & SIMPLEOS_HEAP_OBJECT) {
        heap->object_bytes -= simpleos_reclaim_span(block);
        --heap->objects;
    }
    simpleos_reclaim_poison_bytes(block + 1,
                                  simpleos_reclaim_span(block) - sizeof(SimpleosHeapBlock));
    block->span_flags &= ~SIMPLEOS_HEAP_FLAGS;
    SimpleosHeapBlock *next = simpleos_reclaim_next(heap, block);
    if (next && !(next->span_flags & SIMPLEOS_HEAP_LIVE)) {
        simpleos_reclaim_unlink(heap, next);
        block->span_flags += simpleos_reclaim_span(next);
        simpleos_reclaim_poison_bytes(next, sizeof(SimpleosHeapBlock));
    }
    SimpleosHeapBlock *previous = block->previous;
    if (previous && !(previous->span_flags & SIMPLEOS_HEAP_LIVE)) {
        simpleos_reclaim_unlink(heap, previous);
        previous->span_flags += simpleos_reclaim_span(block);
        simpleos_reclaim_poison_bytes(block, sizeof(SimpleosHeapBlock));
        block = previous;
    }
    next = simpleos_reclaim_next(heap, block);
    if (next) {
        next->previous = block;
        simpleos_reclaim_insert(heap, block);
    } else {
        heap->used = (size_t)((unsigned char *)block - heap->storage);
        heap->last = block->previous;
    }
}

/* The live block that `pointer` starts, or NULL. Any address is safe to ask
 * about: a block counts only when its neighbour's link leads back to it. */
static inline SimpleosHeapBlock *simpleos_reclaim_block(SimpleosReclaimHeap *heap, const void *pointer)
{
    uintptr_t at = (uintptr_t)pointer, start = (uintptr_t)heap->storage, end = start + heap->used;
    if ((at & 15) || at < start + sizeof(SimpleosHeapBlock) || at >= end) return NULL;
    SimpleosHeapBlock *block = (SimpleosHeapBlock *)at - 1;
    size_t span = simpleos_reclaim_span(block);
    if (!(block->span_flags & SIMPLEOS_HEAP_LIVE) || span <= sizeof(SimpleosHeapBlock) ||
        span > end - (uintptr_t)block) return NULL;
    SimpleosHeapBlock *next = simpleos_reclaim_next(heap, block);
    return (next ? next->previous : heap->last) == block ? block : NULL;
}

static inline void *simpleos_reclaim_realloc(SimpleosReclaimHeap *heap,
                                            void *pointer, size_t bytes)
{
    if (!pointer) return simpleos_reclaim_alloc(heap, bytes);
    if (bytes == 0) { simpleos_reclaim_free(heap, pointer); return NULL; }
    size_t needed;
    if (!simpleos_reclaim_needed(bytes, &needed)) return NULL;
    SimpleosHeapBlock *block = (SimpleosHeapBlock *)pointer - 1;
    size_t old_span = simpleos_reclaim_span(block);
    size_t flags = block->span_flags & SIMPLEOS_HEAP_FLAGS;
    if (needed <= old_span) {
        if (old_span - needed >= sizeof(SimpleosHeapBlock) + 16) {
            SimpleosHeapBlock *tail = (SimpleosHeapBlock *)((unsigned char *)block + needed);
            tail->span_flags = (old_span - needed) | SIMPLEOS_HEAP_LIVE;
            tail->previous = block;
            block->span_flags = needed | flags;
            if (flags & SIMPLEOS_HEAP_OBJECT) heap->object_bytes -= old_span - needed;
            SimpleosHeapBlock *after = simpleos_reclaim_next(heap, tail);
            if (after) after->previous = tail;
            else heap->last = tail;
            simpleos_reclaim_free(heap, tail + 1);
        }
        return pointer;
    }
    /* Preserve the common append path without allocating another live buffer. */
    if (heap->last == block && needed - old_span <= heap->capacity - heap->used) {
        heap->used += needed - old_span;
        heap->live_bytes += needed - old_span;
        if (flags & SIMPLEOS_HEAP_OBJECT) heap->object_bytes += needed - old_span;
        block->span_flags = needed | flags;
        return pointer;
    }
    void *replacement = simpleos_reclaim_alloc(heap, bytes);
    if (!replacement) return NULL; /* Failed realloc retains the original owner. */
    if (flags & SIMPLEOS_HEAP_OBJECT) simpleos_reclaim_mark_object(heap, replacement);
    size_t copy = old_span - sizeof(SimpleosHeapBlock);
    if (copy > bytes) copy = bytes;
    for (size_t i = 0; i < copy; ++i)
        ((unsigned char *)replacement)[i] = ((unsigned char *)pointer)[i];
    simpleos_reclaim_free(heap, pointer);
    return replacement;
}

#endif
