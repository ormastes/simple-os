#define malloc simpleos_test_malloc
#define free simpleos_test_free
#define calloc simpleos_test_calloc
#define realloc simpleos_test_realloc

#include <stddef.h>
#include <stdint.h>

int errno;

int64_t simpleos_syscall(int64_t number, int64_t a, int64_t b, int64_t c,
                         int64_t d, int64_t e)
{
    static _Alignas(4096) char arena[1 << 20];
    static size_t used;
    (void)a; (void)c; (void)d; (void)e;
    if (number != 10 || (size_t)b > sizeof arena - used) return -12;
    used += (size_t)b;
    return (int64_t)(uintptr_t)(arena + used - (size_t)b);
}

#include "src/os/libc/simpleos_malloc.c"
#include "src/os/libc/simpleos_alloc.c"

int main(void)
{
    void *ptr = (void *)(uintptr_t)0x1234;
    if (posix_memalign(&ptr, 16U, 64U) != 0 || !ptr) return 1;
    if (((uintptr_t)ptr & 15U) != 0) return 2;
    simpleos_test_free(ptr);

    if (posix_memalign(&ptr, 64U, 64U) != 0 || ((uintptr_t)ptr & 63U) != 0) return 3;
    simpleos_test_free(ptr);
    ptr = (void *)(uintptr_t)0x5678;
    if (posix_memalign(&ptr, 4096U, (size_t)-1) != ENOMEM || ptr != (void *)(uintptr_t)0x5678) return 4;
    if (posix_memalign(&ptr, 3U, 64U) != EINVAL) return 5;
    errno = 0;
    if (aligned_alloc(16U, 17U) != NULL || errno != EINVAL) return 6;
    ptr = aligned_alloc(64U, 64U);
    if (!ptr || ((uintptr_t)ptr & 63U) != 0) return 7;
    simpleos_test_free(ptr);
    ptr = valloc(1U);
    if (!ptr || ((uintptr_t)ptr & 4095U) != 0) return 8;
    simpleos_test_free(ptr);
    errno = 0;
    if (pvalloc((size_t)-1) != NULL || errno != ENOMEM) return 9;
    return 0;
}
