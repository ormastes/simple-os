// Descriptor-relative Linux adapter. A bucket contains just the original file.
// No operation unlinks a file, follows a link, or replaces a destination.
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/openat2.h>
#include <sys/syscall.h>
#include <openssl/sha.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#define STORE ".simple-trash"
#define MASK (STATX_BASIC_STATS | STATX_BTIME | STATX_MNT_ID)

static int root;
static struct statx base;

static int stat_fd(int fd, struct statx *s) {
    return fd >= 0 && statx(fd, "", AT_EMPTY_PATH, MASK, s) == 0 &&
           (s->stx_mask & MASK) == MASK && s->stx_uid == geteuid();
}

static int private_dir(int parent, const char *name) {
    int fd = openat(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct statx s;
    if (!stat_fd(fd, &s) || s.stx_mnt_id != base.stx_mnt_id || (s.stx_mode & 07777) != 0700) {
        if (fd >= 0) close(fd);
        return -1;
    }
    return fd;
}

static int name_ok(const char *s) {
    if (!*s || strlen(s) > NAME_MAX || !strcmp(s, ".") || !strcmp(s, "..") || !strcmp(s, STORE)) return 0;
    for (; *s; ++s)
        if ((unsigned char)*s < 32 || (unsigned char)*s > 126 || strchr("/\\\"", *s)) return 0;
    return 1;
}

static int id_ok(const char *s) {
    return strlen(s) == 64 && strspn(s, "0123456789abcdef") == 64;
}

static int get_file(int dir, const char *name, struct statx *s) {
    if (!name_ok(name)) return -1;
    int fd = openat(dir, name, O_PATH | O_NOFOLLOW | O_CLOEXEC);
    if (!stat_fd(fd, s) || s->stx_mnt_id != base.stx_mnt_id || !S_ISREG(s->stx_mode) ||
        s->stx_nlink != 1 || (s->stx_mode & 07000)) {
        if (fd >= 0) close(fd);
        return -1;
    }
    return fd;
}

// First half binds root, basename and stable file identity. The second adds
// ctime, which changes on rename and is checked only when accepting a preview.
static void token(const struct statx *s, const char *name, char id[65]) {
    unsigned char hash[SHA256_DIGEST_LENGTH];
    char text[768];
    int n = snprintf(text, sizeof text, "%u:%u:%llu:%lld:%u:%llu:%lld:%u:%u:%u:%llu:%lld:%u:%s",
        base.stx_dev_major, base.stx_dev_minor, base.stx_ino, base.stx_btime.tv_sec,
        base.stx_btime.tv_nsec, s->stx_ino, s->stx_btime.tv_sec, s->stx_btime.tv_nsec,
        s->stx_uid, s->stx_mode, s->stx_size, s->stx_mtime.tv_sec, s->stx_mtime.tv_nsec, name);
    SHA256((unsigned char *)text, n, hash);
    for (int i = 0; i < 16; ++i) sprintf(id + i * 2, "%02x", hash[i]);
    n += snprintf(text + n, sizeof text - n, ":%lld:%u", s->stx_ctime.tv_sec, s->stx_ctime.tv_nsec);
    SHA256((unsigned char *)text, n, hash);
    for (int i = 0; i < 16; ++i) sprintf(id + 32 + i * 2, "%02x", hash[i]);
}

static void show(const char *id, const struct statx *s, const char *name) {
    printf("%s %llu %u \"%s\"\n", id, s->stx_size, s->stx_uid, name);
}

static int relocate(int from, int to, const char *name, const char *id, int restoring) {
    struct statx before, after;
    int pinned = get_file(from, name, &before);
    if (pinned < 0) return 3;
    char check[65];
    token(&before, name, check);
    if (strncmp(id, check, restoring ? 32 : 64)) return 4;
    if (renameat2(from, name, to, name, RENAME_NOREPLACE)) return 5;
    int moved = get_file(to, name, &after);
    if (moved >= 0) token(&after, name, check);
    if (moved < 0 || after.stx_ino != before.stx_ino || strncmp(check, id, 32)) {
        // An uncooperative writer raced rename. Never overwrite a new occupant.
        if (renameat2(to, name, from, name, RENAME_NOREPLACE)) return 6;
        if (fsync(from) || fsync(to)) return 6;
        return 4;
    }
    if (fsync(to) || fsync(from)) return 6;
    close(pinned);
    close(moved);
    return 0;
}

static int dot(const char *s) {
    return !strcmp(s, ".") || !strcmp(s, "..");
}

static int inspect_bucket(int store, const char *id, int restoring) {
    int fd = private_dir(store, id);
    DIR *dir = fd < 0 ? NULL : fdopendir(fd);
    if (!dir) return 3;
    char name[NAME_MAX + 1] = "";
    struct dirent *entry;
    errno = 0;
    while ((entry = readdir(dir))) {
        if (dot(entry->d_name)) continue;
        if (*name || !name_ok(entry->d_name)) return 3;
        strcpy(name, entry->d_name);
    }
    if (errno) return 3;
    if (!*name) {
        closedir(dir);
        return restoring ? 3 : 0;
    }
    if (restoring) {
        int rc = relocate(fd, root, name, id, 1);
        if (rc) return rc;
        printf("\"%s\"\n", name);
        // Only the now-empty internal bucket can be removed.
        if (unlinkat(store, id, AT_REMOVEDIR) || fsync(store)) return 6;
    } else {
        struct statx s;
        int file = get_file(fd, name, &s);
        if (file < 0) return 3;
        char check[65];
        token(&s, name, check);
        if (strncmp(check, id, 32)) return 4;
        show(id, &s, name);
        close(file);
    }
    closedir(dir);
    return 0;
}

static int browse(int system_trash);
#include "desktop.h"

static int browse(int system_trash) {
#ifndef WITH_DESKTOP
    if (system_trash) return 9;
#endif
    DIR *dir = fdopendir(root);
    if (!dir) return 3;
    int visited = 0, shown = 0;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) return errno ? 3 : 0;
        if (dot(entry->d_name)) continue;
        if (++visited > 4096) return 8;
        struct statx s;
        int file = get_file(root, entry->d_name, &s);
        if (file < 0) continue;
        if (++shown > 200) return 8;
        char id[65];
#ifdef WITH_DESKTOP
        if (system_trash) desktop_id(&s, entry->d_name, id);
        else
#endif
            token(&s, entry->d_name, id);
        show(id, &s, entry->d_name);
        close(file);
    }
}

int main(int argc, char **argv) {
    int selected = argc >= 4 && !strcmp(argv[1], "--root");
    if (selected) {
        struct open_how how = {.flags = O_RDONLY | O_DIRECTORY | O_CLOEXEC,
                               .resolve = RESOLVE_NO_SYMLINKS};
        root = syscall(SYS_openat2, AT_FDCWD, argv[2], &how, sizeof how);
        argc -= 2;
        argv += 2;
    } else {
        root = open(".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    }
    if (argc < 2 || !stat_fd(root, &base) || (base.stx_mode & 07777) != 0700) return 3;
    if (flock(root, LOCK_EX | LOCK_NB)) return 7;
    if (!strncmp(argv[1], "desktop-", 8)) {
#ifdef WITH_DESKTOP
        // Bind GIO relative paths and original-path comparisons to the
        // already validated, no-follow directory selected by the GUI.
        if (selected && fchdir(root)) return 3;
        return desktop(argc, argv);
#else
        return 9;
#endif
    }
    if (argc == 2 && !strcmp(argv[1], "browse")) return browse(0);
    int moving = !strcmp(argv[1], "move") && argc == 4 && id_ok(argv[3]);
    int listing = !strcmp(argv[1], "list") && argc == 2;
    if (moving || (!strcmp(argv[1], "preview") && argc == 3)) {
        struct statx s;
        if (get_file(root, argv[2], &s) < 0) return 3;
        char id[65];
        token(&s, argv[2], id);
        if (!moving) {
            show(id, &s, argv[2]);
            return 0;
        }
        if (strcmp(id, argv[3])) return 4;
        if (mkdirat(root, STORE, 0700) && errno != EEXIST) return 3;
        if (fsync(root)) return 6;
    }
    int store = private_dir(root, STORE);
    if (store < 0) {
        struct stat st;
        return listing && fstatat(root, STORE, &st, AT_SYMLINK_NOFOLLOW) && errno == ENOENT ? 0 : 3;
    }
    if (moving) {
        const char *id = argv[3];
        if (mkdirat(store, id, 0700) || fsync(store)) return 5;
        int bucket = private_dir(store, id);
        if (bucket < 0) return 3;
        int rc = relocate(root, bucket, argv[2], id, 0);
        if (rc) {
            if (rc != 6) unlinkat(store, id, AT_REMOVEDIR);
            return rc;
        }
        puts(id);
        return 0;
    }
    if (!strcmp(argv[1], "restore") && argc == 3 && id_ok(argv[2]))
        return inspect_bucket(store, argv[2], 1);
    if (!listing) return 2;
    DIR *dir = fdopendir(store);
    if (!dir) return 3;
    struct dirent *entry;
    errno = 0;
    int count = 0;
    while ((entry = readdir(dir))) {
        if (dot(entry->d_name)) continue;
        if (selected && ++count > 200) return 8;
        if (!id_ok(entry->d_name)) return 3;
        int rc = inspect_bucket(store, entry->d_name, 0);
        if (rc) return rc;
        errno = 0;
    }
    return errno ? 3 : 0;
}
