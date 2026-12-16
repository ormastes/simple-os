# SimpleOS M0 Evidence Baseline Report (`thor` / `release/1.0.0`)

**Date:** 2026-12-14 (KST)  
**Baseline Commit:** `3e5ba646867b7edced31b95ff8cae61222f36e8d` (merged with `SOC-W0` `#17275` at `15344bbb3a6`)  
**Host Environment:** `thor` — Linux `aarch64` 14-core Tegra, `XDG_SESSION_TYPE=tty` (headless), `/home/yoon/.local/simpleos-tools/bin/qemu-system-x86_64` (`QEMU 8.2.2`, `accel=tcg` for `x86_64`), `/home/yoon/.local/simpleos-tools/root/usr/share/OVMF/OVMF_{CODE,VARS}_4M.fd`, LLVM `23` (`/usr/lib/llvm-23/bin`).

---

## 1. Reproducible M0 Probes Executed on `thor`

| Probe / Spec | Command / Runner | Observed Result | Exact Classification & Root Cause |
|---|---|---|---|
| **Production WM Fullscreen Wrapper** | `SIMPLE_BIN=.../pinned-ff342f3001e9/.../stage2-admitted/simple sh scripts/check/check-simpleos-x86-64-wm-render-event-evidence.shs` | `STATUS: ERROR simpleos-wm-fullscreen-evidence reason=simple-bin-admission-or-env-abi-failed-20 checked=0` | `ENVIRONMENT_BLOCKED` — `simpleos-admitted-runtime.shs` fail-closed rejects a Stage-2 binary whose `admission.env` belongs to an older snapshot (`pinned-ff342f3001e9`) rather than the current worktree source; no fresh `stage2-admitted/simple` exists for `15344bbb3a6` yet (while `pinned-881ab7ee3342` runs concurrently in the main build lane). |
| **Host Acceptance Contract** | `SIMPLE_LIB=src .../target/bootstrap/simple test test/01_unit/os/compositor/wm_production_acceptance_spec.spl --no-session-daemon` (`P1-seed-interpreter`) | `5 total, 5 passed, 0 failed` (`287ms`) | `PASS` (unit contract fixtures) |
| **WM Behavior Evidence Spec** | `SIMPLE_LIB=src .../target/bootstrap/simple test test/03_system/os/wm/simpleos_wm_behavior_evidence_spec.spl --no-session-daemon` (`P1-seed-interpreter`) | `6 total, 4 passed, 2 failed` (`31,849ms`) | 1. Live guest row fails closed with `BLOCKED[REQ-017-LIVE-GUEST]: wrapper exit=2` (expected without admitted snapshot binary).<br>2. Host fixture `"should keep focus order..."` (`simpleos_wm_behavior_evidence_spec.spl:149`) expects `20u64` after registering 3 windows, whereas `WmService.upsert_owner` (`wm_service_core.spl:596`) keeps `7u64`/`30u64` (`if self.focused_window_id == 0u64`) to prevent background focus-stealing, which is pinned by `wm_service_lifecycle_hardening_spec.spl:108`. |
| **M0 Trace, Long-Run & Provenance Unit Suite** | `SIMPLE_LIB=src .../target/bootstrap/simple test test/01_unit/os/compositor/wm_trace_and_long_run_acceptance_spec.spl --no-session-daemon` (`P1-seed-interpreter`) | `7 total, 7 passed, 0 failed` | Covers 12-stage `WmTraceRing`, `WmLongRunAcceptance` (600+ frames, all consecutive 200-frame windows), `WmQualificationBundle`, 16-row DPI×viewport verifier, and all 17 negative rejections. |
| **Production WM Performance Spec** | `SIMPLE_LIB=src .../target/bootstrap/simple test test/03_system/os/wm/simple_wm_performance_spec.spl --no-session-daemon` (`P1-seed-interpreter`) | `10 total, 3 passed, 7 failed` (`BLOCKED[NFR-WM-PERF]`) | 3 negative-control blocks `PASS`; 7 live-binary blocks fail closed `BLOCKED[NFR-WM-PERF]` because `SIMPLE_PRODUCTION_HOST_WM_BIN` / `SIMPLEOS_ADMITTED_QEMU_RUNNER` are absent on headless `thor` and seed execution is truthfully rejected per §3.1 and spec lines 15–17. |
| **Host Vulkan & QEMU Venus Preflight** | `vulkaninfo --summary`; `qemu-system-x86_64 -device help` | `ERROR_INCOMPATIBLE_DRIVER` (`libGLX_nvidia.so.0` on headless `tty`); QEMU `8.2.2` lacks `virtio-gpu-gl` / `venus=true` | `ENVIRONMENT_BLOCKED` for live H1/V1 hardware execution on `thor`. |
