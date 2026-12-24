/* Host stand-in for the memory calls simpleos_malloc.c makes: mmap (10) only. */
#include <stdint.h>
#include <sys/mman.h>
int simpleos_errno; /* simpleos_rust_alloc_test.shs gives errno this name */
int64_t simpleos_syscall(int64_t number, int64_t a, int64_t length, int64_t c, int64_t d, int64_t e)
{
    (void)a; (void)c; (void)d; (void)e;
    if (number != 10) return -38;
    void *p = mmap(0, (size_t)length, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return p == MAP_FAILED ? -12 : (int64_t)p;
}
