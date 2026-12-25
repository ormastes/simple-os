/* Runs the clock of an arm64 boot runtime inside a Linux process, next to the clock of
 * Linux. Exit 0: right; else the number of the failed step. Judged by arm64_sleep.shs. */
#include <stdint.h>

extern int64_t rt_time_now_unix_micros(void);
extern void rt_thread_sleep(int64_t millis);

static long linux_call(long number, long a, long b)
{
    register long x8 __asm__("x8") = number, x0 __asm__("x0") = a, x1 __asm__("x1") = b;
    __asm__ volatile("svc 0" : "+r"(x0) : "r"(x1), "r"(x8) : "memory");
    return x0;
}

static int64_t linux_micros(void)
{
    int64_t time[2];
    linux_call(113, 1, (long)time);              /* clock_gettime, monotonic */
    return time[0] * 1000000 + time[1] / 1000;
}

static int check(void)
{
    rt_thread_sleep(-1);
    int64_t own = rt_time_now_unix_micros(), host = linux_micros();
    rt_thread_sleep(700);
    own = rt_time_now_unix_micros() - own;
    host = linux_micros() - host;
    if (own < 700000 || own > 770000) return 1;
    if (host < 690000 || host > 770000) return 2;
    return 0;
}

__attribute__((used)) static void run(void) { linux_call(93, check(), 0); }
__attribute__((naked)) void _start(void) { __asm__("bl run"); }
