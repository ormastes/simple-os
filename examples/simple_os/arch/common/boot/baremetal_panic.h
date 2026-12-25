/* Functions of boot runtimes that print why the program cannot go on, and halt.
 * Compiled code has no other way to stop: what follows a call of rt_panic, or of
 * __simple_intrinsic_bounds_check with a wrong index, must not run.
 * Include it once, after the serial functions, rt_print_value and the value macros. */
#ifndef SIMPLEOS_BAREMETAL_PANIC_H
#define SIMPLEOS_BAREMETAL_PANIC_H

#include <stdint.h>
#include "baremetal_index_stop.h"

#ifndef SIMPLEOS_PANIC_BOUNDS_ONLY
RuntimeValue rt_native_eq(RuntimeValue a, RuntimeValue b);

#define PANIC_TEXT_MAX 4096

/* A text parameter of a function that the compiler knows: address and length. A caller
 * that passes the length as one 32-bit word leaves the upper half undefined, so a length
 * is never taken as it is. */
__attribute__((noreturn)) void rt_panic(const char *text, int64_t len)
{
    int cut = len < 0 || len > PANIC_TEXT_MAX;
    panic_begin("[PANIC] ");
    rt_print_str(text, cut ? PANIC_TEXT_MAX : len);
    if (cut) serial_puts(" [text cut]");
    panic_halt();
}

__attribute__((noreturn)) void rt_abort(RuntimeValue message)
{
    panic_begin("[ABORT] ");
    rt_print_value(message);
    panic_halt();
}

RuntimeValue rt_assert(RuntimeValue condition)
{
    if (condition != 0 && condition != FALSE_VALUE && !IS_NIL(condition)) return NIL_VALUE;
    panic_begin("[ASSERT] assertion failed");
    panic_halt();
}

/* These two take tagged values: a plain 9 would be read as the handle of an object. No
 * compiled code calls them today. */
RuntimeValue rt_assert_eq(RuntimeValue a, RuntimeValue b)
{
    if (rt_native_eq(a, b)) return NIL_VALUE;
    panic_begin("[ASSERT_EQ] ");
    rt_print_value(a);
    serial_puts(" != ");
    rt_print_value(b);
    panic_halt();
}

RuntimeValue rt_assert_ne(RuntimeValue a, RuntimeValue b)
{
    if (!rt_native_eq(a, b)) return NIL_VALUE;
    panic_begin("[ASSERT_NE] values are equal: ");
    rt_print_value(a);
    panic_halt();
}

#endif /* SIMPLEOS_PANIC_BOUNDS_ONLY */

#endif
