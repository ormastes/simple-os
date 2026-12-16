# Architecture — QEMU, SimpleOS, RV64/RV32, BSD & Multi-Platform Resolution (`release/1.0.0`)

**Date:** 2026-12-15 (KST)  
**Baseline:** `origin/release/1.0.0` @ `0c3f0bba993f420374df6da4b365abd121a4f8f3`  
**Carbon Replan:** [qemu_simpleos_riscv_bsd_multiplatform_carbon_review_replan_2026-12-15.md](../../03_plan/release/1.0.0/qemu_simpleos_riscv_bsd_multiplatform_carbon_review_replan_2026-12-15.md)

---

## 1. Cross-Architecture Firmware, Kernel & Verification Boundary Architecture

Kernel, loader, and baremetal runtime paths adhere to single-owner ABI v1 interfaces (`duplicate_owner_spec.spl` bans `*_v2.spl` under `src/os/`, and `one_app_host_interface_rule.md` keeps host OS abstractions unified):

```text
Host Toolchain (thor: aarch64-linux-gnu)
  ├── Stage-3 LLVM CLI (bin/simple, ffd2e4361888) ─► ELF / PE-COFF Objects (--backend llvm)
  ├── Cross-Tools (/usr/lib/llvm-23/bin, simpleos-tools/bin) ─► crt0_*.S + LLD + OpenSBI / EFI ESP
  └── Diagnostic Seed Runner (bin/local/simple) ─► Host Unit/Contract SSpec Only (Never Guest/Stage-4 Credit)
        │
        ├──► x86-64 Real Firmware: OVMF_CODE_4M.fd + disposable OVMF_VARS_4M.fd ─► PE BOOTX64.EFI ─► qemu-system-x86_64 (tcg)
        ├──► AArch64 Real Firmware: AAVMF_CODE.fd + disposable AAVMF_VARS.fd ─► Limine/EFI BOOTAA64.EFI ─► qemu-system-aarch64
        │       └── ARM64 EL0 Handoff: user_entry.spl -> PID table (baremetal_stubs.c) -> 128B nested EL1 frame (crt0.S)
        ├──► RV64 / RV32 Baremetal & Firmware: fw_rv64 / fw_rv32 / fw_xc (.nandram + crt0) ─► qemu-system-riscv{64,32} (tcg)
        └──► Tracking v2 Control Plane: bugs_shard.sdn (.csm) + todo_db.sdn (.csm) + thor_execution_receipts.sdn
```

## 2. ABI & Boundary Contracts Preserved Across Waves

1. **ARM64 EL0 Concurrent Handoff (`os.kernel.arch.arm64`):** Replaces global single-slot `arm64_recorded_user_*` state with PID-indexed handoff entries (`MAX_TASKS = 64`), maps `ARM64_USER_ENTRY_FRAME_BYTES (128) + ARM64_LOWER_EL_FRAME_BYTES (272)` on EL1 stack pages, and unwinds `svc #0` user exit via `arm64_user_exit_resume` instead of halting QEMU.
2. **Freestanding Baremetal `crt0` ABI (`std.baremetal.freestanding`):** Supplies `rt_mmio_write8(addr: i64, value: i64)` per architecture matching C/Simple ABI (`SysV` x86-64, `cdecl` two-word `i64` i686, `AAPCS64` aarch64, `AAPCS` two-word `i64` arm32, `LP64` riscv64, `ILP32` two-word `i64` riscv32), dispatching `addr == 0` to `bm_putc`/UART.
3. **RV64 Authenticated Media Gate (`os.kernel.loader`):** Restores `rv64_legacy_fs_exec_disabled_v1()` as canonical single owner for unauthenticated legacy denial (`RV64_LEGACY_FSEXEC_DISABLED reason=missing-loader-authority-token`) alongside the authenticated execution branch (`FS_PROGRAM_END rc=37`).
4. **Tracking v2 & Seal Authority (`doc/08_tracking/`):** Preserves frozen table widths (`bugs=10`, `todos=11`), isolates v2 classification/selector/acceptance/receipt/blocker records into side tables, and re-computes `.csm` `xxh3` seals post-rebase.
