/*
 * SimpleOS Libc Shim — Aligned memory allocation
 *
 * posix_memalign, aligned_alloc, memalign, valloc, pvalloc. Every result is an
 * ordinary block of simpleos_malloc.c, so free() and realloc() take it.
 */

#include "include/stdlib.h"
#include "include/errno.h"
#include "include/string.h"

extern int errno;

void *simpleos_malloc_aligned(size_t align, size_t size);

static int _valid_alignment(size_t alignment) {
    return alignment >= sizeof(void *) &&
           (alignment & (alignment - 1)) == 0;
}

/* ====================================================================
 * posix_memalign — aligned allocation (POSIX)
 * ==================================================================== */

int posix_memalign(void **memptr, size_t alignment, size_t size) {
    /* alignment must be a power of two and >= sizeof(void *) */
    if (!_valid_alignment(alignment))
        return EINVAL;

    if (size == 0) {
        *memptr = NULL;
        return 0;
    }

    void *raw = simpleos_malloc_aligned(alignment, size);
    if (!raw) return ENOMEM;
    *memptr = raw;
    return 0;
}

/* ====================================================================
 * C11 / legacy aligned allocation wrappers
 * ==================================================================== */

static void *aligned_or_null(size_t alignment, size_t size) {
    void *ptr = NULL;
    int result = posix_memalign(&ptr, alignment, size);
    if (result != 0) errno = result;
    return ptr;
}

void *aligned_alloc(size_t alignment, size_t size) {
    if (!_valid_alignment(alignment) || size % alignment != 0) {
        errno = EINVAL;
        return NULL;
    }
    return aligned_or_null(alignment, size);
}

void *memalign(size_t alignment, size_t size) {
    return aligned_or_null(alignment, size);
}

void *valloc(size_t size) {
    return aligned_or_null(4096, size);
}

void *pvalloc(size_t size) {
    if (size > (size_t)-1 - 4095) {
        errno = ENOMEM;
        return NULL;
    }
    return aligned_or_null(4096, (size + 4095) & ~(size_t)4095);
}
