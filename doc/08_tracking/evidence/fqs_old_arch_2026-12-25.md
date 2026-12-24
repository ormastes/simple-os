# SimpleOS without the second copy of the boot sources, 2026-12-25

Host: aarch64 Linux. Specs ran at 40da906f in the interpreter of the Rust seed of ormastes/simple
25680dca932 (sha256 c0c02d58fbd3…). The two kernels were built at a87d4536, before main was merged
and before two test files changed. Stage 2 compiler: from ormastes/simple 52511d7e419
(sha256 e5941fe64de1…), LLVM backend. Boots used QEMU (TCG) with OVMF or AAVMF. No board.

| Bug | Command | Result |
|---|---|---|
| simpleos_old_root_arch_tree_still_built_from | `x86_64_entry_kernel_end` spec | 3/3; its new case fails on a tree that has arch/ |
| same | `baremetal_32bit_call_width_contract` spec | 8/8 |
| same | `launched_program.shs`, x86_64 kernel built by the seed with Cranelift | PASS |
| same | `arm64_image_copy.shs`, arm64 kernel built by Stage 2 | PASS: wrong=0 before=42 after=42 |
