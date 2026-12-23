/*
 * The runtime (src/runtime/runtime_native.c) walks below an open directory
 * with openat, mkdirat, fstatat, renameat and unlinkat, so that no path can be
 * swapped between check and use. The kernel has no call that starts at a
 * descriptor. Relative to a descriptor these functions therefore fail with
 * ENOSYS and make no system call: joining path texts would open that race.
 * With AT_FDCWD or an absolute path they are the plain functions.
 *
 * Run: see simpleos_runtime_needs_spec.spl.
 */
#include <stdint.h>
#include "src/os/libc/include/errno.h"
#include "src/os/libc/include/fcntl.h"
#include "src/os/libc/include/sys/stat.h"
#include "src/os/libc/include/unistd.h"

int errno = 0;
static int calls = 0;
static int64_t last_id, last_a0, last_a2;

int64_t simpleos_syscall(int64_t id, int64_t a0, int64_t a1, int64_t a2,
                         int64_t a3, int64_t a4)
{
    (void)a1; (void)a3; (void)a4;
    calls++;
    last_id = id; last_a0 = a0; last_a2 = a2;
    return id == 30 ? 7 : 0;
}

static int opens = 0, open_flags;
static const char *open_path;
int open(const char *path, int flags, ...)
{
    opens++; open_path = path; open_flags = flags;
    return 7;
}

#include "src/os/libc/simpleos_fs.c"

#define REFUSED(call) (errno = 0, calls = opens = 0, (call) == -1 && errno == ENOSYS && calls == 0 && opens == 0)
#define PASSED_ON(call, id) (errno = 0, calls = 0, (call) == 0 && calls == 1 && last_id == (id))

int main(void)
{
    struct stat st;
    const char *rel = "a", *abs = "/a";

    if (!REFUSED(openat(5, rel, O_RDONLY))) return 1;
    if (!REFUSED(mkdirat(5, rel, 0755))) return 2;
    if (!REFUSED(fstatat(5, rel, &st, AT_SYMLINK_NOFOLLOW))) return 3;
    if (!REFUSED(unlinkat(5, rel, 0))) return 4;
    if (!REFUSED(renameat(5, rel, 5, rel))) return 5;
    if (!REFUSED(renameat(AT_FDCWD, rel, 5, rel))) return 6;
    if (!REFUSED(renameat(5, rel, AT_FDCWD, rel))) return 7;

    if (openat(AT_FDCWD, rel, O_RDWR | O_CREAT, 0600) != 7 || open_path != rel || open_flags != (O_RDWR | O_CREAT)) return 10;
    if (openat(5, abs, O_RDONLY) != 7 || open_path != abs) return 11;
    if (!PASSED_ON(mkdirat(AT_FDCWD, rel, 0700), 35) || last_a2 != 0700) return 12;
    if (!PASSED_ON(fstatat(AT_FDCWD, rel, &st, 0), 34)) return 13;
    if (!PASSED_ON(fstatat(5, abs, &st, AT_SYMLINK_NOFOLLOW), 34)) return 14;
    if (!PASSED_ON(unlinkat(5, abs, 0), 39)) return 15;
    if (!PASSED_ON(unlinkat(AT_FDCWD, rel, AT_REMOVEDIR), 45)) return 16;
    if (!PASSED_ON(renameat(5, abs, AT_FDCWD, rel), 44) || last_a0 != (int64_t)abs || last_a2 != (int64_t)rel) return 17;

    /* A flag nobody honours is an error. */
    errno = 0; calls = 0;
    if (unlinkat(AT_FDCWD, rel, 0x4000) != -1 || errno != EINVAL || calls != 0) return 20;
    errno = 0;
    if (fstatat(AT_FDCWD, rel, &st, 0x4000) != -1 || errno != EINVAL || calls != 0) return 21;
    return 0;
}
