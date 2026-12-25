# 32-bit kernels stop at a function that they lack, 2026-12-25

Tested commit: b8dd2c44e4da3166f19a269a2c0598c9d3b11b5c. Host: Linux aarch64. Compiler: Stage 2 (sha256 e5941fe64de1). Test: `test/01_unit/os/kernel/arch/core_runtime_32bit/run.shs`, QEMU with `-kernel`.

| Target | With the change | Boot files from before it, same test |
|---|---|---|
| arm32 | PASS, 88 checks, 13 stops | FAIL at stop 13: the kernel ran on to its end |
| x86_32 | PASS, 61 checks, 14 stops | FAIL at stop 13: the kernel ran on to its end |
| riscv32 | PASS, 47 checks, 12 stops | not run: no such functions there |

Calls of these functions today: the undefined symbols of all kernel entries in `examples/simple_os/arch/arm32` and `x86_32`, compiled with `native-build --emit-object`, were compared with the list of functions without a body. Nine of 12 entries compile; none calls one. `arm32/os_entry.spl`, `x86_32/os_entry.spl` and `x86_32/wm_host_seam_entry.spl` do not compile, before and after the change. By reading, `arm32/os_entry.spl` does call one while it starts: `kernel/security/sandbox_boot_apply.spl` splits text, which needs `rt_string_split`. So that entry stops there until arm32 has real text functions. `kernel/arch/arm32/boot.spl` uses the same code; it and `kernel/arch/x86_32/boot.spl` are not among the 12 entries.
