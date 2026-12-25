/* A riscv64 kernel that sleeps 700 ms. Judged by rv64_sleep.shs. */
#include <stdint.h>

extern void rv64_console_putc(char);
extern int64_t rt_time_now_unix_micros(void);
extern void rt_thread_sleep(int64_t millis);

int64_t spl_start(void)
{
    rt_thread_sleep(-1);                         /* returns at once */
    int64_t start = rt_time_now_unix_micros();
    rt_thread_sleep(700);
    int64_t took = rt_time_now_unix_micros() - start;
    char digits[24];
    int n = 0;
    do { digits[n++] = (char)('0' + took % 10); took /= 10; } while (took > 0);
    for (const char *p = "[clock] slept "; *p; p++) rv64_console_putc(*p);
    while (n > 0) rv64_console_putc(digits[--n]);
    rv64_console_putc('.'); rv64_console_putc('\r'); rv64_console_putc('\n');
    return 0;
}
