# x86_32 QEMU Release Lineage, Nonce, and Clean-Source Gap
## Open 2026-09-16 — needs owner triage

Reviewed in the 2026-09-16 bug-ledger normalization pass; no resolution
evidence found in the body. This is bookkeeping, not verification.

**Date:** 2026-08-11  
**Status:** wait-verify
**Acceptance criteria:** AC-4 through AC-7, AC-14

## Diagnostic result

Linux QEMU boots the x86_32 multiboot kernel with a FAT32 initrd, enumerates
ten real `/SYS/APPS` entries, loads an ELF32 program from that filesystem,
executes its mapped entry, captures `hello from x86_32 filesystem program`
from target UART, observes return zero, and prints `TEST PASSED`. QEMU exit 1
is the expected `isa-debug-exit` success encoding.

```text
/mnt/data/.simple/qemu/artifacts/sosix-qemu/linux/x86_32/20260811T090000Z/evidence.env
/mnt/data/.simple/qemu/artifacts/sosix-qemu/linux/x86_32/20260811T090000Z/serial.log
```

The previous lane merely scanned raw initrd bytes and returned synthetic PIDs
through a test `int 0x80` dispatcher. It now parses FAT32 directory and cluster
chains and calls the loaded program entry before emitting the compatibility
execution marker.

## Release blockers and resume

The kernel was cross-built by the Rust bootstrap seed from a shared dirty
worktree, and the serial protocol lacks per-run nonce correlation. Deploy an
admitted pure-Simple Stage 4 CLI, isolate clean source, rebuild kernel/media,
inject the nonce into media and expected output, and run the canonical row
once. Retain all source/compiler/kernel/image/QEMU/argv/nonce identities.

- Owner: x86_32 SimpleOS execution lane
- Final reviewer: independent normal/highest-capability reviewer



---

## Lane disposition 2026-11-13 (p3-misc-b)

Not pursued in this lane: same lineage/nonce/clean-source family; owner lane is the QEMU release-lineage lane, not a Windows seed lane.

---
## 2026-11-13 triage — lane live-p3-l6 (Windows host, seed bin/simple.exe, base f790f7f266e)

Concur: lineage/nonce/clean-source family belongs to the x86_32 QEMU release
lane; the canonical row needs an admitted pure-Simple Stage 4 CLI and clean
isolated sources, which this Windows seed lane cannot produce. No in-lane
change.

## Fix & Host Verification Status (2026-11-29)

Status: wait-verify

- **Code fixes:**
  - `examples/09_embedded/simple_os/arch/x86_32/initrd_fs_exec_probe_entry.spl`: declared `rt_sosix_collector_nonce_echo()` and `rt_qemu_nonce_echo()` and enforced fail-closed collector nonce (before `guest-entry`) and workload nonce (after `guest-entry`).
- **Host verification:** `sh scripts/check/check-sosix-collector-nonce-readers.shs --self-test` and `sh scripts/check/check-multiarch-qemu-nonce-lineage-contract.shs` PASS.
- **Pending:** live QEMU execution on host with `qemu-system-i386`.

## 2026-12-08 ARM64 Linux verification (A3-V4)

- **Status:** `wait-verify`
- `test/01_unit/qemu/qemu_lineage_and_nonce_spec.spl`: 5/5 PASS (6s, `--mode=interpreter`)
- `sh scripts/check/check-multiarch-qemu-nonce-lineage-contract.shs`: PASS
- `sh scripts/check/check-sosix-collector-nonce-readers.shs --self-test`: PASS
- Pending: live `qemu-system-i386` Stage 4 CLI boot with clean-source nonce correlation.
