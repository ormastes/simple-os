/*
 * SimpleOS <fcntl.h> — file control options
 */

#ifndef _SIMPLEOS_FCNTL_H
#define _SIMPLEOS_FCNTL_H

#ifdef __cplusplus
extern "C" {
#endif

#include <sys/types.h>

/* open() flags */
#define O_RDONLY    0x0000
#define O_WRONLY    0x0001
#define O_RDWR      0x0002
#define O_CREAT     0x0040
#define O_EXCL      0x0080
#define O_TRUNC     0x0200
#define O_APPEND    0x0400
#define O_NONBLOCK  0x0800
#define O_CLOEXEC   0x80000
/* The open system call only reaches the FAT32 mount (kernel/ipc/syscall_file.spl
 * _handle_file_open), and FAT32 has no symlinks, so O_NOFOLLOW is vacuously
 * honoured; libc open() strips it so the kernel never sees an unknown bit.
 * NVFS does have symlinks: when open reaches it, the kernel must honour this. */
#define O_NOFOLLOW  0x20000
/* open() refuses this one with ENOTSUP: the kernel would ignore the bit and
 * could open a regular file. */
#define O_DIRECTORY 0x10000

/* The *at functions. The kernel has no call that starts at a directory
 * descriptor, so a relative path below one fails with ENOSYS; AT_FDCWD and
 * absolute paths work like the plain functions. */
#define AT_FDCWD            (-100)
#define AT_SYMLINK_NOFOLLOW 0x100
#define AT_REMOVEDIR        0x200

/* fcntl() commands */
#define F_DUPFD   0
#define F_GETFD   1
#define F_SETFD   2
#define F_GETFL   3
#define F_SETFL   4
#define F_DUPFD_CLOEXEC 1030

/* SimpleOS-private command: stable open-file-description token. */
#define F_SIMPLEOS_GET_OFD 0x534F0001

/* fcntl() flags */
#define FD_CLOEXEC 1

int open(const char *path, int flags, ...);
int openat(int dirfd, const char *path, int flags, ...);
int fcntl(int fd, int cmd, ...);

#ifdef __cplusplus
}
#endif

#endif /* _SIMPLEOS_FCNTL_H */
