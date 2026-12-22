/* Compile-only contract between the 32-bit boot runtimes and compiled code.
 * Compiled code passes u8, u16 and u32 in one 32-bit slot and i64 in two, so a
 * parameter of the wrong width moves every parameter after it. The runtime
 * source under test is BOOT_RUNTIME. */
#include BOOT_RUNTIME

#define SAME_TYPE(function, ...) \
    _Static_assert(__builtin_types_compatible_p(__typeof__(&function), __VA_ARGS__), #function " has another signature")

SAME_TYPE(rt_print_str, void (*)(const char *, int64_t));
SAME_TYPE(rt_println_str, void (*)(const char *, int64_t));

#if defined(__i386__)
SAME_TYPE(rt_port_outb, RuntimeValue (*)(uint32_t, uint32_t));
SAME_TYPE(rt_port_outw, RuntimeValue (*)(uint32_t, uint32_t));
SAME_TYPE(rt_port_outl, RuntimeValue (*)(uint32_t, uint32_t));
SAME_TYPE(rt_x86_32_context_switch, RuntimeValue (*)(uint32_t, uint32_t));
SAME_TYPE(rt_x86_32_trigger_int80,
          RuntimeValue (*)(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t));
/* A build in bootstrap mode reads these results as 64 bits. */
SAME_TYPE(rt_x86_32_tss_init, int64_t (*)(void));
SAME_TYPE(rt_x86_32_tss_bind_task, int64_t (*)(uint32_t, uint32_t));
SAME_TYPE(rt_x86_32_exec_token_install, int64_t (*)(uint32_t, uint32_t, uint32_t));
SAME_TYPE(rt_x86_32_exec_token_cancel, int64_t (*)(uint32_t, uint32_t, uint32_t));
SAME_TYPE(rt_x86_32_exec_token_take_result, int64_t (*)(uint32_t, uint32_t, uint32_t));
SAME_TYPE(rt_x86_32_current_cr3, uint64_t (*)(void));
#elif defined(__arm__)
SAME_TYPE(rt_arm32_context_switch, RuntimeValue (*)(uint32_t, uint32_t));
SAME_TYPE(rt_arm32_exec_stale_reap_selftest, RuntimeValue (*)(uint32_t, uint32_t));
SAME_TYPE(rt_arm32_context_roundtrip_probe, RuntimeValue (*)(uint32_t, uint32_t));
#else
#error "32-bit x86 and arm only"
#endif
