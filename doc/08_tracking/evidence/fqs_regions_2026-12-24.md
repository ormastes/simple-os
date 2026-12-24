# SimpleOS arm64 program memory and conditions beside attributes, 2026-12-25

Host: aarch64 Linux. Tested commit: 53d1e65f. Specs ran in the interpreter of the Rust
seed of ormastes/simple 25680dca932 (sha256 c0c02d58fbd3…), beside the library of
ormastes/simple 500414cc547. Stage 2 compiler: built from ormastes/simple 52511d7e419
(sha256 e5941fe64de1…), LLVM backend. Kernels were booted in QEMU (TCG) with OVMF or AAVMF.
No board and no x86_64 host.

| Bug | Command | Result |
|---|---|---|
| simpleos_arm64_program_larger_than_1_mib | `arm64_big_program` spec (UEFI boot of a C kernel), `arm64_hosted_user_address_space` | 1/1, 3/3 |
| simpleos_arm64_start_without_page_allocator_unreliable | the same, and `arm64_image_copy.shs` with a kernel built by Stage 2 | PASS: no wrong byte, the same 42 before and after, the page mapped |
| simpleos_condition_beside_attribute_ignored | `cfg_next_to_function` spec | 1/1 |
| same | `launched_program.shs`, x86_64 kernel built by the seed with Cranelift | PASS: the program reads 4 arguments and ends with status 69 |
| same, 32-bit | `riscv32_core_runtime`, `x86_32_core_runtime`, `riscv32_console_probe_seam`, `riscv32_console_runtime` | 12/12, 8/8, 5/5, 7/7 |

`arm64_user_exit_return_contract`: case 08 failed before this change and passes now; 09, 11 and the ARM file case (a second 12) fail
on main as well.

Not shown: the Stage 2 compiler does not finish the x86_64 kernel (it stops in its MIR phase), the
32-bit kernels were not started, and nothing ran on a board.
