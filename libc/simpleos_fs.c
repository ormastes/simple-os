/*
 * SimpleOS Filesystem Operations
 *
 * Implements stat, directory ops, FILE stream I/O, path operations,
 * and miscellaneous POSIX file functions on top of SimpleOS syscalls.
 *
 * Syscall numbers (from src/os/kernel/ipc/syscall.spl):
 *   30  = Open         31  = Read          32  = Write         33  = Close
 *   34  = Stat         35  = Mkdir         36  = Readdir
 *   39  = Unlink       43  = Ftruncate     44  = Rename
 *   45  = Rmdir        46  = Lseek         47  = Getcwd
 *   48  = Chdir        69  = Fcntl
 */

#include "include/stdio.h"
#include "include/sys/stat.h"
#include "include/dirent.h"
#include "include/fcntl.h"
#include "include/errno.h"
#include "include/string.h"
#include "include/stdlib.h"
#include "include/unistd.h"
#include "include/stdarg.h"

/* ====================================================================
 * Syscall interface
 * ==================================================================== */

extern int64_t simpleos_syscall(int64_t id, int64_t a0, int64_t a1,
                                 int64_t a2, int64_t a3, int64_t a4);
extern int errno;

/* ====================================================================
 * FILE struct definition
 *
 * NOT defined here. The single definition lives in
 * include/simpleos_file.h and is shared with simpleos_libc.c, which
 * allocates the stdin/stdout/stderr statics from the SAME layout. Do not
 * add a local definition back — see the header for why.
 * ==================================================================== */

#include "include/simpleos_file.h"

/* ====================================================================
 * 1. stat family
 * ==================================================================== */

int stat(const char *path, struct stat *buf) {
    int64_t r = simpleos_syscall(34, (int64_t)path, (int64_t)strlen(path),
                                  (int64_t)buf, 0, 0);
    if (r < 0) { errno = (int)(-r); return -1; }
    return 0;
}

int fstat(int fd, struct stat *buf) {
    /* arg3=1 selects fd-mode: the arm64 kernel answers from its fd table
     * (real size with a NON-regular mode so LLVM streams the content
     * instead of mmap'ing it — the guest kernel's mmap is anonymous-only;
     * stdio fds 0/1/2 get a zeroed stat). LLVM's MemoryBuffer trusts
     * st_size — a zeroed size makes clang compile an empty translation
     * unit without a read (lane-C1 R5b). */
    int64_t r = simpleos_syscall(34, (int64_t)fd, 0, (int64_t)buf, 1, 0);
    if (r < 0) { errno = (int)(-r); return -1; }
    return 0;
}

int lstat(const char *path, struct stat *buf) {
    /* No symlinks in SimpleOS — fall through to stat */
    return stat(path, buf);
}

/* ====================================================================
 * 2. Directory operations
 * ==================================================================== */

/* The kernel lists a directory by path and answers all names at once: system
 * call 36 takes path, length, buffer and size, and gives the number of names,
 * each ended by a zero byte. The stream is that answer; it holds no
 * descriptor. The kernel gives no types: d_type is DT_UNKNOWN. */
struct _DIR_impl {
    char *names;            /* from malloc */
    char *next;
    size_t buf_size;
    int64_t left;           /* names not handed out yet */
    struct dirent entry;
    char path[];
};

static size_t _dir_bounded_len(const char *s, size_t max) {
    size_t len = 0;
    while (len < max && s[len] != '\0') len++;
    return len;
}

static int _dir_load(struct _DIR_impl *d) {
    for (size_t size = 4096; size <= 16u << 20; size *= 2) {
        char *names = malloc(size);
        if (!names) { errno = ENOMEM; return -1; }
        int64_t r = simpleos_syscall(36, (int64_t)d->path, (int64_t)strlen(d->path),
                                      (int64_t)names, (int64_t)size, 0);
        if (r >= 0) {
            free(d->names);
            d->names = d->next = names;
            d->buf_size = size;
            d->left = r;
            return 0;
        }
        free(names);
        if (r != -ERANGE) { errno = (int)(-r); return -1; }
    }
    errno = ENOMEM;
    return -1;
}

DIR *opendir(const char *name) {
    if (!name) { errno = EFAULT; return NULL; }
    size_t length = strlen(name);
    if (length > (size_t)-1 - sizeof(struct _DIR_impl) - 1) { errno = ENOMEM; return NULL; }
    struct _DIR_impl *d = malloc(sizeof *d + length + 1);
    if (!d) { errno = ENOMEM; return NULL; }
    memset(d, 0, sizeof *d);
    memcpy(d->path, name, length + 1);
    if (_dir_load(d) != 0) { free(d); return NULL; }
    return (DIR *)d;
}

struct dirent *readdir(DIR *dirp) {
    struct _DIR_impl *d = (struct _DIR_impl *)dirp;
    if (!d || d->left <= 0 || !d->names || !d->next) return NULL;
    size_t used = (size_t)(d->next - d->names);
    if (used >= d->buf_size) { errno = EIO; return NULL; }
    size_t rem = d->buf_size - used;
    size_t length = _dir_bounded_len(d->next, rem);
    if (length >= rem) { errno = EIO; return NULL; }
    if (length >= sizeof d->entry.d_name) { errno = ENAMETOOLONG; return NULL; }
    memcpy(d->entry.d_name, d->next, length + 1);
    d->next += length + 1;
    d->left--;
    return &d->entry;
}

int closedir(DIR *dirp) {
    struct _DIR_impl *d = (struct _DIR_impl *)dirp;
    if (!d) { errno = EBADF; return -1; }
    free(d->names);
    free(d);
    return 0;
}

void rewinddir(DIR *dirp) {
    if (!dirp) return;
    /* When the kernel refuses, the stream stays where it is; errno says why. */
    _dir_load((struct _DIR_impl *)dirp);
}

/* ====================================================================
 * 3. FILE stream operations
 * ==================================================================== */

FILE *fopen(const char *path, const char *mode) {
    int flags = 0;

    if (strcmp(mode, "r") == 0 || strcmp(mode, "rb") == 0)
        flags = O_RDONLY;
    else if (strcmp(mode, "w") == 0 || strcmp(mode, "wb") == 0)
        flags = O_WRONLY | O_CREAT | O_TRUNC;
    else if (strcmp(mode, "a") == 0 || strcmp(mode, "ab") == 0)
        flags = O_WRONLY | O_CREAT | O_APPEND;
    else if (strcmp(mode, "r+") == 0 || strcmp(mode, "rb+") == 0 ||
             strcmp(mode, "r+b") == 0)
        flags = O_RDWR;
    else if (strcmp(mode, "w+") == 0 || strcmp(mode, "wb+") == 0 ||
             strcmp(mode, "w+b") == 0)
        flags = O_RDWR | O_CREAT | O_TRUNC;
    else if (strcmp(mode, "a+") == 0 || strcmp(mode, "ab+") == 0 ||
             strcmp(mode, "a+b") == 0)
        flags = O_RDWR | O_CREAT | O_APPEND;
    else {
        errno = EINVAL;
        return NULL;
    }

    int fd = open(path, flags, 0644);
    if (fd < 0) return NULL; /* open() already set errno */

    FILE *fp = (FILE *)malloc(sizeof(struct __simpleos_FILE));
    if (!fp) {
        close(fd);
        errno = ENOMEM;
        return NULL;
    }
    fp->fd    = fd;
    fp->eof   = 0;
    fp->error = 0;
    fp->mode  = flags;
    return fp;
}

/*
 * fdopen — wrap an ALREADY-OPEN fd in a FILE.
 *
 * Unlike fopen this opens nothing; it takes ownership of `fd` for fclose.
 *
 * (Historically this had to live in this TU because simpleos_libc.c declared an
 * incompatible 4-byte FILE. That ODR split is fixed — both TUs now share
 * include/simpleos_file.h — so the placement is no longer load-bearing.)
 */
FILE *fdopen(int fd, const char *mode) {
    if (fd < 0) { errno = EBADF; return NULL; }

    int flags;
    if (strcmp(mode, "r") == 0 || strcmp(mode, "rb") == 0)
        flags = O_RDONLY;
    else if (strcmp(mode, "w") == 0 || strcmp(mode, "wb") == 0)
        flags = O_WRONLY;
    else if (strcmp(mode, "a") == 0 || strcmp(mode, "ab") == 0)
        flags = O_WRONLY | O_APPEND;
    else if (strcmp(mode, "r+") == 0 || strcmp(mode, "rb+") == 0 ||
             strcmp(mode, "r+b") == 0 || strcmp(mode, "w+") == 0 ||
             strcmp(mode, "wb+") == 0 || strcmp(mode, "w+b") == 0)
        flags = O_RDWR;
    else if (strcmp(mode, "a+") == 0 || strcmp(mode, "ab+") == 0 ||
             strcmp(mode, "a+b") == 0)
        flags = O_RDWR | O_APPEND;
    else {
        errno = EINVAL;
        return NULL;
    }

    FILE *fp = (FILE *)malloc(sizeof(struct __simpleos_FILE));
    if (!fp) { errno = ENOMEM; return NULL; }
    fp->fd    = fd;
    fp->eof   = 0;
    fp->error = 0;
    fp->mode  = flags;
    return fp;
}

/* The three standard streams are STATIC objects owned by simpleos_libc.c, not
 * malloc()ed ones. free()ing them would corrupt the allocator, so fclose() and
 * friends must recognise them by identity. */
static int is_std_stream(FILE *fp) {
    return fp == stdin || fp == stdout || fp == stderr;
}

int fclose(FILE *fp) {
    if (!fp) return EOF;
    int fd = fp->fd;
    if (is_std_stream(fp)) {
        /* Close the descriptor but never free the static object; leave it in a
         * defined state so a later use is a clean EBADF, not a use-after-free. */
        fp->fd    = -1;
        fp->eof   = 0;
        fp->error = 0;
    } else {
        free(fp);
    }
    int r = close(fd);
    return r < 0 ? EOF : 0;
}

/* read() and write() move at most 1 MiB in one call: go on until all is moved,
 * the file ends or an error comes. */
size_t fread(void *buf, size_t size, size_t nmemb, FILE *fp) {
    if (!fp || size == 0 || nmemb == 0) return 0;
    if (nmemb > (size_t)-1 / size) {
        fp->error = 1;
        errno = EOVERFLOW;
        return 0;
    }
    size_t total = size * nmemb, done = 0;
    while (done < total) {
        ssize_t r = read(fp->fd, (char *)buf + done, total - done);
        if (r <= 0) {
            if (r == 0) fp->eof = 1;
            else        fp->error = 1;
            break;
        }
        done += (size_t)r;
    }
    return done / size;
}

size_t fwrite(const void *buf, size_t size, size_t nmemb, FILE *fp) {
    if (!fp || size == 0 || nmemb == 0) return 0;
    if (nmemb > (size_t)-1 / size) {
        fp->error = 1;
        errno = EOVERFLOW;
        return 0;
    }
    size_t total = size * nmemb, done = 0;
    while (done < total) {
        ssize_t r = write(fp->fd, (const char *)buf + done, total - done);
        if (r <= 0) {
            fp->error = 1;
            break;
        }
        done += (size_t)r;
    }
    return done / size;
}

int fseek(FILE *fp, long offset, int whence) {
    if (!fp) { errno = EBADF; return -1; }
    off_t r = lseek(fp->fd, (off_t)offset, whence);
    if (r < 0) return -1; /* lseek() already set errno */
    fp->eof = 0;
    return 0;
}

long ftell(FILE *fp) {
    if (!fp) { errno = EBADF; return -1; }
    off_t r = lseek(fp->fd, 0, SEEK_CUR);
    if (r < 0) return -1; /* lseek() already set errno */
    return (long)r;
}

void rewind(FILE *fp) {
    if (fp) {
        fseek(fp, 0, SEEK_SET);
        fp->error = 0;
    }
}

int fflush(FILE *fp) {
    /* No buffering in SimpleOS libc */
    (void)fp;
    return 0;
}

int feof(FILE *fp) {
    return fp ? fp->eof : 0;
}

int ferror(FILE *fp) {
    return fp ? fp->error : 0;
}

void clearerr(FILE *fp) {
    if (fp) {
        fp->eof   = 0;
        fp->error = 0;
    }
}

int fileno(FILE *fp) {
    return fp ? fp->fd : -1;
}

char *fgets(char *s, int n, FILE *fp) {
    if (!fp || n <= 0) return NULL;
    int i = 0;
    while (i < n - 1) {
        char c;
        ssize_t r = read(fp->fd, &c, 1);
        if (r <= 0) {
            if (r == 0 && i == 0) { fp->eof = 1; return NULL; }
            if (r < 0)  { fp->error = 1; if (i == 0) return NULL; }
            break;
        }
        s[i++] = c;
        if (c == '\n') break;
    }
    s[i] = '\0';
    return s;
}

int fgetc(FILE *fp) {
    if (!fp) return EOF;
    unsigned char c;
    ssize_t r = read(fp->fd, &c, 1);
    if (r <= 0) {
        if (r == 0) fp->eof = 1;
        else        fp->error = 1;
        return EOF;
    }
    return (int)c;
}

int getc(FILE *fp) {
    return fgetc(fp);
}

int getchar(void) {
    return fgetc(stdin);
}

int ungetc(int c, FILE *fp) {
    /* No buffer to push back into — not supported */
    (void)fp;
    (void)c;
    errno = ENOSYS;
    return EOF;
}

int putc(int c, FILE *fp) {
    return fputc(c, fp);
}

int putchar(int c) {
    return fputc(c, stdout);
}

/* ====================================================================
 * 4. Path and file management operations
 * ==================================================================== */

int remove(const char *path) {
    int64_t r = simpleos_syscall(39, (int64_t)path, (int64_t)strlen(path),
                                  0, 0, 0); /* Unlink */
    if (r < 0) { errno = (int)(-r); return -1; }
    return 0;
}

int rename(const char *oldpath, const char *newpath) {
    int64_t r = simpleos_syscall(44, (int64_t)oldpath, (int64_t)strlen(oldpath),
                                      (int64_t)newpath, (int64_t)strlen(newpath), 0);
    if (r < 0) { errno = (int)(-r); return -1; }
    return 0;
}

char *getcwd(char *buf, size_t size) {
    int64_t r = simpleos_syscall(47, (int64_t)buf, (int64_t)size, 0, 0, 0);
    if (r < 0) { errno = (int)(-r); return NULL; }
    return buf;
}

int chdir(const char *path) {
    int64_t r = simpleos_syscall(48, (int64_t)path, (int64_t)strlen(path),
                                  0, 0, 0);
    if (r < 0) { errno = (int)(-r); return -1; }
    return 0;
}

int mkdir(const char *path, mode_t mode) {
    int64_t r = simpleos_syscall(35, (int64_t)path, (int64_t)strlen(path),
                                  (int64_t)mode, 0, 0);
    if (r < 0) { errno = (int)(-r); return -1; }
    return 0;
}

int rmdir(const char *path) {
    int64_t r = simpleos_syscall(45, (int64_t)path, (int64_t)strlen(path),
                                  0, 0, 0);
    if (r < 0) { errno = (int)(-r); return -1; }
    return 0;
}

int unlink(const char *path) {
    return remove(path);
}

/* link(): the SimpleOS kernel has no link syscall -- its table
 * (src/os/kernel/ipc/syscall.spl) has unlink (39) and rename (44) only --
 * and its mutable filesystem is FAT32, which cannot represent hard links
 * (stat reports nlink == 1). Fail honestly with ENOSYS and issue no syscall;
 * callers (runtime_native.c staged publish / copy fast path) treat -1 as
 * failure and fall back. Replace with a real syscall if the kernel gains one. */
int link(const char *oldpath, const char *newpath) {
    (void)oldpath;
    (void)newpath;
    errno = ENOSYS;
    return -1;
}

/* The *at functions. The kernel has no call that starts at a directory
 * descriptor. Joining the descriptor's path with `path` would look right and
 * reopen the race these functions exist to close (the runtime keeps a server
 * inside its home with them), so a relative path below a descriptor fails
 * with ENOSYS and nothing is done. */
static int at_is_plain(int dirfd, const char *path) {
    if (dirfd == AT_FDCWD || path[0] == '/') return 1;
    errno = ENOSYS;
    return 0;
}

int openat(int dirfd, const char *path, int flags, ...) {
    int mode = 0;
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = va_arg(ap, int);
        va_end(ap);
    }
    return at_is_plain(dirfd, path) ? open(path, flags, mode) : -1;
}

int mkdirat(int dirfd, const char *path, mode_t mode) {
    return at_is_plain(dirfd, path) ? mkdir(path, mode) : -1;
}

int fstatat(int dirfd, const char *path, struct stat *buf, int flags) {
    if (flags & ~AT_SYMLINK_NOFOLLOW) { errno = EINVAL; return -1; }
    if (!at_is_plain(dirfd, path)) return -1;
    return flags ? lstat(path, buf) : stat(path, buf);
}

int unlinkat(int dirfd, const char *path, int flags) {
    if (flags & ~AT_REMOVEDIR) { errno = EINVAL; return -1; }
    if (!at_is_plain(dirfd, path)) return -1;
    return flags ? rmdir(path) : unlink(path);
}

/* Onto an existing file: exactly what rename() does today. */
int renameat(int olddirfd, const char *oldpath, int newdirfd, const char *newpath) {
    if (!at_is_plain(olddirfd, oldpath) || !at_is_plain(newdirfd, newpath)) return -1;
    return rename(oldpath, newpath);
}

/* mkstemp(): replace the trailing "XXXXXX" and create the file exclusively
 * (O_CREAT|O_EXCL, 0600), retrying on EEXIST. runtime_native.c uses it for
 * process_run stderr capture. The name sequence mixes a per-process counter
 * with the template address; uniqueness is enforced by O_EXCL, not by it. */
int mkstemp(char *tmpl) {
    static const char alphabet[] = "abcdefghijklmnopqrstuvwxyz0123456789";
    static uint64_t seq = 0;
    size_t len = tmpl ? strlen(tmpl) : 0;
    if (len < 6) { errno = EINVAL; return -1; }
    char *x = tmpl + len - 6;
    for (int i = 0; i < 6; i++) {
        if (x[i] != 'X') { errno = EINVAL; return -1; }
    }
    for (int attempt = 0; attempt < 256; attempt++) {
        uint64_t v = (uint64_t)(uintptr_t)tmpl * 2654435761u + (++seq) * 0x9E3779B97F4A7C15ull;
        for (int i = 0; i < 6; i++) {
            x[i] = alphabet[v % 36];
            v /= 36;
        }
        int fd = open(tmpl, O_RDWR | O_CREAT | O_EXCL, 0600);
        if (fd >= 0) return fd;
        if (errno != EEXIST) return -1;
    }
    errno = EEXIST;
    return -1;
}

/* ====================================================================
 * 5. Low-level POSIX file operations
 * ==================================================================== */

off_t lseek(int fd, off_t offset, int whence) {
    int64_t r = simpleos_syscall(46, fd, (int64_t)offset, whence, 0, 0);
    if (r < 0) { errno = (int)(-r); return (off_t)-1; }
    return (off_t)r;
}

int ftruncate(int fd, off_t length) {
    int64_t r = simpleos_syscall(43, fd, (int64_t)length, 0, 0, 0);
    if (r < 0) { errno = (int)(-r); return -1; }
    return 0;
}

int fcntl(int fd, int cmd, ...) {
    int64_t arg = 0;
    if (cmd == F_DUPFD || cmd == F_DUPFD_CLOEXEC ||
        cmd == F_SETFD || cmd == F_SETFL) {
        va_list ap;
        va_start(ap, cmd);
        arg = (int64_t)va_arg(ap, int);
        va_end(ap);
    }

    int64_t r = simpleos_syscall(69, fd, cmd, arg, 0, 0);
    if (r < 0) { errno = (int)(-r); return -1; }
    return (int)r;
}

int access(const char *path, int mode) {
    /* Try stat — if it succeeds the file exists. Mode checks not yet
     * enforced by SimpleOS kernel, so existence is all we verify. */
    (void)mode;
    struct stat st;
    return stat(path, &st);
}

/* ====================================================================
 * 6. Misc stubs
 * ==================================================================== */

int chmod(const char *path, mode_t mode) {
    /* No chmod syscall yet */
    (void)path;
    (void)mode;
    errno = ENOSYS;
    return -1;
}

int fchmod(int fd, mode_t mode) {
    /* No system call for it either. */
    (void)fd;
    (void)mode;
    errno = ENOSYS;
    return -1;
}

int isatty(int fd) {
    /* fd 0/1/2 are the console in SimpleOS */
    return (fd >= 0 && fd <= 2) ? 1 : 0;
}

void perror(const char *s) {
    if (s && *s) {
        size_t len = strlen(s);
        write(2, s, len);
        write(2, ": ", 2);
    }
    /* Minimal error string table */
    const char *msg;
    switch (errno) {
    case 0:       msg = "Success"; break;
    case EPERM:   msg = "Operation not permitted"; break;
    case ENOENT:  msg = "No such file or directory"; break;
    case EIO:     msg = "I/O error"; break;
    case EBADF:   msg = "Bad file descriptor"; break;
    case ENOMEM:  msg = "Out of memory"; break;
    case EACCES:  msg = "Permission denied"; break;
    case EEXIST:  msg = "File exists"; break;
    case ENOTDIR: msg = "Not a directory"; break;
    case EINVAL:  msg = "Invalid argument"; break;
    case ENOSYS:  msg = "Function not implemented"; break;
    case ENOSPC:  msg = "No space left on device"; break;
    default:      msg = "Unknown error"; break;
    }
    write(2, msg, strlen(msg));
    write(2, "\n", 1);
}

FILE *tmpfile(void) {
    errno = ENOSYS;
    return NULL;
}

char *tmpnam(char *s) {
    (void)s;
    errno = ENOSYS;
    return NULL;
}

FILE *freopen(const char *path, const char *mode, FILE *stream) {
    if (!stream) { errno = EBADF; return NULL; }
    if (!mode) { errno = EINVAL; return NULL; }

    /* Parse and validate mode flags BEFORE closing the existing descriptor. */
    int flags = 0;
    if (strcmp(mode, "r") == 0 || strcmp(mode, "rb") == 0)
        flags = O_RDONLY;
    else if (strcmp(mode, "w") == 0 || strcmp(mode, "wb") == 0)
        flags = O_WRONLY | O_CREAT | O_TRUNC;
    else if (strcmp(mode, "a") == 0 || strcmp(mode, "ab") == 0)
        flags = O_WRONLY | O_CREAT | O_APPEND;
    else if (strcmp(mode, "r+") == 0 || strcmp(mode, "rb+") == 0 ||
             strcmp(mode, "r+b") == 0)
        flags = O_RDWR;
    else if (strcmp(mode, "w+") == 0 || strcmp(mode, "wb+") == 0 ||
             strcmp(mode, "w+b") == 0)
        flags = O_RDWR | O_CREAT | O_TRUNC;
    else if (strcmp(mode, "a+") == 0 || strcmp(mode, "ab+") == 0 ||
             strcmp(mode, "a+b") == 0)
        flags = O_RDWR | O_CREAT | O_APPEND;
    else {
        errno = EINVAL;
        return NULL;
    }

    /* Close old fd and leave stream in a clean closed state if open fails. */
    if (stream->fd >= 0) close(stream->fd);
    stream->fd    = -1;
    stream->eof   = 0;
    stream->error = 0;

    int fd = open(path, flags, 0644);
    if (fd < 0) return NULL; /* open() already set errno */

    stream->fd    = fd;
    stream->eof   = 0;
    stream->error = 0;
    stream->mode  = flags;
    return stream;
}
