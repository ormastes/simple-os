/* RV32 direct-M-mode acquisition bridge.
 *
 * The native linker autodiscovers C runtime files from entry.parent()/boot,
 * and SIMPLE_BOOT_MINIMAL admits only baremetal_stubs.c. Reuse the shared
 * freestanding RISC-V runtime so build/os/simpleos_riscv32.elf links the
 * no-alloc boot support code instead of pulling the hosted allocator stack.
 *
 * This translation unit is deliberately only foreign-runtime include glue.
 * RV32 policy, linker-symbol access, and optional firmware selection live in
 * Pure Simple.  Keep this wrapper in the separate foreign ABI denominator
 * until native-build can name the shared runtime source directly.
 *
 * The shared runtime also writes to the serial port (rt_riscv_uart_put, at
 * RT_RISCV_UART_BASE).
 */
/* Both boot.spl and fpga_boot.spl define their own @section(".text.entry")
 * _start; suppress the generic _start -> __simple_entry_start trampoline. */
#define SIMPLE_FREESTANDING_RUNTIME_NO_ENTRY 1
#include "../../riscv64/boot/freestanding_runtime.c"

/* The linker keeps this word outside the BSS-clear span.  Every hart checks
 * in with amoadd.w before hart 0 clears BSS. */
extern volatile unsigned int _smp_online_count;
spl_u64 rt_rv32_smp_online_count(void) {
    return (spl_u64)_smp_online_count;
}

long long rt_rv32_boot_optional_nvme_fw_selftest(void) __attribute__((weak));
long long rt_rv32_boot_optional_nvme_fw_selftest(void) {
    return 0;
}
