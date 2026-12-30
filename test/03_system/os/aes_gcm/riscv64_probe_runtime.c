/* What baremetal_stubs.c of riscv64 lacks for this probe; other riscv64 kernels take
 * these from baremetal_runtime_core.inc.c. The clock is that of the QEMU virt machine. */
#include <stddef.h>
#include <stdint.h>

void *memset(void *to, int value, size_t count) {
    for (size_t i = 0; i < count; i++) ((volatile uint8_t *)to)[i] = (uint8_t)value;
    return to;
}
long long rt_black_box(long long value) {
    __asm__ volatile("" : "+r"(value));
    return value;
}
int64_t rt_time_now_unix_micros(void) {
    uint64_t ticks;
    __asm__ volatile("rdtime %0" : "=r"(ticks));
    return (int64_t)(ticks / 10); /* 10 MHz */
}
