// Linux metadata adapter. Never open file contents or follow child symlinks.
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <linux/openat2.h>
#include <stdio.h>
#include <signal.h>
#include <sys/prctl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

enum { MAX_ENTRIES = 1000000, MAX_DEPTH = 64, SLOTS = 1 << 21 };
static uint64_t seen[SLOTS];
static uint64_t entries, files, duplicates, skipped, logical, allocated;
static uint64_t largest;
static char relative[4096], largest_path[4096];

static int remember(uint64_t ino) {
    // One mount only. Bound probe work even on adversarial inode distributions.
    if (!ino) return -1;
    size_t slot = (ino * UINT64_C(11400714819323198485)) >> (64 - 21);
    for (int i = 0; i < 256; i++, slot = (slot + 1) % SLOTS) {
        if (seen[slot] == ino) return 0;
        if (!seen[slot]) {
            seen[slot] = ino;
            return 1;
        }
    }
    return -1;
}

static int walk(int fd, unsigned depth, size_t prefix) {
    DIR *dir = fdopendir(fd);
    if (!dir) { close(fd); return 3; }
    int status = 0;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            if (errno) status = 3;
            break;
        }
        const char *name = entry->d_name;
        if (!strcmp(name, ".") || !strcmp(name, "..")) continue;
        if (++entries > MAX_ENTRIES) { status = 4; break; }
        struct open_how how = {
            .flags = O_PATH | O_NOFOLLOW | O_CLOEXEC,
            .resolve = RESOLVE_BENEATH | RESOLVE_NO_XDEV | RESOLVE_NO_SYMLINKS
        };
        int obj = syscall(SYS_openat2, fd, name, &how, sizeof how);
        if (obj < 0) {
            if (errno == EXDEV) { skipped++; continue; }
            status = errno == ENOSYS ? 5 : 3;
            break;
        }
        struct stat meta;
        if (fstat(obj, &meta)) { close(obj); status = 3; break; }
        int n = snprintf(relative + prefix, sizeof relative - prefix,
                         "%s%s", prefix ? "/" : "", name);
        if (n < 0 || (size_t)n >= sizeof relative - prefix) {
            close(obj); status = 4; break;
        }
        if (S_ISDIR(meta.st_mode)) {
            if (depth >= MAX_DEPTH) { close(obj); status = 4; break; }
            int child = openat(obj, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
            close(obj);
            if (child < 0) { status = 3; break; }
            status = walk(child, depth + 1, prefix + n);
            if (status) break;
            continue;
        }
        close(obj);
        if (!S_ISREG(meta.st_mode)) { skipped++; continue; }
        if (meta.st_nlink > 1) {
            int fresh = remember(meta.st_ino);
            if (fresh < 0) { status = 4; break; }
            if (!fresh) { duplicates++; continue; }
        }
        uint64_t bytes;
        if (meta.st_size < 0 || meta.st_blocks < 0 ||
            __builtin_mul_overflow((uint64_t)meta.st_blocks, 512u, &bytes) ||
            __builtin_add_overflow(allocated, bytes, &allocated) ||
            __builtin_add_overflow(logical, (uint64_t)meta.st_size, &logical)) {
            status = 4; break;
        }
        if (!files++ || bytes > largest) {
            largest = bytes;
            strcpy(largest_path, relative);
        }
    }
    closedir(dir);
    return status;
}

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    pid_t parent = getppid();
    if (prctl(PR_SET_PDEATHSIG, SIGTERM) || parent != getppid()) return 3;
    struct open_how how = {
        .flags = O_DIRECTORY | O_RDONLY | O_CLOEXEC,
        .resolve = RESOLVE_NO_SYMLINKS
    };
    int root = syscall(SYS_openat2, AT_FDCWD, argv[1], &how, sizeof how);
    if (root < 0) return errno == ENOSYS ? 5 : 3;
    int status = walk(root, 0, 0);
    if (status) return status;
    printf("%" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64
           " %" PRIu64 " %" PRIu64 " ", entries, files, duplicates, skipped,
           logical, allocated, largest);
    // Percent-encode raw filename bytes so terminal controls cannot reach the UI.
    for (unsigned char *p = (unsigned char *)largest_path; *p; p++) {
        if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
            (*p >= '0' && *p <= '9') || strchr("/._~-", *p)) putchar(*p);
        else printf("%%%02X", *p);
    }
    putchar('\n');
    return 0;
}
