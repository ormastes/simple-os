/* Text output shared by freestanding boot runtimes.
 *
 * Compiled code passes a text to these functions as (address, length), never
 * as a tagged value; the _value functions take tagged values. Error output goes
 * to the same serial port. Include it once, after serial_putchar is declared. */
#ifndef SIMPLEOS_BAREMETAL_PRINT_TEXT_H
#define SIMPLEOS_BAREMETAL_PRINT_TEXT_H

#include <stdint.h>

void rt_print_str(const char *text, int64_t len)
{
    if (!text) return;
    for (int64_t i = 0; i < len; i++) serial_putchar(text[i]);
}

void rt_println_str(const char *text, int64_t len)
{
    rt_print_str(text, len);
    serial_putchar('\r');
    serial_putchar('\n');
}

void rt_eprint_str(const char *text, int64_t len)
{
    rt_print_str(text, len);
}

void rt_eprintln_str(const char *text, int64_t len)
{
    rt_println_str(text, len);
}

#endif
