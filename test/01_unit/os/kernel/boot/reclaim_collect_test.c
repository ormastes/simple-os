/* simpleos_reclaim_collect() on random object graphs: after each pass exactly the
 * blocks that can be reached are there, with their contents. */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "simpleos_reclaim_collect.h"

#define COUNT 400
#define SLOTS 6
static _Alignas(16) unsigned char storage[1 << 20];
static SimpleosReclaimHeap heap = {storage, sizeof storage, 0, NULL, {NULL}};
static uint64_t map[SIMPLEOS_COLLECT_MAP_WORDS(sizeof storage)];
static uintptr_t *block[COUNT];
static size_t words[COUNT];
static int link_to[COUNT][SLOTS], old[COUNT], keep[COUNT];
static uintptr_t root[8];
static int root_to[8];
static unsigned seed = 7;

static unsigned dice(unsigned n)
{
    seed = seed * 1103515245u + 12345u;
    return (seed >> 8) % n;
}

/* One of the ways in which the kernel writes down the address of a block, in
 * another block or in a root. */
static uintptr_t written(int to, int near)
{
    if (to < 0) return dice(2) ? 0 : ((uintptr_t)0xFF << 24 | dice(1 << 24));   /* a pixel */
    uintptr_t at = (uintptr_t)block[to];
    switch (dice(5)) {
    case 0: return at;
    case 1: return at | 1;                                      /* tagged */
    case 2: {                                                   /* in the middle */
        size_t bytes = words[to] * 8, most = SIMPLEOS_COLLECT_INSIDE - sizeof(SimpleosHeapBlock);
        return at + dice((unsigned)(near && bytes > most ? most : bytes));
    }
    case 3: return at << 3;                                     /* boxed integer */
    default: return at | (uintptr_t)0xFFFFC00000000000u;        /* upper half */
    }
}

static void reach(int i)
{
    if (i < 0 || keep[i]) return;
    keep[i] = 1;
    for (int s = 0; s < SLOTS; ++s) reach(link_to[i][s]);
}

static int counters_right(void)
{
    size_t live = 0, seen = 0;
    SimpleosHeapBlock *before = NULL;
    for (unsigned char *at = storage; at < storage + heap.used; before = (SimpleosHeapBlock *)at, at += simpleos_reclaim_span(before)) {
        SimpleosHeapBlock *b = (SimpleosHeapBlock *)at;
        if (b->previous != before || (b->span_flags & SIMPLEOS_HEAP_MARK)) return 0;
        if (before && !((before->span_flags | b->span_flags) & SIMPLEOS_HEAP_LIVE)) return 0;
        if (b->span_flags & SIMPLEOS_HEAP_LIVE) { live += simpleos_reclaim_span(b); ++seen; if (b->free_next) return 0; }
    }
    return live == heap.live_bytes && before == heap.last && seen <= COUNT;
}

/* A list that has no slots yet: its data pointer is the end of its own block,
 * where the next block or nothing starts. The list stays, a block behind it may
 * stay, and everything else goes. */
static int list_without_slots(void)
{
    static _Alignas(16) unsigned char place[4096];
    static uint64_t bits[SIMPLEOS_COLLECT_MAP_WORDS(sizeof place)];
    SimpleosReclaimHeap h = {place, sizeof place, 0, NULL, {NULL}};
    simpleos_reclaim_collect_arm(&h);
    uintptr_t *lists[2], *other;
    for (int i = 0; i < 2; ++i) {       /* the second one is the last block */
        other = simpleos_reclaim_alloc(&h, 64);
        lists[i] = simpleos_reclaim_alloc(&h, 32);
        if (!other || !lists[i]) return 0;
        memset(other, 0, 64);
        lists[i][0] = 11; lists[i][1] = lists[i][2] = 0;
        lists[i][3] = (uintptr_t)(lists[i] + 4);
    }
    uintptr_t names[2] = {(uintptr_t)lists[0] | 1, (uintptr_t)lists[1] | 1};
    const SimpleosCollectRoots all = {names, names + 2, SIZE_MAX};
    size_t gone = simpleos_reclaim_collect(&h, bits, &all, 1);
    for (int i = 0; i < 2; ++i)
        if (!simpleos_reclaim_block(&h, lists[i]) || lists[i][0] != 11 || lists[i][3] != (uintptr_t)(lists[i] + 4)) return 0;
    if (gone != 96) return 0;           /* the block in front of the first list */
    names[0] = names[1] = 0;
    simpleos_reclaim_collect(&h, bits, &all, 1);
    return h.live_bytes == 0;
}

/* The heap's own `last` is no user of the last block. A number in a global that
 * falls somewhere into a picture is none either; the same number on the stack
 * may be an address that a loop counts up. */
static int globals_that_are_no_users(void)
{
    enum { BYTES = 1 << 20 };
    static _Alignas(16) unsigned char place[4 * BYTES];
    static uint64_t bits[SIMPLEOS_COLLECT_MAP_WORDS(sizeof place)];
    static struct { SimpleosReclaimHeap heap; uintptr_t number; } data = {{place, sizeof place, 0, NULL, {NULL}}, 0};
    const SimpleosCollectRoots globals = {&data, &data + 1, SIMPLEOS_COLLECT_INSIDE};
    const SimpleosCollectRoots stack = {&data.number, &data.number + 1, SIZE_MAX};
    simpleos_reclaim_collect_arm(&data.heap);
    for (int i = 0; i < 6; ++i) {
        uintptr_t at = (uintptr_t)simpleos_reclaim_alloc(&data.heap, BYTES);
        if (!at) return 0;
        memset((void *)at, 0, BYTES);
        uintptr_t near = at + 4096, far = at + BYTES / 2;
        data.number = i == 0 ? 0 : i == 1 || i == 4 ? far : i == 2 || i == 5 ? far << 3 : near;
        int stays = i == 3 || i == 4;
        simpleos_reclaim_collect(&data.heap, bits, i < 4 ? &globals : &stack, 1);
        if ((simpleos_reclaim_block(&data.heap, (void *)at) != NULL) != stays) { printf("FAIL: number %d\n", i); return 0; }
        data.number = 0;
        simpleos_reclaim_collect(&data.heap, bits, &globals, 1);
        if (data.heap.live_bytes) return 0;
    }
    return 1;
}

/* A picture full of numbers that point far into the picture itself. To look for
 * its start from each of them took most of a pass: here 16 thousand million steps. */
static int far_words_are_cheap(void)
{
    enum { BYTES = 1 << 24 };
    static _Alignas(16) unsigned char big[BYTES + 4096];
    static uint64_t big_map[SIMPLEOS_COLLECT_MAP_WORDS(sizeof big)];
    static SimpleosReclaimHeap h = {big, sizeof big, 0, NULL, {NULL}};
    simpleos_reclaim_collect_arm(&h);
    uintptr_t *picture = simpleos_reclaim_alloc(&h, BYTES);
    void *lost = simpleos_reclaim_alloc(&h, 64);
    if (!picture || !lost) return 0;
    for (size_t i = 0; i < BYTES / 8; ++i) picture[i] = (uintptr_t)&picture[i];
    const SimpleosCollectRoots roots[] = {{&picture, &picture + 1, SIZE_MAX}};
    clock_t from = clock();
    size_t gone = simpleos_reclaim_collect(&h, big_map, roots, 1);
    double seconds = (double)(clock() - from) / CLOCKS_PER_SEC;
    if (gone != 96 || !simpleos_reclaim_block(&h, picture)) return 0;
    if (seconds > 1) printf("FAIL: %.1f s for a picture of 16 MB\n", seconds);
    return seconds <= 1;
}

int main(void)
{
    if (!list_without_slots()) { printf("FAIL: a list without slots\n"); return 1; }
    if (!globals_that_are_no_users()) { printf("FAIL: globals\n"); return 1; }
    if (!far_words_are_cheap()) { printf("FAIL: far words\n"); return 1; }
    unsigned freed = 0, kept = 0;
    for (int round = 0; round < 3000; ++round) {
        if (round == 5) simpleos_reclaim_collect_arm(&heap);
        for (int i = 0; i < COUNT; ++i) {
            if (block[i] || dice(3)) continue;
            /* Even: an odd one leaves a word of padding with an old address in
             * it, and that may keep a block. */
            words[i] = (SLOTS + 2 + dice(dice(40) ? 30 : 4000)) & ~1u;
            block[i] = simpleos_reclaim_alloc(&heap, words[i] * 8);
            if (!block[i]) continue;
            old[i] = round < 5;
            for (size_t w = 0; w < words[i]; ++w) block[i][w] = 0;
            for (int s = 0; s < SLOTS; ++s) link_to[i][s] = -1;
            block[i][SLOTS] = (uintptr_t)i + 1;
        }
        for (int n = 0; n < 300; ++n) {     /* change some links */
            int i = (int)dice(COUNT), s = (int)dice(SLOTS), to = dice(3) ? -1 : (int)dice(COUNT);
            if (!block[i] || (to >= 0 && !block[to])) continue;
            link_to[i][s] = to;
            block[i][s] = written(to, 1);
        }
        for (int r = 0; r < 8; ++r) {
            root_to[r] = dice(2) ? -1 : (int)dice(COUNT);
            if (root_to[r] >= 0 && !block[root_to[r]]) root_to[r] = -1;
            root[r] = written(root_to[r], r >= 3);
        }
        /* Every block has a number that looks like an address, but is none. */
        for (int i = 0; i < COUNT; ++i) {
            int of = (int)dice(COUNT), deep = words[of] * 8 > SIMPLEOS_COLLECT_INSIDE && dice(2);
            if (block[i]) block[i][SLOTS + 1] = !block[of] ? 0 :
                deep ? (uintptr_t)block[of] + SIMPLEOS_COLLECT_INSIDE : ((uintptr_t)block[of] + 16) << 3;
        }
        memset(keep, 0, sizeof keep);
        for (int r = 0; r < 8; ++r) reach(root_to[r]);
        for (int i = 0; i < COUNT; ++i) if (block[i] && old[i]) reach(i);
        size_t was = heap.live_bytes;
        const SimpleosCollectRoots roots[] = {{root, root + 3, SIZE_MAX}, {root + 3, root + 8, SIMPLEOS_COLLECT_INSIDE}};
        size_t gone = simpleos_reclaim_collect(&heap, map, roots, 2);
        if (was - heap.live_bytes != gone) { printf("FAIL: round %d count\n", round); return 1; }
        for (int i = 0; i < COUNT; ++i) {
            if (!block[i]) continue;
            int there = simpleos_reclaim_block(&heap, block[i]) != NULL;
            if (there != keep[i] || (there && block[i][SLOTS] != (uintptr_t)i + 1)) {
                printf("FAIL: round %d block %d there=%d reachable=%d\n", round, i, there, keep[i]);
                return 1;
            }
            if (there) ++kept; else { ++freed; block[i] = NULL; }
        }
        if (!counters_right()) { printf("FAIL: round %d heap\n", round); return 1; }
    }
    if (freed < 10000 || kept < 10000) { printf("FAIL: too little happened: %u %u\n", freed, kept); return 1; }
    printf("PASS: 3000 passes, %u blocks given back, %u kept\n", freed, kept);
    return 0;
}
