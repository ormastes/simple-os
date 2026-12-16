# x86_64 QEMU Release Lineage, Nonce, and Clean-Source Gap
## Open 2026-09-16 — needs owner triage

Reviewed in the 2026-09-16 bug-ledger normalization pass; no resolution
evidence found in the body. This is bookkeeping, not verification.

**Date:** 2026-08-11  
**Status:** wait-verify
**Acceptance criteria:** AC-4 through AC-7, AC-14

## Diagnostic result

The Linux x86_64 QEMU row now boots through multiboot, mounts its NVMe FAT32
image, enumerates ten real `/SYS/APPS` entries, loads an x86_64 ELF from that
filesystem, executes its mapped entry, captures
`hello from x86_64 filesystem program` from target UART, observes return zero,
and prints `TEST PASSED`. QEMU exits 1 because `isa-debug-exit` encodes the
guest success value as `(value << 1) | 1`; the transcript, rather than ordinary
POSIX zero, is the canonical success classification for this descriptor.

Retained evidence:

```text
/mnt/data/.simple/qemu/artifacts/sosix-qemu/linux/x86_64/20260811T083000Z/serial.log
/mnt/data/.simple/qemu/artifacts/sosix-qemu/linux/x86_64/20260811T083000Z/evidence.env
```

The bring-up also repaired two owner defects: the documented 192 MiB
freestanding heap had drifted to 1 GiB and placed the boot stack outside the
512 MiB guest, and the canonical runner did not convert the emitted ELF64
container to the ELF32 multiboot container required by QEMU `-kernel`.

## Why this is not release PASS

The kernel was cross-built by the Rust bootstrap seed from a shared dirty
worktree, and the transcript lacks the required per-run nonce correlation.
Those facts block release qualification despite complete guest behavior.

## Unblock condition

Deploy an admitted pure-Simple Stage 4 CLI, isolate or clean the intentional
source lane, rebuild the kernel and image, inject a run nonce into media and
serial expectations, and run the canonical x86_64 row once. Retain the exact
source, compiler, kernel, image, QEMU, argv, accelerator, nonce, transcript,
and program receipt identities.

## Ownership

- Owner: x86_64 SimpleOS execution lane
- Final reviewer: independent normal/highest-capability reviewer



---

## Lane disposition 2026-11-13 (p3-misc-b)

Not pursued in this lane: same lineage/nonce/clean-source family; owner lane is the QEMU release-lineage lane, not a Windows seed lane.

## Fix & Host Verification Status (2026-11-29)

Status: wait-verify

- **Code fixes:**
  - `examples/09_embedded/simple_os/arch/x86_64/boot/x86_64_nonce_slot_contract.h`, `baremetal_stubs.c`, and `test/01_unit/os/kernel/arch/x86_64/x86_64_nonce_slot_contract_fixture.c`: added `x86_64_nonce_slot_line_length_with_prefix` and `x86_64_collector_nonce_slot_line_length`, separating `SOSIX_COLLECTOR_RUN_NONCE=` from `SIMPLEOS_QEMU_NONCE=` in `rt_sosix_collector_nonce_echo`.
- **Host verification:** `sh scripts/check/check-x86-64-qemu-nonce-slot.shs`, `sh scripts/check/check-x86-64-collector-nonce.shs`, and `sh scripts/check/check-multiarch-qemu-nonce-lineage-contract.shs` PASS.
- **Pending:** live QEMU execution on host with `qemu-system-x86_64`.

## 2026-12-08 ARM64 Linux verification (A3-V4)

- **Status:** `wait-verify`
- `test/01_unit/qemu/qemu_lineage_and_nonce_spec.spl`: 5/5 PASS (6s, `--mode=interpreter`)
- `sh scripts/check/check-x86-64-qemu-nonce-slot.shs`: PASS
- `sh scripts/check/check-x86-64-collector-nonce.shs`: PASS
- `sh scripts/check/check-multiarch-qemu-nonce-lineage-contract.shs`: PASS
- Pending: live `qemu-system-x86_64` Stage 4 CLI boot with clean-source nonce correlation.
