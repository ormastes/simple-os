/*
 * SimpleOS <errno.h> — error number definitions
 *
 * Constants match src/os/posix/errno.spl
 */

#ifndef _SIMPLEOS_ERRNO_H
#define _SIMPLEOS_ERRNO_H

#ifdef __cplusplus
extern "C" {
#endif

extern int errno;

#define ESUCCESS     0   /* Success */
#define EPERM        1   /* Operation not permitted */
#define ENOENT       2   /* No such file or directory */
#define ESRCH        3   /* No such process */
#define EINTR        4   /* Interrupted system call */
#define EIO          5   /* I/O error */
#define ENXIO        6   /* No such device or address */
#define E2BIG        7   /* Argument list too long */
#define ENOEXEC      8   /* Exec format error */
#define EBADF        9   /* Bad file descriptor */
#define ECHILD      10   /* No child processes */
#define EAGAIN      11   /* Try again */
#define ENOMEM      12   /* Out of memory */
#define EACCES      13   /* Permission denied */
#define EFAULT      14   /* Bad address */
#define EBUSY       16   /* Device or resource busy */
#define EEXIST      17   /* File exists */
#define EXDEV       18   /* Cross-device link */
#define ENODEV      19   /* No such device */
#define ENOTDIR     20   /* Not a directory */
#define EISDIR      21   /* Is a directory */
#define EINVAL      22   /* Invalid argument */
#define ENFILE      23   /* File table overflow */
#define EMFILE      24   /* Too many open files */
#define ENOTTY      25   /* Not a typewriter */
#define EFBIG       27   /* File too large */
#define ENOSPC      28   /* No space left on device */
#define ESPIPE      29   /* Illegal seek */
#define EROFS       30   /* Read-only file system */
#define EMLINK      31   /* Too many links */
#define EPIPE       32   /* Broken pipe */
#define EDOM        33   /* Math argument out of domain */
#define ERANGE      34   /* Math result not representable */
#define EDEADLK     35   /* Resource deadlock would occur */
#define ENAMETOOLONG 36  /* File name too long */
#define ENOLCK      37   /* No record locks available */
#define ENOSYS      38   /* Function not implemented */
#define EOPNOTSUPP  95   /* Operation not supported (Linux value) */
#define ENOTSUP     EOPNOTSUPP
#define ENOTEMPTY   39   /* Directory not empty */
#define ELOOP       40   /* Too many symbolic links */
#define ENOMSG      42   /* No message of desired type */
#define EILSEQ      84   /* Illegal byte sequence */
#define ERESTART    85   /* Repeat the call; read() and write() do so themselves */
#define EOVERFLOW   75   /* Value too large for defined data type */

/* Network error codes (extended) — numbering matches
 * src/os/kernel/errno.spl so kernel-returned -errno values decode
 * to the same names on the libc side. */
#define EDESTADDRREQ 89  /* Destination address required */
#define EMSGSIZE     90  /* Message too long */
#define EPROTOTYPE   91  /* Protocol wrong type for socket */
#define ENOPROTOOPT  92  /* Protocol not available */
#define EPROTONOSUPPORT 93 /* Protocol not supported */
#define ESOCKTNOSUPPORT 94 /* Socket type not supported */
#define EPFNOSUPPORT 96  /* Protocol family not supported */
#define EAFNOSUPPORT 97  /* Address family not supported by protocol */
#define ENOTSOCK     88  /* Socket operation on non-socket */
#define EADDRINUSE   98  /* Address already in use */
#define EADDRNOTAVAIL 99 /* Cannot assign requested address */
#define ENETDOWN    100  /* Network is down */
#define ENETUNREACH 101  /* Network is unreachable */
#define ENETRESET   102  /* Network dropped connection on reset */
#define ECONNABORTED 103 /* Software caused connection abort */
#define ECONNRESET  104  /* Connection reset by peer */
#define ENOBUFS     105  /* No buffer space available */
#define EISCONN     106  /* Transport endpoint is already connected */
#define ENOTCONN    107  /* Transport endpoint not connected */
#define ESHUTDOWN   108  /* Cannot send after transport endpoint shutdown */
#define ETIMEDOUT   110  /* Connection timed out */
#define ECONNREFUSED 111 /* Connection refused */
#define EHOSTDOWN   112  /* Host is down */
#define EHOSTUNREACH 113 /* No route to host */
#define EALREADY    114  /* Operation already in progress */
#define EINPROGRESS 115  /* Operation now in progress */
#define ESTALE      116  /* Stale file handle (runtime_workspace_storage_v1.c) */

/* Alias */
#define EWOULDBLOCK EAGAIN
/* EINPROGRESS was missing while src/runtime/runtime_native.c:9937 uses it on the
 * non-blocking connect() path ("use of undeclared identifier 'EINPROGRESS'"),
 * blocking the SimpleOS runtime cross-compile. 115 is the Linux value, matching
 * every other number in this header (ENOTCONN 107, ETIMEDOUT 110,
 * ECONNREFUSED 111). */
#define EINPROGRESS 115  /* Operation now in progress */

#ifdef __cplusplus
}
#endif

#endif /* _SIMPLEOS_ERRNO_H */
