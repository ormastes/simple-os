/* A kernel on the runtime of the StarFive board that measures the board's delay with the
 * board's clock. It prints through OpenSBI: QEMU has another UART. Judged by rv64_sleep.shs. */
#include <stdint.h>

extern int64_t rt_time_now_unix_micros(void);
extern void rt_starfive_delay_ms(uint64_t milliseconds);

static void put(char c)
{
    register long a0 __asm__("a0") = c;
    register long a7 __asm__("a7") = 1;
    __asm__ volatile("ecall" : "+r"(a0) : "r"(a7) : "a1", "memory");
}

static void say(const char *what, int64_t number)
{
    char digits[24];
    int n = 0;
    do { digits[n++] = (char)('0' + number % 10); number /= 10; } while (number > 0);
    while (*what) put(*what++);
    while (n > 0) put(digits[--n]);
    put('.'); put('\r'); put('\n');
}

static uint64_t counter(void) { uint64_t t; __asm__ volatile("rdtime %0" : "=r"(t)); return t; }

void starfive_boot_main(uint64_t hart, uint64_t tree)
{
    (void)hart; (void)tree;
    int64_t start = rt_time_now_unix_micros();
    uint64_t from = counter();
    rt_starfive_delay_ms(1000);
    int64_t counted = (int64_t)(counter() - from);
    say("[clock] delay ", rt_time_now_unix_micros() - start);
    say("[clock] counted ", counted);
}
