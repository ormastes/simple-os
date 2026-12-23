/* Functions of 32-bit boot runtimes that print why the program cannot go on, and halt.
 * Compiled code has no other way to stop: what follows a call of rt_panic, or of
 * __simple_intrinsic_bounds_check with a wrong index, must not run.
 * Include it once, after the serial functions, rt_print_value and the value macros. */
#ifndef SIMPLEOS_BAREMETAL_PANIC_H
#define SIMPLEOS_BAREMETAL_PANIC_H

#include <stdint.h>

RuntimeValue rt_native_eq(RuntimeValue a, RuntimeValue b);

static __attribute__((noreturn)) void panic_halt(void)
{
    serial_puts("\r\n");
#if defined(__arm__)
    for (;;) __asm__ volatile("cpsid if\n\twfi");
#else
    for (;;) __asm__ volatile("cli; hlt");
#endif
}

static void panic_put_int(int64_t value)
{
    if (value == (int32_t)value) { serial_put_dec((int32_t)value); return; }
    serial_put_hex((uint32_t)((uint64_t)value >> 32));
    serial_puts(":");
    serial_put_hex((uint32_t)value);
}

/* A text parameter of a function that the compiler knows: address and length. */
__attribute__((noreturn)) void rt_panic(const char *text, int64_t len)
{
    serial_puts("[PANIC] ");
    rt_print_str(text, len);
    panic_halt();
}

int64_t __simple_intrinsic_bounds_check(int64_t index, int64_t len)
{
    if (index >= 0 && index < len) return 0;
    serial_puts("[PANIC] index ");
    panic_put_int(index);
    serial_puts(" out of range, length ");
    panic_put_int(len);
    panic_halt();
}

__attribute__((noreturn)) void rt_abort(RuntimeValue message)
{
    serial_puts("[ABORT] ");
    rt_print_value(message);
    panic_halt();
}

RuntimeValue rt_assert(RuntimeValue condition)
{
    if (condition != 0 && condition != FALSE_VALUE && !IS_NIL(condition)) return NIL_VALUE;
    serial_puts("[ASSERT] assertion failed");
    panic_halt();
}

RuntimeValue rt_assert_eq(RuntimeValue a, RuntimeValue b)
{
    if (rt_native_eq(a, b)) return NIL_VALUE;
    serial_puts("[ASSERT_EQ] ");
    rt_print_value(a);
    serial_puts(" != ");
    rt_print_value(b);
    panic_halt();
}

RuntimeValue rt_assert_ne(RuntimeValue a, RuntimeValue b)
{
    if (!rt_native_eq(a, b)) return NIL_VALUE;
    serial_puts("[ASSERT_NE] values are equal: ");
    rt_print_value(a);
    panic_halt();
}

#endif
