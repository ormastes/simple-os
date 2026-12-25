/* The clock of the 32-bit kernels. Include it after serial_puts and, on x86,
 * inb and outb. Time counts from the start of the counter: it is no calendar time. */
#ifndef BAREMETAL_CLOCK32_H
#define BAREMETAL_CLOCK32_H

/* A 64-bit `/` would call a function of the compiler's library, which is not linked. */
static uint64_t clock32_divide(uint64_t value, uint32_t by, uint32_t *rest)
{
    uint64_t left = 0;
    for (int bit = 0; bit < 64; bit++) {
        left = left << 1 | value >> 63;
        value <<= 1;
        if (left >= by) { left -= by; value |= 1; }
    }
    *rest = (uint32_t)left;
    return value;
}

#if defined(__arm__)
static uint64_t clock32_ticks(void)
{
    uint64_t ticks;
    __asm__ volatile("isb; mrrc p15, 1, %Q0, %R0, c14" : "=r"(ticks));
    return ticks;
}
static uint32_t clock32_measure_khz(void)
{
    uint32_t hz;
    __asm__ volatile("mrc p15, 0, %0, c14, c0, 0" : "=r"(hz));
    return hz / 1000U;
}
#elif defined(__riscv)
#ifndef RT_RISCV_TICKS_PER_MS
#define RT_RISCV_TICKS_PER_MS 10000U             /* QEMU virt; another board has to say its own */
#endif
static uint64_t clock32_ticks(void)
{
    uint32_t high, low, again;
    do {
        __asm__ volatile("rdtimeh %0; rdtime %1; rdtimeh %2" : "=&r"(high), "=&r"(low), "=&r"(again));
    } while (high != again);
    return (uint64_t)high << 32 | low;
}
static uint32_t clock32_measure_khz(void) { return RT_RISCV_TICKS_PER_MS; }
#else
static uint64_t clock32_ticks(void)
{
    uint64_t ticks;
    __asm__ volatile("rdtsc" : "=A"(ticks));
    return ticks;
}
/* Counts the ticks of 10 ms, which channel 2 of the timer chip measures. */
static uint32_t clock32_measure_khz(void)
{
    uint8_t control = inb(0x61);
    outb(0x61, control & 0xFC);                  /* gate shut, no sound */
    outb(0x43, 0xB0);
    outb(0x42, 11932 & 0xFF); outb(0x42, 11932 >> 8);
    uint64_t start = clock32_ticks();
    outb(0x61, (control & 0xFC) | 1);
    uint32_t polls = 0;
    if (inb(0x61) & 0x20) polls = 10000000U;     /* over at once: there is no such chip */
    while (!(inb(0x61) & 0x20) && polls < 10000000U) polls++;
    uint64_t took = clock32_ticks() - start;
    outb(0x61, control);
    uint32_t rest;
    return polls == 10000000U ? 0 : (uint32_t)clock32_divide(took, 10, &rest);
}
#endif

int64_t rt_time_now_unix_micros(void)
{
    static uint32_t khz;
    if (khz == 0) khz = clock32_measure_khz();
    if (khz == 0) {                              /* standing still, it would switch off every limit */
        serial_puts("FATAL: this machine has no clock with a known frequency\r\n");
        for (;;) { }
    }
    uint32_t rest, unused;
    uint64_t millis = clock32_divide(clock32_ticks(), khz, &rest);
    return (int64_t)(millis * 1000 + clock32_divide((uint64_t)rest * 1000, khz, &unused));
}

int64_t rt_time_now_nanos(void) { return rt_time_now_unix_micros() * 1000; }

int64_t rt_time_now_ms(void)
{
    uint32_t rest;
    return (int64_t)clock32_divide((uint64_t)rt_time_now_unix_micros(), 1000, &rest);
}

void rt_thread_sleep(int64_t millis)
{
    if (millis <= 0) return;
    if (millis > 3600000) millis = 3600000;      /* an hour, so that the product fits */
    int64_t start = rt_time_now_unix_micros();
    while (rt_time_now_unix_micros() - start < millis * 1000) { }
}
void rt_sleep_ms(int64_t millis) { rt_thread_sleep(millis); }
int64_t rt_time_now_monotonic_ms(void) { return rt_time_now_ms(); }
#endif
