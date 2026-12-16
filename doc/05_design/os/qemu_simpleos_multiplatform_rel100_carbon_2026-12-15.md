# Detail Design — QEMU, SimpleOS, RV64/RV32, BSD & Multi-Platform Resolution (`release/1.0.0`)

**Date:** 2026-12-15 (KST)  
**Baseline:** `origin/release/1.0.0` @ `0c3f0bba993f420374df6da4b365abd121a4f8f3`

---

## 1. Wave `QMP-W1` Minimal Root Fix Specifications

### 1.1 ARM64 EL0 PID-Keyed Handoffs & Nested EL1 Resume Frame (`comment_cheat_absent_capabilities_2026-08-10`)
- **`examples/09_embedded/simple_os/arch/arm64/boot/crt0.S`**:
  - Export `.global arm64_enter_user_virtual` and `.global arm64_user_exit_resume`.
  - Push 128-byte EL1 resume frame onto `sp_el1` saving `x19..x30`, `ttbr0_el1`, `sctlr_el1`, `tcr_el1`, `mair_el1`, and prior active `arm64_active_resume_sp` (stack-chained for nested calls), configure `elr_el1`/`spsr_el1`/`sp_el0`, write target `ttbr0_el1`, and `eret`.
  - In `_lower_el_aarch64_sync_handler`, dispatch `id == 0` (`cbz x9, .Llower_el_user_exit` -> `b arm64_user_exit_resume`) recovering status in `x0`, restoring `ttbr0_el1`/system regs and `x19..x30`, popping the 128-byte frame, and returning to the EL1 caller.
- **`examples/09_embedded/simple_os/arch/arm64/boot/baremetal_stubs.c` & `src/os/kernel/arch/arm64/user_entry.spl`**:
  - Define `ARM64_USER_ENTRY_FRAME_BYTES 128` and `ARM64_LOWER_EL_FRAME_BYTES 272`; map EL1 stack pages covering `128 + 272` bytes in `arm64_preflight_recorded_user_handoff`.
  - Implement PID-indexed handoff array `arm64_handoff_slots[64]` (`rt_arm64_record_user_handoff_for_pid`, `rt_arm64_probe_recorded_user_handoff_for_pid`, `rt_arm64_enter_recorded_user_live_for_pid`) alongside backward-compatible single-PID wrappers.
  - Add `probe_recorded_arm64_user_handoff_for_pid` and `enter_recorded_arm64_user_handoff_for_pid` in `user_entry.spl` with active nesting depth tracking; update `arm64_fs_exec_spawn.spl` and `fs_exec_entry.spl` to log `[arm64-user] kernel-resumed exit={handoff_rc}`.

### 1.2 Freestanding `rt_mmio_write8` & EFI Boot Harness (`baremetal_i686_no_real_firmware_boot_lane_2026-11-16`)
- **`src/lib/nogc_async_mut_noalloc/baremetal/freestanding/crt0_{x86_64,i686,aarch64,arm32,riscv64,riscv32}.S`**:
  - Export `.globl rt_mmio_write8`.
  - When `addr == 0` (used by `fw_xc/main.spl` serial output), wait TX ready and write low byte of `value` to UART (`0x3f8` on x86_64/i686, `0x09000000` PL011 on aarch64, `bm_putc` on arm32/riscv32/riscv64); otherwise perform 8-bit MMIO store to `addr`.
  - On 32-bit targets (`i686`, `arm32`, `riscv32`), decode `i64 addr, i64 value` per two-word 64-bit register/stack ABI (`12(%esp)` for `i686` `value` lo; `r2` for `arm32`; `a2` for `riscv32`).
- **`scripts/check/check-baremetal-efi-boot.shs`**:
  - Gate `lld-link` in `need_tools` on `[ "$linker" = lld ]`.
  - Respect `${BM_EXPECT:-...}` in expected serial transcript check and check `/home/yoon/.local/simpleos-tools/root/usr/share/OVMF/OVMF_{CODE,VARS}_4M.fd` as fallback firmware discovery paths.

### 1.3 RV64 Legacy Execution Policy (`sosix_qemu_matrix_remaining_owners_2026-08-14`)
- **`src/os/kernel/loader/riscv64_authenticated_media_policy.spl` & `examples/09_embedded/simple_os/arch/riscv64/smoke_entry.spl`**:
  - Export `pub fn rv64_legacy_fs_exec_disabled_v1() -> bool: true`; import and invoke it in `smoke_entry.spl` so both unauthenticated denial (`RV64_LEGACY_FSEXEC_DISABLED reason=missing-loader-authority-token`) and authenticated completion (`FS_PROGRAM_END rc=37 reaped=true`) remain consistent with existing check scripts.

## 2. Wave `QMP-W2` & `QMP-W3` Verification & Tracking Artifacts

- **`doc/09_report/evidence/qemu_rel100_20261215/thor_execution_receipts.sdn`**:
  - Records every Wave `QMP-W1`/`QMP-W2` command, host/target triple, `accel` (`tcg`/`native`), compiler `sha256`, firmware/image paths, exit code, wall duration, peak RSS (via `/usr/bin/time -v`), and verdict (`PASS`, `FAIL`, `ENVIRONMENT_BLOCKED`).
- **`doc/08_tracking/{bug/db/*.sdn,todo/todo_db.sdn}`**:
  - Updated in Wave `QMP-W3` respecting blank-line SDN separators, frozen base table widths, valid 18-family `component_id` + 16-value `work_kind` + `scope_selectors`, `check-bug-close-evidence.shs`, `check-open-bug-todos.shs`, and post-rebase `.csm` `xxh3` resealing.
