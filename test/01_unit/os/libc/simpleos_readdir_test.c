/*
 * Directory listing against the kernel's system call 36
 * (kernel/ipc/syscall_file.spl, _handle_file_readdir): path, its length,
 * buffer, size; the answer is the number of names, each ended by a zero byte,
 * or -34 when they do not fit.
 *
 * Run: see simpleos_runtime_needs_spec.spl.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "src/os/libc/include/errno.h"
#include "src/os/libc/include/dirent.h"

int errno = 0;
static int names = 0;           /* entries in /d */
static int fail_next = 0;

int64_t simpleos_syscall(int64_t id, int64_t path, int64_t length, int64_t buffer,
                         int64_t size, int64_t a4)
{
    (void)a4;
    if (id != 36) return -38;
    if (fail_next) { fail_next = 0; return -EIO; }
    if (buffer == 0 || size == 0) return -22;
    if (path < 4096) return -14;
    if (length == 2 && memcmp((void *)path, "/f", 2) == 0) return -20;
    if (length != 2 || memcmp((void *)path, "/d", 2) != 0) return -2;
    int64_t used = 0;
    for (int k = 0; k < names; k++) {
        char name[32];
        int n = 0, v = k;
        name[n++] = 'n';
        do { name[n++] = (char)('0' + v % 10); v /= 10; } while (v);
        name[n++] = 0;
        if (used + n > size) return -34;
        memcpy((char *)buffer + used, name, (size_t)n);
        used += n;
    }
    return names;
}

int open(const char *path, int flags, ...) { (void)path; (void)flags; return -1; }

#include "src/os/libc/simpleos_fs.c"

static int count(DIR *d)
{
    int k = 0;
    for (struct dirent *e; (e = readdir(d)) != NULL; k++) {
        int v = 0, place = 1;
        for (char *p = e->d_name + 1; *p; p++, place *= 10) v += (*p - '0') * place;
        if (e->d_name[0] != 'n' || v != k || e->d_type != DT_UNKNOWN) return -1;
    }
    return k;
}

int main(void)
{
    errno = 0;
    if (opendir("/none") != NULL || errno != ENOENT) return 1;
    if (opendir("/f") != NULL || errno != ENOTDIR) return 2;
    fail_next = 1;                              /* an error is not an empty directory */
    if (opendir("/d") != NULL || errno != EIO) return 8;
    names = 2;
    DIR *kept = opendir("/d");                  /* and trying again works */
    if (!kept || !readdir(kept)) return 9;
    fail_next = 1; errno = 0;
    rewinddir(kept);
    if (errno != EIO || !readdir(kept) || readdir(kept)) return 10;
    closedir(kept);
    int sizes[] = {0, 1, 3, 1000, 50000};
    for (int k = 0; k < 5; k++) {
        names = sizes[k];
        DIR *d = opendir("/d");
        if (!d) return 3;
        errno = 0;
        if (count(d) != names || errno != 0) return 4;
        if (readdir(d) != NULL) return 5;       /* the end stays the end */
        names++;                                /* rewinddir sees the new entry */
        rewinddir(d);
        if (count(d) != names) return 6;
        if (closedir(d) != 0) return 7;
    }
    return 0;
}
