#include <stddef.h>
#include <stdint.h>
#include "../../common/baremetal_runtime.h"

extern void *malloc(size_t size);

/* Writes to COM1 directly. The linked kernel's `serial_puts` is the Simple
 * function of that name, which takes a text value: given a C string it prints
 * nothing, so every panic below halted the machine in silence. */
static void fv_panic_write(const char *message)
{
    for (; *message; message++) {
        unsigned char ready = 0;
        for (unsigned spins = 0; !(ready & 0x20) && spins < 1000000u; spins++)
            __asm__ volatile("inb %1, %0" : "=a"(ready) : "Nd"((uint16_t)0x3FD));
        __asm__ volatile("outb %0, %1" : : "a"((unsigned char)*message), "Nd"((uint16_t)0x3F8));
    }
}

__attribute__((noreturn)) static void simpleos_x86_fv_panic(const char *message)
{
    fv_panic_write("[PANIC] freestanding value registry: ");
    fv_panic_write(message);
    fv_panic_write("\r\n");
    for (;;) __asm__ volatile("cli; hlt");
}

#define SIMPLEOS_FV_ALLOC(size) malloc(size)
#define SIMPLEOS_FV_PANIC(message) simpleos_x86_fv_panic(message)
#include "../../common/boot/freestanding_value_registry_impl.h"

/* A self-hosted compiler boxes an i64 with this name; the signature is that of
 * rt_value_int, which keeps an integer that a tag cannot hold in a box. */
RuntimeValue rt_value_int_wide(RuntimeValue value) { return rt_value_int(value); }
