/*
 * The process functions of the Simple runtime (runtime_process.c) for
 * SimpleOS. That file needs fork, pipes and signals; no system call here runs
 * a child with its output captured, so each call fails the way the runtime
 * reports a child it could not start: empty output, the reason as error text,
 * exit code -1. Compiled with the runtime's headers by port/llvm/sysroot.shs.
 */
#include "runtime.h"
#include <string.h>

static const char reason[] = "SimpleOS cannot run a child process and capture its output";

static SplArray *not_started(void) {
    SplArray *result = rt_array_new(3);
    rt_array_push(result, rt_string_new((const uint8_t *)"", 0));
    rt_array_push(result, rt_string_new((const uint8_t *)reason, sizeof(reason) - 1));
    rt_array_push(result, rt_value_int(-1));
    return result;
}

SplArray *rt_process_run_bounded(const char *cmd, uint64_t cmd_len, SplArray *args,
                                 int64_t timeout_ms, int64_t max_output_bytes) {
    (void)cmd; (void)cmd_len; (void)args; (void)timeout_ms; (void)max_output_bytes;
    return not_started();
}

int64_t rt_process_run_timeout(const char *cmd, uint64_t cmd_len, SplArray *args, int64_t timeout_ms) {
    (void)cmd; (void)cmd_len; (void)args; (void)timeout_ms;
    return (int64_t)(uintptr_t)not_started();
}

SplArray *rt_process_run_with_limits(const char *cmd, uint64_t cmd_len, SplArray *args,
                                     int64_t timeout_ms, int64_t memory_bytes, int64_t cpu_seconds,
                                     int64_t max_fds, int64_t max_procs) {
    (void)cmd; (void)cmd_len; (void)args; (void)timeout_ms;
    (void)memory_bytes; (void)cpu_seconds; (void)max_fds; (void)max_procs;
    return not_started();
}

/* A tuple of two byte arrays and the exit code. */
int64_t rt_process_run_bounded_bytes(const char *cmd, uint64_t cmd_len, SplArray *args,
                                     int64_t timeout_ms, int64_t max_output_bytes) {
    (void)cmd; (void)cmd_len; (void)args; (void)timeout_ms;
    SplArray *error = rt_array_new((int64_t)sizeof(reason));
    for (size_t i = 0; reason[i] != 0 && (max_output_bytes < 0 || (int64_t)i < max_output_bytes); i++)
        rt_array_push(error, rt_value_int((uint8_t)reason[i]));
    int64_t tuple = rt_tuple_new(3);
    rt_tuple_set(tuple, 0, (int64_t)(uintptr_t)rt_array_new(0));
    rt_tuple_set(tuple, 1, (int64_t)(uintptr_t)error);
    rt_tuple_set(tuple, 2, rt_value_int(-1));
    return tuple;
}

/* No child of the runtime exists. */
int64_t rt_process_wait(int64_t pid, int64_t timeout_ms) {
    (void)pid; (void)timeout_ms;
    return -1;
}
