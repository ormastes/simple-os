/* The file calls bring in the network's thread code, which needs these five
 * functions of the hosted runtime. The probe runs one task and starts none, so
 * a lock is only counted; a use that needs a second task stops the kernel. */
#include <stdint.h>
extern void serial_puts(const char *);
static int64_t locks;
static volatile int64_t held[64], task = 1;

static void needs_a_second_task(void)
{
    serial_puts("[limit] waits for another task BAD\r\n");
    for (;;) __asm__ volatile("cli; hlt");
}
int64_t spl_mutex_create(void)
{
    if (locks == 63) needs_a_second_task();
    return ++locks;
}
int64_t spl_mutex_lock(int64_t lock)
{
    if (lock < 1 || lock > locks || held[lock]) needs_a_second_task();
    return held[lock] = 1;
}
int64_t spl_mutex_unlock(int64_t lock)
{
    if (lock < 1 || lock > locks || !held[lock]) return 0;
    held[lock] = 0;
    return 1;
}
int64_t spl_thread_current_id(void) { return task; }
void spl_thread_sleep(int64_t millis) { (void)millis; needs_a_second_task(); }
