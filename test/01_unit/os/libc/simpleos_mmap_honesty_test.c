/* mmap of the guest libc: memory it cannot give must not look like success. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "../../../../libc/include/errno.h"
#undef errno
#include "../../../../libc/include/sys/mman.h"

extern int os_errno;
void *os_mmap(void *addr, size_t length, int prot, int flags, int fd, long offset);

static int calls;
static int64_t answer;
int64_t simpleos_syscall(int64_t number, int64_t a, int64_t b, int64_t c, int64_t d, int64_t e)
{
    (void)a; (void)b; (void)c; (void)d; (void)e;
    calls += number == 10;
    return answer;
}

static void refused(int flags, int fd, long offset, int error)
{
    calls = 0; os_errno = 0; answer = 0x10000;
    assert(os_mmap(0, 4096, PROT_READ, flags, fd, offset) == MAP_FAILED);
    assert(os_errno == error && calls == 0);
}

int main(void)
{
    refused(MAP_PRIVATE, 3, 0, EOPNOTSUPP);                  /* a file: its bytes would be zeros */
    refused(MAP_SHARED, 3, 0, EOPNOTSUPP);
    refused(MAP_PRIVATE, 3, 4096, EOPNOTSUPP);
    refused(MAP_PRIVATE, -1, 0, EBADF);                  /* neither a file nor anonymous */
    refused(MAP_SHARED | MAP_ANONYMOUS, -1, 0, EOPNOTSUPP); /* a forked child would not see it */
    refused(MAP_PRIVATE | MAP_FIXED | MAP_ANONYMOUS, -1, 0, EOPNOTSUPP);
    refused(MAP_ANONYMOUS, -1, 0, EINVAL);               /* POSIX wants private or shared */
    refused(MAP_PRIVATE | MAP_ANONYMOUS, -1, 4096, EINVAL);

    calls = 0; answer = 0x10000;
    assert(os_mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0) == (void *)0x10000);
    assert(os_mmap(0, 4096, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS, 3, 0) == (void *)0x10000);
    assert(calls == 2);
    answer = -12;
    assert(os_mmap(0, 4096, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0) == MAP_FAILED && os_errno == ENOMEM);
    puts("PASS: mmap gives private memory and refuses the rest");
    return 0;
}
