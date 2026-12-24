/* flockfile, ftrylockfile and funlockfile do nothing. That is right only while a
 * program has one thread. If this fails with 1, pthread_create starts threads:
 * give the three functions a real owner and count, and pthread_self a real answer. */
#include "src/os/libc/simpleos_pthread.c"
int64_t simpleos_syscall(int64_t id, int64_t a, int64_t b, int64_t c, int64_t d, int64_t e)
{ (void)id; (void)a; (void)b; (void)c; (void)d; (void)e; return -ENOSYS; }
static void *thread(void *arg) { return arg; }
int main(void)
{
    pthread_t t = 0;
    FILE stream;                                   /* the runtime takes sizeof(FILE) */
    if (pthread_create(&t, NULL, thread, NULL) != ENOSYS) return 1;
    flockfile(&stream);
    if (ftrylockfile(&stream) != 0) return 2;      /* the same thread may lock twice */
    funlockfile(&stream);
    funlockfile(&stream);
    return 0;
}
