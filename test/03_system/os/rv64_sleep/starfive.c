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

void starfive_boot_main(uint64_t hart, uint64_t tree)
{
    (void)hart; (void)tree;
    int64_t start = rt_time_now_unix_micros();
    rt_starfive_delay_ms(1000);
    int64_t took = rt_time_now_unix_micros() - start;
    char digits[24];
    int n = 0;
    do { digits[n++] = (char)('0' + took % 10); took /= 10; } while (took > 0);
    for (const char *p = "[clock] delay "; *p; p++) put(*p);
    while (n > 0) put(digits[--n]);
    put('\r'); put('\n');
}
