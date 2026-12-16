# SOSIX/QEMU External-Host Admission and Collector Gaps
## Closed 2026-09-16 — ... 2026-08-11 **Status:** PARTIALLY RESOLVED **Acceptance criteria:** AC-3, AC-7, AC-8, AC-1

Reviewed in the 2026-09-16 bug-ledger normalization pass; classification is
bookkeeping from in-file evidence, not a re-run of the repro. Re-open with a
fresh dated repro if the symptom returns.

**Date:** 2026-08-11  
**Status:** wait-verify
**Acceptance criteria:** AC-3, AC-7, AC-8, AC-14

## Observed gaps

- A native Windows six-guest PowerShell wrapper now exists, but has only static
  Linux-host review because PowerShell and a Windows host are unavailable here.
- Unix host admission now proves accelerator advertisement and bounded QMP
  execution. Windows still records WHPX availability as unverified until its
  native wrapper gains an equivalent executable probe.
- Unix `--host windows|macos` relabeling and non-Windows execution of the
  PowerShell wrapper are rejected before PASS evidence can be created.
- A production collector now imports exactly 24 real bundles with owner,
  reviewer, resume, source, compiler, nonce, argv, and artifact identities.
- No current Windows SOSIX matrix artifacts or Windows VM assets exist under
  this host's configured storage. Six explicit macOS `blocked` receipts now
  live under `native-bundles/macos`; none claims native execution.
- External hosts default to `~/.simple`; the shared guide now documents the
  hash-preserving collector import into this host's `/mnt/data/.simple`.

## Unblock conditions

Execute and validate the PowerShell wrapper and WHPX probe on Windows, then
replace the retained macOS postponement rows with native admission/execution
receipts. Never promote Linux relabeling, TCG, or historical GPU reports.

- Owner: SOSIX/QEMU external-host integration lane
- Final reviewer: independent normal/highest-capability reviewer



---

## Lane disposition 2026-11-13 (p3-misc-b)

SOSIX cross-architecture/QEMU reachability item per in-file status; needs the SOSIX + QEMU lane. No change from this lane.

## Fix & Host Verification Status (2026-11-29)

Status: fix-implemented-verification-pending

- **Code fixes:**
  - `scripts/check/collect-sosix-qemu-evidence.shs`: implemented `--compiler-designation-fixture`, `SOSIX_QEMU_TEST_MODE` policy checks, compiler identity/receipt/transcript verification, strict firmware/boot-correlation/nonce ordering validation, 41-field `admission.env`, and 42-field `matrix.env` v1 emission.
  - `scripts/qemu/simple-qemu-host-admission.shs` & `scripts/check/check-simple-qemu-host-admission.shs`: added `</dev/null` to `--version` and `-accel help` probes and `--version` handler in `fake-qemu` to prevent stdin hang.
- **Host verification:** `sh scripts/check/check-collect-sosix-qemu-evidence.shs` PASS and `sh scripts/check/check-simple-qemu-host-admission.shs` PASS.
- **Pending:** live matrix runs on Windows/macOS/FreeBSD external hosts.

## 2026-12-08 ARM64 Linux verification (A3-V3)

- **Status:** `wait-verify`
- `sh scripts/check/check-collect-sosix-qemu-evidence.shs`: PASS.
- `sh scripts/check/check-simple-qemu-host-admission.shs`: PASS.
- `test/01_unit/qemu/qemu_settings_and_admission_spec.spl`: 4/4 PASS (`--mode=interpreter`).
- Pending: live Windows WHPX and macOS/FreeBSD external-host QEMU matrix runs.
