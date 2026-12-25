/* What compiled code calls when an array index is wrong. The compiler does not use the
 * result: what follows the call would read or write with the wrong index, so this stops.
 * Include it once, after the serial functions. */
#ifndef SIMPLEOS_BAREMETAL_INDEX_STOP_H
#define SIMPLEOS_BAREMETAL_INDEX_STOP_H

#include <stdint.h>

/* First in every path that stops: no handler may run, and no other task, in the middle of
 * the message. */
static void panic_begin(const char *kind)
{
#if defined(__arm__)
    __asm__ volatile("cpsid if");
#elif defined(__aarch64__)
    __asm__ volatile("msr daifset, #15");
#elif defined(__riscv)
    __asm__ volatile("csrci sstatus, 2");
#else
    __asm__ volatile("cli");
#endif
    serial_puts(kind);
}

static __attribute__((noreturn)) void panic_halt(void)
{
    serial_puts("\r\n");
#if defined(__arm__) || defined(__aarch64__) || defined(__riscv)
    for (;;) __asm__ volatile("wfi");
#else
    for (;;) __asm__ volatile("hlt");
#endif
}

static void panic_put_int(int64_t value)
{
#if UINTPTR_MAX > 0xFFFFFFFFU
    serial_put_dec(value);
#else
    if (value == (int32_t)value) { serial_put_dec((int32_t)value); return; }
    serial_put_hex((uint32_t)((uint64_t)value >> 32));
    serial_puts(":");
    serial_put_hex((uint32_t)value);
#endif
}

int64_t __simple_intrinsic_bounds_check(int64_t index, int64_t len)
{
    if (index >= 0 && index < len) return 0;
    panic_begin("[PANIC] index ");
    panic_put_int(index);
    serial_puts(" out of range, length ");
    panic_put_int(len);
#if UINTPTR_MAX > 0xFFFFFFFFU
    serial_puts(", read or written before ");
    serial_put_hex((uint64_t)(uintptr_t)__builtin_return_address(0));
#endif
    panic_halt();
}

#endif
