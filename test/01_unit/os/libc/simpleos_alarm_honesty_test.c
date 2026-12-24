/* No signal can be sent later: alarm must not look as if it had set one. */
#include <stdint.h>
int errno = 0;
static int calls;
int64_t simpleos_syscall(int64_t n, int64_t a, int64_t b, int64_t c, int64_t d, int64_t e)
{ (void)n; (void)a; (void)b; (void)c; (void)d; (void)e; calls++; return 0; }
#define alarm simpleos_test_alarm
#define sleep simpleos_test_sleep
#define usleep simpleos_test_usleep
#define _exit simpleos_test_exit
#include "src/os/libc/simpleos_process.c"
int main(void)
{
    if (simpleos_test_alarm(5) != 5 || errno != ENOSYS || calls != 0) return 1;
    errno = 0;
    if (simpleos_test_alarm(0) != 0 || errno != 0) return 2;
    return 0;
}
