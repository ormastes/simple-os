#ifndef SIMPLEOS_VIRTIO_EARLY_QUEUE_POOL_H
#define SIMPLEOS_VIRTIO_EARLY_QUEUE_POOL_H

#include <stdint.h>

/* Dedicated 4 KiB-aligned static virtqueue pages for VirtioDevice.init()
 * before the PMM is initialized. Kept in .bss outside the freestanding heap
 * and never managed by simpleos_reclaim_heap. Each slot holds 3 pages (12 KiB):
 * descriptor table, available ring, and used ring. */
#define SIMPLEOS_VIRTIO_EARLY_QUEUE_BYTES (3U * 4096U)

#ifndef SIMPLEOS_VIRTIO_EARLY_QUEUE_SLOTS
#define SIMPLEOS_VIRTIO_EARLY_QUEUE_SLOTS 4U
#endif

#if SIMPLEOS_VIRTIO_EARLY_QUEUE_SLOTS > 0U
static uint8_t g_simpleos_virtio_early_queue_pool[SIMPLEOS_VIRTIO_EARLY_QUEUE_SLOTS][SIMPLEOS_VIRTIO_EARLY_QUEUE_BYTES]
    __attribute__((aligned(4096)));
static uint32_t g_simpleos_virtio_early_queue_next = 0U;
#endif

uint64_t simpleos_virtio_early_queue_alloc(void)
{
#if SIMPLEOS_VIRTIO_EARLY_QUEUE_SLOTS > 0U
    if (g_simpleos_virtio_early_queue_next >= SIMPLEOS_VIRTIO_EARLY_QUEUE_SLOTS) {
        return 0ULL;
    }
    uint32_t slot = g_simpleos_virtio_early_queue_next++;
    uint8_t *base = g_simpleos_virtio_early_queue_pool[slot];
    for (uint32_t i = 0U; i < SIMPLEOS_VIRTIO_EARLY_QUEUE_BYTES; i++) {
        base[i] = 0U;
    }
    return (uint64_t)(uintptr_t)base;
#else
    return 0ULL;
#endif
}

#endif /* SIMPLEOS_VIRTIO_EARLY_QUEUE_POOL_H */
