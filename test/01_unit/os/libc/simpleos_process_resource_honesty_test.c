#include <errno.h>
#include <sys/resource.h>
#include <sys/types.h>

int errno = 0; /* the guest has one errno, not one per thread */
static int waitpid_calls = 0;

pid_t simpleos_waitpid(pid_t pid, int *wstatus, int options) {
    (void)wstatus;
    (void)options;
    waitpid_calls++;
    return pid;
}

#define waitpid simpleos_test_waitpid
#define wait simpleos_test_wait
#define wait4 simpleos_test_wait4
#define popen simpleos_test_popen
#define pclose simpleos_test_pclose
#define system simpleos_test_system
#define getrusage simpleos_test_getrusage
#define getrlimit simpleos_test_getrlimit
#define setrlimit simpleos_test_setrlimit
#include "src/os/libc/simpleos_process_wait.c"

/* A caller may read the record although the call failed: it must hold no rubbish. */
static void dirty(void *record, unsigned long size) {
    for (unsigned long i = 0; i < size; i++) ((unsigned char *)record)[i] = 0xa5;
}

static int cleared(const void *record, unsigned long size) {
    for (unsigned long i = 0; i < size; i++) if (((const unsigned char *)record)[i]) return 0;
    return 1;
}

int main(void) {
    struct rusage usage;
    struct rlimit limit = { 1, 1 };

    errno = 0;
    dirty(&usage, sizeof(usage));
    if (simpleos_test_wait4(77, 0, 0, &usage) != (pid_t)-1 || errno != ENOSYS || waitpid_calls != 0) return 1;
    if (!cleared(&usage, sizeof(usage))) return 11;
    if (simpleos_test_wait4(77, 0, 0, 0) != 77 || waitpid_calls != 1) return 2;
    errno = 0;
    dirty(&usage, sizeof(usage));
    if (simpleos_test_getrusage(0, &usage) != -1 || errno != ENOSYS) return 3;
    if (!cleared(&usage, sizeof(usage))) return 13;
    errno = 0;
    dirty(&limit, sizeof(limit));
    if (simpleos_test_getrlimit(RLIMIT_DATA, &limit) != -1 || errno != ENOSYS) return 4;
    if (!cleared(&limit, sizeof(limit))) return 14;
    errno = 0;
    if (simpleos_test_setrlimit(RLIMIT_DATA, &limit) != -1 || errno != ENOSYS) return 5;
    errno = 0;
    if (simpleos_test_setrlimit(-1, &limit) != -1 || errno != EINVAL) return 6;
    return 0;
}
