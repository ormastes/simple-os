/*
 * SimpleOS Libc Shim -- C++ ABI support
 *
 * Provides the minimum C++ runtime symbols needed when linking code
 * compiled with clang++ -fno-exceptions -fno-rtti against this libc:
 *   - __dso_handle, __cxa_atexit, __cxa_finalize, atexit
 *   - __cxa_pure_virtual
 *   - __cxa_guard_acquire/release/abort  (function-local statics)
 *   - operator new / delete (mangled)
 *   - __libc_init_array  (.init_array support)
 *   - __stack_chk_guard / __stack_chk_fail
 *   - __assert_fail
 */

#include "include/stdlib.h"
#include "include/string.h"
#include "include/stdio.h"

/* ====================================================================
 * 1. DSO handle (required by __cxa_atexit)
 * ==================================================================== */

void *__dso_handle = 0;

/* ====================================================================
 * 2. atexit / __cxa_atexit / __cxa_finalize
 * ==================================================================== */

#define MAX_ATEXIT 128

static struct {
    void (*fn)(void *);
    void *arg;
    void *dso;
} _atexit_fns[MAX_ATEXIT];

static int _atexit_count = 0;

int __cxa_atexit(void (*destructor)(void *), void *arg, void *dso_handle) {
    if (_atexit_count >= MAX_ATEXIT) return -1;
    _atexit_fns[_atexit_count].fn  = destructor;
    _atexit_fns[_atexit_count].arg = arg;
    _atexit_fns[_atexit_count].dso = dso_handle;
    _atexit_count++;
    return 0;
}

void __cxa_finalize(void *dso_handle) {
    for (int i = _atexit_count - 1; i >= 0; i--) {
        if (!dso_handle || _atexit_fns[i].dso == dso_handle) {
            if (_atexit_fns[i].fn) {
                void (*fn)(void *) = _atexit_fns[i].fn;
                void *arg = _atexit_fns[i].arg;
                _atexit_fns[i].fn = (void (*)(void *))0;
                fn(arg);
            }
        }
    }
}

int atexit(void (*func)(void)) {
    return __cxa_atexit((void (*)(void *))func, (void *)0, (void *)0);
}

/* ====================================================================
 * 3. Pure virtual call handler
 * ==================================================================== */

void __cxa_pure_virtual(void) {
    /* Pure virtual function called -- abort */
    static const char msg[] = "pure virtual method called\n";
    write(2, msg, sizeof(msg) - 1);
    abort();
}

/* ====================================================================
 * 4. Function-local static guard variables (single-threaded)
 *
 * The guard is a 64-bit value. If the low byte is non-zero, the
 * variable is already initialized. __cxa_guard_acquire returns 1
 * if initialization is needed, 0 if already done.
 * ==================================================================== */

int __cxa_guard_acquire(long long *guard) {
    if (*(char *)guard) return 0; /* already initialized */
    return 1; /* needs initialization */
}

void __cxa_guard_release(long long *guard) {
    *(char *)guard = 1;
}

void __cxa_guard_abort(long long *guard) {
    *(char *)guard = 0;
}

/* ====================================================================
 * 5. operator new / delete (C++ mangled names)
 *
 * _Znwm  = operator new(size_t)
 * _Znam  = operator new[](size_t)
 * _ZdlPv = operator delete(void*)
 * _ZdaPv = operator delete[](void*)
 * _ZdlPvm = operator delete(void*, size_t)
 * _ZdaPvm = operator delete[](void*, size_t)
 * ==================================================================== */

void *_Znwm(unsigned long size) {
    /* C++ [expr.new]: operator new for a size-0 request must still return a
     * non-null, distinct pointer (never fail for size 0). This guest's
     * malloc(0) deliberately returns NULL (see simpleos_malloc.c,
     * valid under C's malloc(0)-may-return-NULL rule), so operator new must
     * bump 0 up to a minimal nonzero request before delegating, or every
     * zero-size `new T[0]`/empty-allocation call spuriously aborts. Root
     * cause of the B1 witness abort — see
     * doc/08_tracking/bug/b1_witness_guest_clang_heap_exhausts_on_real_tu_2026-08-06.md */
    if (size == 0) size = 1;
    void *p = malloc(size);
    if (!p) {
        /* new must not return NULL (no exceptions) */
        fprintf(stderr, "[cxxabi] _Znwm (operator new) abort: malloc(%lu) "
                "returned NULL at simpleos_cxxabi.c:109\n", size);
        abort();
    }
    return p;
}

void *_Znam(unsigned long size) {
    if (size == 0) size = 1;
    void *p = malloc(size);
    if (!p) {
        fprintf(stderr, "[cxxabi] _Znam (operator new[]) abort: malloc(%lu) "
                "returned NULL at simpleos_cxxabi.c:115\n", size);
        abort();
    }
    return p;
}

void _ZdlPv(void *ptr) {
    free(ptr);
}

void _ZdaPv(void *ptr) {
    free(ptr);
}

void _ZdlPvm(void *ptr, unsigned long size) {
    (void)size;
    free(ptr);
}

void _ZdaPvm(void *ptr, unsigned long size) {
    (void)size;
    free(ptr);
}

/* Nothrow forms (_ZnwmRKSt9nothrow_t et al). libc++'s freestanding
 * operator new(size_t, const nothrow_t&) runs an __is_function_overridden
 * check and executes `brk #1` when the throwing operator new resolves
 * OUTSIDE libc++'s __lcxx_override section — which is exactly what happens
 * here, because this archive's strong _Znwm above shadows libc++'s weak
 * default. Providing strong nothrow forms here overrides those weak
 * trapping definitions at link time, so a guest nothrow allocation calls
 * malloc and returns NULL on failure (the nothrow contract) instead of
 * trapping. Observed: in-guest lld died at 0x123e92f0
 * (_ZnwmRKSt9nothrow_t+0x2c, brk #1) in its error-reporting path
 * (run-20260926_102550 / _112856, R4b). */
void *_ZnwmRKSt9nothrow_t(unsigned long size, const void *tag) {
    (void)tag;
    if (size == 0) size = 1;
    return malloc(size);
}

void *_ZnamRKSt9nothrow_t(unsigned long size, const void *tag) {
    (void)tag;
    if (size == 0) size = 1;
    return malloc(size);
}

/* Each result is an ordinary block; every delete is a free(). */
void *simpleos_malloc_aligned(unsigned long align, unsigned long size);

void *_ZnwmSt11align_val_t(unsigned long size, unsigned long align) {
    void *ptr = simpleos_malloc_aligned(align, size == 0 ? 1 : size);
    if (!ptr) _Exit(134);   /* no exceptions here, as in _Znwm */
    return ptr;
}

void *_ZnamSt11align_val_t(unsigned long size, unsigned long align) {
    return _ZnwmSt11align_val_t(size, align);
}

void _ZdlPvSt11align_val_t(void *ptr, unsigned long align) { (void)align; free(ptr); }
void _ZdaPvSt11align_val_t(void *ptr, unsigned long align) { (void)align; free(ptr); }
void _ZdlPvmSt11align_val_t(void *ptr, unsigned long size, unsigned long align) { (void)size; (void)align; free(ptr); }
void _ZdaPvmSt11align_val_t(void *ptr, unsigned long size, unsigned long align) { (void)size; (void)align; free(ptr); }

void *_ZnwmSt11align_val_tRKSt9nothrow_t(unsigned long size, unsigned long align, const void *tag) {
    (void)tag;
    return simpleos_malloc_aligned(align, size == 0 ? 1 : size);
}

void *_ZnamSt11align_val_tRKSt9nothrow_t(unsigned long size, unsigned long align, const void *tag) {
    (void)tag;
    return simpleos_malloc_aligned(align, size == 0 ? 1 : size);
}

void _ZdlPvRKSt9nothrow_t(void *ptr, const void *tag) {
    (void)tag;
    free(ptr);
}

void _ZdaPvRKSt9nothrow_t(void *ptr, const void *tag) {
    (void)tag;
    free(ptr);
}

void _ZdlPvSt11align_val_tRKSt9nothrow_t(void *ptr, unsigned long align, const void *tag) {
    (void)align; (void)tag;
    free(ptr);
}

void _ZdaPvSt11align_val_tRKSt9nothrow_t(void *ptr, unsigned long align, const void *tag) {
    (void)align; (void)tag;
    free(ptr);
}

/* ====================================================================
 * 6. .init_array support -- called from CRT0 startup
 * ==================================================================== */

typedef void (*init_fn)(void);
extern init_fn __init_array_start[] __attribute__((weak));
extern init_fn __init_array_end[]   __attribute__((weak));
extern unsigned long simpleos_entropy_seed_u64(void) __attribute__((weak));
void __libc_init_array(void);

unsigned long __stack_chk_guard = 0;

static unsigned long simpleos_fallback_stack_seed(void) {
    unsigned long seed = (unsigned long)&__stack_chk_guard;
    /* Preserve the historical 64-bit mixer; a 33-bit shift is undefined
     * for the 32-bit unsigned long used by all ELF32 SimpleOS targets.
     * Keep the entropy provider and exported guard at their native ABI width.
     * Pure-Simple twin: simpleos_cxxabi_mix_stack_seed in simpleos_cxxabi.spl. */
    const unsigned int shift = sizeof(unsigned long) > 4 ? 33 : 16;
    seed ^= (unsigned long)&__libc_init_array;
    seed ^= (unsigned long)&simpleos_fallback_stack_seed;
    seed ^= 0x9E3779B9UL;
    seed ^= seed >> shift;
    seed *= 0x85EBCA6BUL;
    seed ^= seed >> shift;
    return seed ? seed : 0xA5A55A5AUL;
}

void __stack_chk_init(void) {
    unsigned long seed = 0;
    if (simpleos_entropy_seed_u64) {
        seed = simpleos_entropy_seed_u64();
    }
    if (!seed) {
        seed = simpleos_fallback_stack_seed();
    }
    __stack_chk_guard = seed;
}

void __libc_init_array(void) {
    __stack_chk_init();
    if (!__init_array_start || !__init_array_end || __init_array_end <= __init_array_start) return;
    size_t count = (size_t)(__init_array_end - __init_array_start);
    for (size_t i = 0; i < count; i++) {
        if (__init_array_start[i]) {
            __init_array_start[i]();
        }
    }
}

/* ====================================================================
 * 7. Stack protection
 * ==================================================================== */

void __stack_chk_fail(void) {
    static const char msg[] = "*** stack smashing detected ***\n";
    write(2, msg, sizeof(msg) - 1);
    abort();
}

/* ====================================================================
 * 8. assert support
 * ==================================================================== */

void __assert_fail(const char *expr, const char *file,
                   unsigned int line, const char *func) {
    fprintf(stderr, "Assertion failed: %s at %s:%u (%s)\n",
            expr, file, line, func ? func : "?");
    abort();
}

/* ====================================================================
 * 9. _Exit -- immediate termination (no atexit, no flushing)
 * ==================================================================== */

extern int64_t simpleos_syscall(int64_t, int64_t, int64_t, int64_t,
                                 int64_t, int64_t);

void _Exit(int status) {
    simpleos_syscall(0, (int64_t)status, 0, 0, 0, 0);
    __builtin_unreachable();
}

void _exit(int status) {
    _Exit(status);
}
