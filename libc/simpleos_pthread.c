/*
 * SimpleOS Libc Shim — POSIX threads (single-threaded stubs)
 *
 * LLVM links against pthread symbols even when built with
 * LLVM_ENABLE_THREADS=OFF. Thread creation and synchronization return
 * ENOSYS until a kernel-owned atomic mutex/futex handoff exists: reporting a
 * no-op lock as acquired would authorize unsynchronized shared-state access.
 *
 * Thread-local storage uses a simple static array — sufficient for a
 * single-threaded environment where only one "thread" exists.
 */

#include "include/pthread.h"
#include "include/errno.h"
#include "include/stdio.h"
#include "include/stdlib.h"
#include "include/string.h"

extern int64_t simpleos_syscall(int64_t, int64_t, int64_t, int64_t,
                                 int64_t, int64_t);

/* ====================================================================
 * 1. Thread creation — not supported yet
 * ==================================================================== */

int pthread_create(pthread_t *thread, const pthread_attr_t *attr,
                   void *(*start_routine)(void *), void *arg) {
    (void)thread; (void)attr; (void)start_routine; (void)arg;
    return ENOSYS;
}

/* A FILE has no lock and no buffer. With pthread_create above refusing, the only
 * thread has every stream. ponytail: before pthread_create may start a thread,
 * pthread_self must tell threads apart (it always answers 1) and FILE needs an
 * owner and a count, because a thread may lock twice.
 * simpleos_stream_locks_test.c fails as soon as pthread_create answers anything else. */
void flockfile(FILE *stream)    { (void)stream; }
int  ftrylockfile(FILE *stream) { (void)stream; return 0; }
void funlockfile(FILE *stream)  { (void)stream; }

int pthread_join(pthread_t thread, void **retval) {
    (void)thread; (void)retval;
    return ENOSYS;
}

int pthread_detach(pthread_t thread) {
    (void)thread;
    return ENOSYS;
}

pthread_t pthread_self(void) { return 1; }

int pthread_equal(pthread_t t1, pthread_t t2) { return t1 == t2; }

/* ====================================================================
 * 2. Mutexes — fail closed until synchronization is real
 * ==================================================================== */

int pthread_mutex_init(pthread_mutex_t *mutex,
                       const pthread_mutexattr_t *attr) {
    (void)attr;
    if (!mutex) return EINVAL;
    return ENOSYS;
}

int pthread_mutex_lock(pthread_mutex_t *mutex)    { return mutex ? ENOSYS : EINVAL; }
int pthread_mutex_trylock(pthread_mutex_t *mutex) { return mutex ? ENOSYS : EINVAL; }
int pthread_mutex_unlock(pthread_mutex_t *mutex)  { return mutex ? ENOSYS : EINVAL; }
int pthread_mutex_destroy(pthread_mutex_t *mutex) { return mutex ? ENOSYS : EINVAL; }

/* ====================================================================
 * 3. Condition variables and condattr — owned by simpleos_pthread_cond.c
 *    (fail-closed ENOSYS, matching the mutexes above). The former
 *    "success" no-ops here duplicated every symbol in libsimpleos_c.a.
 * ==================================================================== */

/* ====================================================================
 * 4. Mutex attributes — stubs
 * ==================================================================== */

int pthread_mutexattr_init(pthread_mutexattr_t *attr)    { (void)attr; return 0; }
int pthread_mutexattr_destroy(pthread_mutexattr_t *attr) { (void)attr; return 0; }

/* ====================================================================
 * 5. Once — simple flag-based implementation
 * ==================================================================== */

int pthread_once(pthread_once_t *once_control, void (*init_routine)(void)) {
    if (!once_control || !init_routine) return EINVAL;
    if (*once_control == 0) {
        *once_control = 1;
        init_routine();
    }
    return 0;
}

/* ====================================================================
 * 6. Thread-local storage — static array (single-threaded)
 * ==================================================================== */

#define MAX_KEYS 64

static void *_tls_values[MAX_KEYS];
static void (*_tls_destructors[MAX_KEYS])(void *);
static int _tls_next_key = 0;

int pthread_key_create(pthread_key_t *key, void (*destructor)(void *)) {
    if (!key) return EINVAL;
    if (_tls_next_key >= MAX_KEYS) return EAGAIN;
    *key = _tls_next_key;
    _tls_destructors[_tls_next_key] = destructor;
    _tls_values[_tls_next_key] = NULL;
    _tls_next_key++;
    return 0;
}

int pthread_key_delete(pthread_key_t key) {
    if (key >= MAX_KEYS) return EINVAL;
    _tls_values[key] = NULL;
    _tls_destructors[key] = NULL;
    return 0;
}

void *pthread_getspecific(pthread_key_t key) {
    if (key >= MAX_KEYS) return NULL;
    return _tls_values[key];
}

int pthread_setspecific(pthread_key_t key, const void *value) {
    if (key >= MAX_KEYS) return EINVAL;
    _tls_values[key] = (void *)value;
    return 0;
}

/* ====================================================================
 * 7. Thread attributes — stubs
 * ==================================================================== */

int pthread_attr_init(pthread_attr_t *attr)    { return attr ? ENOSYS : EINVAL; }
int pthread_attr_destroy(pthread_attr_t *attr) { return attr ? ENOSYS : EINVAL; }

int pthread_attr_setdetachstate(pthread_attr_t *attr, int state) {
    (void)state;
    return attr ? ENOSYS : EINVAL;
}

int pthread_attr_getdetachstate(const pthread_attr_t *attr, int *state) {
    if (!attr || !state) return EINVAL;
    return ENOSYS;
}

int pthread_attr_setstacksize(pthread_attr_t *attr, size_t size) {
    (void)size;
    return attr ? ENOSYS : EINVAL;
}
