/*
 * SimpleOS malloc: boundary tags, lists by size class, constant cost.
 * Written for this repository; no code of another allocator is in it.
 *
 * Every block starts with a 16-byte header holding its own size and the size
 * of the block before it, so free() finds both neighbours at once and joins
 * them. Free blocks hang in lists by size class; a bitmap finds the next
 * class that has one. The version before this one (simpleos_malloc.c) walked
 * the whole heap for every free block at each malloc: 29 ms per malloc and
 * free with 2,000 live blocks on a fast host, so no larger program finished.
 *
 * A wrong free ends the program with a message: the address is not a block
 * (misaligned, outside the heap, sizes that disagree with the neighbours), or
 * the block is already free. So does a damaged free list.
 *
 * ponytail: freed memory is reused but never unmapped. The bare-exec munmap
 * answers success and keeps the pages, so unmapping would make a level program
 * grow. Unmap whole regions here once munmap gives pages back; see
 * doc/08_tracking/todo/libc_malloc_returns_pages_2026-12-23.md.
 */

#include "include/stdlib.h"
#include "include/string.h"
/* unistd.h would collide with that of the host test */
#include <stdint.h>

extern long write(int, const void *, size_t);
extern int64_t simpleos_syscall(int64_t, int64_t, int64_t, int64_t,
                                 int64_t, int64_t);

#define HEAP_PAGE_SIZE 4096
#define HEADER_SIZE    16
#define MIN_ALLOC      32       /* header, and room for the list links */
#define MIN_REGION     ((size_t)64 * 1024)
/* Growing in steps of an eighth of the heap keeps the number of regions small
 * for small blocks; the limit only counts for many separate large ones. */
#define MAX_REGIONS    4096

typedef struct block_header {
    size_t size;        /* with header; bit 0 = in use */
    size_t prev_size;   /* of the block before this one, 0 for the first */
} block_header;

typedef struct free_node {
    struct free_node *next;
    struct free_node *prev;     /* NULL for the first of its list */
} free_node;

typedef struct {
    char  *base;
    size_t size;                /* a 16-byte in-use header ends each region */
} heap_region;

#define BLOCK_SIZE(b)   ((b)->size & ~(size_t)1)
#define BLOCK_INUSE(b)  ((b)->size & 1)
#define NODE(b)         ((free_node *)((char *)(b) + HEADER_SIZE))
#define BLOCK(n)        ((block_header *)((char *)(n) - HEADER_SIZE))
#define AFTER(b)        ((block_header *)((char *)(b) + BLOCK_SIZE(b)))
#define BEFORE(b)       ((block_header *)((char *)(b) - (b)->prev_size))

/* Eight classes per power of two: exact below 256 bytes, 12% wide above. */
#define CLASSES         512
static free_node *lists[CLASSES];
static uint64_t   lists_used[CLASSES / 64];

static heap_region regions[MAX_REGIONS];    /* sorted by address */
static int    region_count = 0;
static size_t heap_bytes = 0;
static volatile int allocator_lock = 0;

/* Without printf, which may allocate. */
static _Noreturn void _stop(const char *what, const void *address) {
    char line[96], *out = line;
    for (const char *in = "malloc: "; *in; ) *out++ = *in++;
    while (*what) *out++ = *what++;
    *out++ = ' '; *out++ = '0'; *out++ = 'x';
    for (int shift = 60; shift >= 0; shift -= 4) *out++ = "0123456789abcdef"[((uintptr_t)address >> shift) & 15];
    *out++ = '\n';
    (void)!write(2, line, (size_t)(out - line));
    _Exit(134);
}

static int _class_of(size_t size) {
    int top = 63 - __builtin_clzll((unsigned long long)size);
    return top * 8 + (int)((size >> (top - 3)) & 7);
}

/* Rounds up to a power of two; 0 on overflow. */
static size_t _round_up(size_t value, size_t align) {
    return value > (size_t)-1 - (align - 1) ? 0 : (value + align - 1) & ~(align - 1);
}

/* The region an address lies in, or the place a new one belongs: the number of
 * regions that start at or below it. */
static int _regions_up_to(uintptr_t address) {
    int low = 0, high = region_count;
    while (low < high) {
        int middle = (low + high) / 2;
        if ((uintptr_t)regions[middle].base <= address) low = middle + 1;
        else high = middle;
    }
    return low;
}

/* Is there a whole block at `block` whose neighbours agree with it? Reads only
 * inside the region. */
static int _block_ok(const block_header *block) {
    uintptr_t address = (uintptr_t)block;
    int i = _regions_up_to(address) - 1;
    if (i < 0 || (address & 15) != 0) return 0;
    size_t offset = address - (uintptr_t)regions[i].base;
    size_t end = regions[i].size - HEADER_SIZE;
    if (offset >= end) return 0;
    size_t size = BLOCK_SIZE(block);
    if (size < MIN_ALLOC || (size & 15) != 0 || size > end - offset) return 0;
    if (AFTER(block)->prev_size != size) return 0;
    if (offset == 0) return block->prev_size == 0;
    if (block->prev_size < MIN_ALLOC || (block->prev_size & 15) != 0 || block->prev_size > offset) return 0;
    return BLOCK_SIZE(BEFORE(block)) == block->prev_size;
}

static int _node_ok(const free_node *node, int class) {
    const block_header *block = BLOCK(node);
    if (!_block_ok(block) || BLOCK_INUSE(block) || _class_of(BLOCK_SIZE(block)) != class) return 0;
    if (node->prev ? node->prev->next != node : lists[class] != node) return 0;
    return node->next == NULL || node->next->prev == node;
}

static void _unlink(block_header *block) {
    free_node *node = NODE(block);
    int class = _class_of(BLOCK_SIZE(block));
    if (!_node_ok(node, class)) _stop("damaged free block", node);
    if (node->next) node->next->prev = node->prev;
    if (node->prev) node->prev->next = node->next;
    else if ((lists[class] = node->next) == NULL) lists_used[class / 64] &= ~(1ULL << (class % 64));
}

/* Writes the header of a free block, tells the next block and lists it. */
static void _publish(block_header *block, size_t size) {
    int class = _class_of(size);
    free_node *node = NODE(block);
    block->size = size;
    AFTER(block)->prev_size = size;
    node->prev = NULL;
    node->next = lists[class];
    if (node->next) node->next->prev = node;
    lists[class] = node;
    lists_used[class / 64] |= 1ULL << (class % 64);
}

/* Takes `size` bytes from the start of a block that is in no list, marks them
 * in use and lists what is left. */
static void _take(block_header *block, size_t whole, size_t size) {
    /* First of all: the checks need the headers as they were. */
    block_header *after = (block_header *)((char *)block + whole);
    if (whole != size && !BLOCK_INUSE(after)) {
        _unlink(after);
        whole += BLOCK_SIZE(after);
    }
    if (whole - size < MIN_ALLOC) size = whole;
    block->size = size | 1;
    AFTER(block)->prev_size = size;
    if (whole != size) _publish(AFTER(block), whole - size);
}

/* First block of `class` that is large enough, looking at no more than `limit`. */
static block_header *_fit(int class, size_t size, size_t limit) {
    /* With no node before the first one, the links cannot form a circle. */
    if (lists[class] && lists[class]->prev) _stop("damaged free list", lists[class]);
    for (free_node *node = lists[class]; node && limit > 0; node = node->next, limit--) {
        if (!_node_ok(node, class)) _stop("damaged free block", node);
        if (BLOCK_SIZE(BLOCK(node)) >= size) return BLOCK(node);
    }
    return NULL;
}

static block_header *_find(size_t size) {
    int class = _class_of(size);
    block_header *block = _fit(class, size, 8);
    if (block) return block;
    /* Every block of a higher class is large enough. */
    int next = class + 1;
    for (int word = next / 64; word < CLASSES / 64; word++) {
        uint64_t used = lists_used[word];
        if (word == next / 64) used &= ~0ULL << (next % 64);
        if (used) return _fit(word * 64 + __builtin_ctzll(used), size, 1);
    }
    /* Never take new memory while a block fits. */
    return _fit(class, size, (size_t)-1);
}

static block_header *_new_region(size_t size) {
    if (region_count >= MAX_REGIONS) return NULL;
    size_t step = heap_bytes / 8 > MIN_REGION ? heap_bytes / 8 : MIN_REGION;
    size_t need = size > (size_t)-1 - HEADER_SIZE ? 0 : _round_up(size + HEADER_SIZE, HEAP_PAGE_SIZE);
    if (need == 0 || need > (size_t)INT64_MAX) return NULL;
    size_t mapped = need > step ? need : _round_up(step, HEAP_PAGE_SIZE);
    int64_t address = simpleos_syscall(10, 0, (int64_t)mapped, 3 /* read, write */, 0, 0);
    if (address <= 0 && mapped > need) {
        mapped = need;          /* near the limit: only what is asked for */
        address = simpleos_syscall(10, 0, (int64_t)mapped, 3, 0, 0);
    }
    if (address <= 0) return NULL;
    char *base = (char *)(uintptr_t)address;
    int place = _regions_up_to((uintptr_t)base);
    memmove(&regions[place + 1], &regions[place], (size_t)(region_count - place) * sizeof(heap_region));
    regions[place].base = base;
    regions[place].size = mapped;
    region_count++;
    heap_bytes += mapped;
    block_header *block = (block_header *)base;
    block->size = mapped - HEADER_SIZE;
    block->prev_size = 0;
    AFTER(block)->size = HEADER_SIZE | 1;
    AFTER(block)->prev_size = mapped - HEADER_SIZE;
    return block;
}

/* Block size for a request, 0 when it cannot be met. */
static size_t _block_size(size_t payload) {
    if (payload == 0 || payload > (size_t)-1 - HEADER_SIZE) return 0;
    size_t size = _round_up(payload + HEADER_SIZE, 16);
    return size != 0 && size < MIN_ALLOC ? MIN_ALLOC : size;
}

static void *_malloc_locked(size_t payload) {
    size_t size = _block_size(payload);
    if (size == 0) return NULL;
    block_header *block = _find(size);
    if (block) _unlink(block);
    else if ((block = _new_region(size)) == NULL) return NULL;
    _take(block, BLOCK_SIZE(block), size);
    return NODE(block);
}

/* For alignments above 16: takes a block with room to spare and gives the part
 * before the aligned place back. The result is an ordinary block. */
static void *_aligned_locked(size_t align, size_t payload) {
    size_t size = _block_size(payload);
    if (size == 0 || align > (size_t)-1 - MIN_ALLOC || size > (size_t)-1 - align - MIN_ALLOC) return NULL;
    size_t with_room = size + align + MIN_ALLOC;
    block_header *block = _find(with_room);
    if (block) _unlink(block);
    else if ((block = _new_region(with_room)) == NULL) return NULL;
    size_t whole = BLOCK_SIZE(block);
    uintptr_t start = (uintptr_t)NODE(block);
    size_t front = ((start + align - 1) & ~(uintptr_t)(align - 1)) - start;
    if (front != 0 && front < MIN_ALLOC) front += align;
    if (front == 0) {
        _take(block, whole, size);
        return NODE(block);
    }
    block_header *aligned = (block_header *)((char *)block + front);
    _take(aligned, whole - front, size);
    _publish(block, front);
    return NODE(aligned);
}

static block_header *_live_block(void *pointer) {
    if ((uintptr_t)pointer < HEADER_SIZE || !_block_ok(BLOCK(pointer))) _stop("not a block", pointer);
    if (!BLOCK_INUSE(BLOCK(pointer))) _stop("double free", pointer);
    return BLOCK(pointer);
}

static void _free_locked(void *pointer) {
    block_header *block = _live_block(pointer);
    size_t size = BLOCK_SIZE(block);
    block_header *after = AFTER(block);
    if (!BLOCK_INUSE(after)) {
        _unlink(after);
        size += BLOCK_SIZE(after);
    }
    if (block->prev_size != 0 && !BLOCK_INUSE(BEFORE(block))) {
        block = BEFORE(block);
        _unlink(block);
        size += BLOCK_SIZE(block);
        /* A second free of the joined block must not find a live header. */
        ((block_header *)((char *)pointer - HEADER_SIZE))->size = 0;
    }
    _publish(block, size);
}

static void *_realloc_locked(void *pointer, size_t payload) {
    if (!pointer) return _malloc_locked(payload);
    if (payload == 0) { _free_locked(pointer); return NULL; }
    block_header *block = _live_block(pointer);
    size_t size = _block_size(payload);
    if (size == 0) return NULL;
    size_t whole = BLOCK_SIZE(block);
    block_header *after = AFTER(block);
    if (size > whole && !BLOCK_INUSE(after) && whole + BLOCK_SIZE(after) >= size) {
        _unlink(after);
        whole += BLOCK_SIZE(after);
    }
    if (size <= whole) {
        _take(block, whole, size);
        return pointer;
    }
    void *moved = _malloc_locked(payload);
    if (!moved) return NULL;
    memcpy(moved, pointer, whole - HEADER_SIZE);
    _free_locked(pointer);
    return moved;
}

/* One lock for the shared state; nothing below it calls the functions here. */
static void _allocator_lock(void) {
    while (__sync_lock_test_and_set(&allocator_lock, 1)) { }
}

static void _allocator_unlock(void) {
    __sync_lock_release(&allocator_lock);
}

void *malloc(size_t size) {
    _allocator_lock();
    void *result = _malloc_locked(size);
    _allocator_unlock();
    return result;
}

/* `align` must be a non-zero power of two; fail closed for all callers. */
void *simpleos_malloc_aligned(size_t align, size_t size) {
    if (align == 0 || (align & (align - 1)) != 0) return NULL;
    _allocator_lock();
    void *result = align <= 16 ? _malloc_locked(size) : _aligned_locked(align, size);
    _allocator_unlock();
    return result;
}

void free(void *ptr) {
    if (!ptr) return;
    _allocator_lock();
    _free_locked(ptr);
    _allocator_unlock();
}

void *calloc(size_t nmemb, size_t size) {
    if (nmemb != 0 && size > (size_t)-1 / nmemb) return NULL;
    void *result = malloc(nmemb * size);
    if (result) memset(result, 0, nmemb * size);
    return result;
}

void *realloc(void *ptr, size_t size) {
    _allocator_lock();
    void *result = _realloc_locked(ptr, size);
    _allocator_unlock();
    return result;
}
