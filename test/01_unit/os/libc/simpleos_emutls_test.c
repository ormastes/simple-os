/* Variables of a file compiled with -femulated-tls keep their initial values,
 * alignment and contents. See simpleos_runtime_needs_spec.spl for the runner. */
#include <stdint.h>
#include <stdio.h>
#include "src/os/libc/simpleos_emutls.c"

static _Thread_local int counted = 5;
static _Thread_local char zeros[4600];
static _Thread_local _Alignas(64) char wide[3] = "ab";

__attribute__((noinline)) static int bump(void) { return ++counted; }

/* Emulated storage has one copy per variable, so it is right only while a
 * program has one thread. */
int simpleos_pthread_create(void *thread, const void *attr, void *(*start)(void *), void *arg);
static void *start(void *arg) { return arg; }

int main(void)
{
    long thread = 0;
    if (simpleos_pthread_create(&thread, NULL, start, NULL) == 0) {
        fputs("pthread_create works now: thread-local variables need a copy per thread.\n"
              "Set the FS base per task in the kernel, build the runtime without\n"
              "-femulated-tls (port/llvm/sysroot.shs) and delete simpleos_emutls.c.\n", stderr);
        return 9;
    }
    if (bump() != 6 || bump() != 7 || counted != 7) return 1;
    for (int i = 0; i < 4600; i++) if (zeros[i] != 0) return 2;
    zeros[4599] = 9;
    if (zeros[4599] != 9) return 3;
    if (((uintptr_t)wide & 63) != 0 || wide[0] != 'a' || wide[2] != 0) return 4;
    return 0;
}
