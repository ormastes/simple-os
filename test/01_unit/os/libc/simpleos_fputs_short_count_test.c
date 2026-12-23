/* A kernel that moves 3 bytes a call: fputs still writes the whole text, and
 * answers EOF, not a length, when the file takes no more. */
#define errno os_errno
#include "src/os/libc/simpleos_libc.c"
int simpleos_epoll_close_if_epoll(int fd) { (void)fd; return -1; }
void simpleos_epoll_on_fd_close(int fd) { (void)fd; }
void simpleos_epoll_on_fd_close_token(int fd, uint64_t token) { (void)fd; (void)token; }
int _fmt_float(char *b, size_t m, double v, char s, int f, int p)
{ (void)b; (void)m; (void)v; (void)s; (void)f; (void)p; return 0; }
static char file[64];
static size_t at, room = sizeof(file);
int64_t simpleos_syscall(int64_t id, int64_t a, int64_t b, int64_t c, int64_t d, int64_t e)
{
    if (id == 0) __builtin_trap();
    if (id != 32) return -ENOSYS;
    size_t n = c < 3 ? (size_t)c : 3;
    if (n > room - at) n = room - at;
    for (size_t i = 0; i < n; i++) file[at++] = ((const char *)(uintptr_t)b)[i];
    return (int64_t)n;
}
int main(void)
{
    struct __simpleos_FILE s = { .fd = 7 };
    if (fputs("0123456789", &s) != 10 || at != 10) return 1;
    for (int i = 0; i < 10; i++) if (file[i] != '0' + i) return 2;
    room = 12;
    if (fputs("abcdef", &s) >= 0) return 3;
    return 0;
}
