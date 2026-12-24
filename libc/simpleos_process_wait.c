/*
 * SimpleOS process-wait wrappers — waitpid, wait, popen, pclose, system
 *
 * waitpid delegates to the canonical IF-01 syscall wrapper in simpleos_fork.c.
 * popen/pclose/system remain process-composition helpers and fail with ENOSYS
 * until fork/exec/pipe are fully implemented by the kernel.
 */

#include <sys/types.h>
#include <sys/wait.h>
#include <sys/resource.h>
#include <stdio.h>
#include <errno.h>

extern pid_t simpleos_waitpid(pid_t pid, int *wstatus, int options);

pid_t waitpid(pid_t pid, int *wstatus, int options) {
    return simpleos_waitpid(pid, wstatus, options);
}

pid_t wait(int *wstatus) {
    return waitpid((pid_t)-1, wstatus, 0);
}

/* The kernel does not count time or memory of a process. Refuse a request for
 * these figures before a child is collected, or its status would be lost. */
pid_t wait4(pid_t pid, int *wstatus, int options, struct rusage *usage) {
    if (usage) {
        *usage = (struct rusage){0};
        errno = ENOSYS;
        return (pid_t)-1;
    }
    return waitpid(pid, wstatus, options);
}

FILE *popen(const char *command, const char *type) {
    (void)command; (void)type;
    errno = ENOSYS;
    return NULL;
}

int pclose(FILE *stream) {
    (void)stream;
    errno = ECHILD;
    return -1;
}

int system(const char *command) {
    if (!command) return 0;
    errno = ENOSYS;
    return -1;
}

/* Every refusal here clears the record: LLVM reads that of getrusage without
 * asking for the result, and would show what was on the stack. */
int getrusage(int who, struct rusage *usage) {
    (void)who;
    if (usage) *usage = (struct rusage){0};
    errno = ENOSYS;
    return -1;
}

/* No limit is kept or enforced: a caller that sets one must learn that. */
static int no_resource_limits(int resource) {
    int known = resource == RLIMIT_DATA || resource == RLIMIT_STACK || resource == RLIMIT_CORE;
    errno = known ? ENOSYS : EINVAL;
    return -1;
}

int getrlimit(int resource, struct rlimit *rlim) {
    if (rlim) *rlim = (struct rlimit){0};
    return no_resource_limits(resource);
}

int setrlimit(int resource, const struct rlimit *rlim) {
    (void)rlim;
    return no_resource_limits(resource);
}
