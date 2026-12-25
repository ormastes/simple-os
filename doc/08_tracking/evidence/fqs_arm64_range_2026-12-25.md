# arm64: the check of a program's addresses, 2026-12-25

Tested commit: 461f25da28c0a1aedc89923fe402922867af3d7e. Host: Linux aarch64.

| Test | With the change | Without it |
|---|---|---|
| `test/03_system/os/arm64_image_copy/arm64_image_copy.shs` | PASS: code=true data=true past=false kernel=false in_place=false | FAIL: code=false data=false past=false kernel=false in_place=false |
| `test/01_unit/os/kernel/ipc/queue_recv_user_pointer_spec.spl` | 2/2 | not run |
| `test/01_unit/os/kernel/ipc/syscall_spm_cases_spec.spl` | 12/12 | not run |

The first test builds an arm64 kernel with the Stage 2 compiler (LLVM, sha256 e5941fe64de1) and starts it in QEMU by UEFI firmware.
The specs run in the interpreter of the Rust seed (sha256 c0c02d58fbd3). They cover the callers, not the arm64 check itself, which only a kernel has.
No program was started in the arm64 kernel: the test asks the check about the pages of a loaded program. No board was used.
