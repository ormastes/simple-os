/* kill(), getppid() and fstat() ask the kernel what the kernel reads. */
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/select.h> /* sigset_t for the guest header */
#include "include/signal.h"

int os_errno;
int os_getpid(void) { return 41; }
int os_kill(int pid, int sig);
int os_raise(int sig);
int os_getppid(void);
int os_fstat(int fd, void *st);
int os_stat(const char *path, void *st);

static int64_t calls, number, args[4], answer;
int64_t simpleos_syscall(int64_t n, int64_t a, int64_t b, int64_t c, int64_t d, int64_t e)
{
    (void)e;
    calls++; number = n; args[0] = a; args[1] = b; args[2] = c; args[3] = d;
    return answer;
}

static int failures;
static void check(int ok, const char *what, int value)
{
    if (!ok) { printf("FAIL: %s %d\n", what, value); failures++; }
}

/* The kind kernel call 7 reads for a signal, or -1 for one it cannot express. */
static int kind(int sig)
{
    switch (sig) {
    case SIGTERM: return 0;
    case SIGKILL: return 1;
    case SIGSTOP: return 2;
    case SIGCONT: return 3;
    case SIGINT:  return 4;
    default:      return -1;
    }
}

static void signals(void)
{
    /* Every number signal.h defines is between these, and so are the gaps. */
    for (int sig = -1; sig <= 64; sig++) {
        if (sig == 0) continue;
        calls = 0; os_errno = 0; answer = 0;
        int r = os_kill(7, sig);
        if (kind(sig) < 0) {
            check(r == -1 && os_errno == EINVAL && calls == 0, "refused", sig);
        } else {
            check(r == 0 && calls == 1 && number == 7 && args[0] == 7 && args[1] == kind(sig),
                  "sent", sig);
        }
    }
    calls = 0; answer = 0;
    check(os_kill(7, 0) == 0 && number == 6, "probe", 0);
    answer = -1; os_errno = 0;
    check(os_kill(7, 0) == -1 && os_errno == ESRCH, "probe of no task", 0);
    calls = 0; answer = 0;
    check(os_raise(SIGINT) == 0 && number == 7 && args[0] == 41 && args[1] == 4, "raise", SIGINT);
}

static void parent(void)
{
    calls = 0; answer = 12;
    check(os_getppid() == 12 && calls == 1 && number == 9, "getppid", (int)number);
    answer = 0;
    check(os_getppid() == 0, "getppid of the first task", 0);
    answer = -38;
    check(os_getppid() == 0, "getppid without the call", -38);
}

static void descriptor_stat(void)
{
    char st[128];
    calls = 0; answer = 0;
    check(os_fstat(5, st) == 0 && number == 34 && args[0] == 5 && args[2] == (intptr_t)st && args[3] == 1,
          "fstat", 5);
    check(os_stat("/a", st) == 0 && number == 34 && args[1] == 2 && args[3] == 0, "stat", 0);
    answer = -9; os_errno = 0;
    check(os_fstat(99, st) == -1 && os_errno == EBADF, "fstat of no descriptor", 99);
}

int main(void)
{
    signals();
    parent();
    descriptor_stat();
    if (failures) return 1;
    puts("PASS");
    return 0;
}
