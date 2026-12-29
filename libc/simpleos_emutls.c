/*
 * Thread-local variables for x86_64 programs, compiled with -femulated-tls.
 *
 * Native thread-local storage reads %fs, and nothing sets the FS base of a
 * ring-3 program: the first access of the runtime faulted at address -0x40.
 * With emulated storage the compiler calls __emutls_get_address instead.
 *
 * ponytail: one copy per variable, which is exact while pthread_create answers
 * ENOSYS. When the kernel gets threads (or saves an FS base per task), build
 * the runtime with native storage again and delete this file.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* What the compiler emits for each variable (GCC and LLVM agree on it). */
struct emutls_control {
    size_t size;
    size_t align;
    void *object;       /* our storage, NULL before the first use */
    const void *value;  /* initial content, NULL for zero */
};

void *__emutls_get_address(struct emutls_control *c) {
    if (c->object == NULL) {
        size_t align = c->align < sizeof(void *) ? sizeof(void *) : c->align;
        if ((align & (align - 1)) != 0 || c->size > (size_t)-1 - (align - 1)) _Exit(134);
        char *raw = malloc(c->size + align - 1);
        if (raw == NULL) _Exit(134);    /* the caller cannot handle NULL */
        uintptr_t rem = (uintptr_t)raw & (align - 1);
        char *object = raw + (rem ? align - rem : 0);
        if (c->value != NULL) memcpy(object, c->value, c->size);
        else memset(object, 0, c->size);
        c->object = object;
    }
    return c->object;
}
