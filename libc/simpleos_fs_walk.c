/* nftw/ftw stubs. fnmatch is a real minimal impl (glob-style * and ?). */
#include <errno.h>
#include <string.h>

#ifndef ENOSYS
#define ENOSYS 38
#endif
#ifndef FNM_NOMATCH
#define FNM_NOMATCH 1
#endif

int nftw(const char *dirpath, int (*fn)(const char *, const void *, int, void *),
         int nopenfd, int flags) {
    (void)dirpath; (void)fn; (void)nopenfd; (void)flags;
    errno = ENOSYS; return -1;
}

int ftw(const char *dirpath, int (*fn)(const char *, const void *, int), int nopenfd) {
    (void)dirpath; (void)fn; (void)nopenfd;
    errno = ENOSYS; return -1;
}

/* flock() lives in simpleos_filelock.c — defining it here too put TWO 'T flock'
 * symbols in libsimpleos_c.a, where -z muldefs makes the winner arbitrary. */

/* Minimal fnmatch: only supports '*' (any run incl empty) and '?' (single char).
 * Iterative two-pointer matching avoids exponential backtracking and stack overflow. */
int fnmatch(const char *pattern, const char *string, int flags) {
    (void)flags;
    if (!pattern || !string) return FNM_NOMATCH;
    const char *p = pattern;
    const char *s = string;
    const char *star = NULL;
    const char *match = NULL;

    while (*s) {
        if (*p == '*') {
            star = p++;
            match = s;
        } else if (*p == '?' || *p == *s) {
            p++;
            s++;
        } else if (star) {
            p = star + 1;
            s = ++match;
        } else {
            return FNM_NOMATCH;
        }
    }
    while (*p == '*') p++;
    return *p ? FNM_NOMATCH : 0;
}
