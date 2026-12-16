# Feature Requirements — SimpleOS Completion & Performance Qualification (`release/1.0.0`)

**Date:** 2026-12-14 (KST)  
**Source Plan:** [simpleos_completion_design_perf_qual_plan_2026-12-14.md](../../03_plan/release/1.0.0/simpleos_completion_design_perf_qual_plan_2026-12-14.md)

| REQ ID | Work Package | Normative Requirement | Target Wave |
|---|---|---|---|
| **REQ-SOC-001** | M0 Trace | Preallocated bounded trace ring recording all 12 ingress-to-display stages and invalidating on overflow (`overflow_count > 0`). | `SOC-W1` |
| **REQ-SOC-002** | M0 Acceptance | Long-run acceptance validating `>= 60` discarded warmup frames, `>= 600` distinct presents, nearest-rank percentiles, and **all** consecutive 200-frame windows without truncation. | `SOC-W1` |
| **REQ-SOC-003** | M0 Perf Spec | Implement all 8 runtime helpers in `test/03_system/os/wm/simple_wm_performance_spec.spl` + fail-closed provenance validator & negative controls. | `SOC-W1` |
| **REQ-SOC-004** | M0 Bundle | Versioned qualification bundle writer (`build/wm-qualification/<commit>/<run>/<backend>/<workload>/manifest.sdn` + SHA-256 + typed status). | `SOC-W1` |
| **REQ-SOC-005** | OS-01 | Deterministic boot manifest (`q35+OVMF+NVMe`), 10 cold-boot reset validation, two-process launch/reap, and `validate_simple_user_elf64` rejecting kernel multiboot ELFs. | `SOC-W2` |
| **REQ-SOC-006** | OS-02 | Bounded IPC queues with monotonic wait/wake deadlines, request cancellation, and atomic `wm_client_disconnect_teardown` clearing windows/capture/focus/fences. | `SOC-W2` |
| **REQ-SOC-007** | OS-03 | Staged NVMe/FAT32 mount guard (never publishing half-initialized state) and `AtomicProfileStore` write-tmp/sync/rename surviving simulated crash/reboot and surfacing `ENOSPC`/read-only errors honestly. | `SOC-W2` |
| **REQ-SOC-008** | OS-04 | Display mode switching (`720p`/`1080p`/`4K`) including non-default row stride (`pitch_bytes > width * 4`) and buffer-age invalidation. | `SOC-W2` |
| **REQ-SOC-009** | SYS-01 | A/B transactional package/OS update rollback on interrupted install or post-boot health failure plus diagnostic bundle export. | `SOC-W2` |
| **REQ-SOC-010** | WM-01 / EVT-01..06 | Single authoritative `SeatEventRouter` preserving split PS/2 + VirtIO order, scale-aware hit-test, capture release, Hangul/ASCII commit, focus-loss modifier clear, 1 kHz motion coalescing, and 4K pointer-release stale-frame rejection. | `SOC-W2` |
| **REQ-SOC-011** | M2 Frame Pacer | Microsecond + nanosecond-remainder monotonic deadline pacing (`16,666.67 µs` 60 Hz mean), wake reasons, idle sleep, and superseded visual drop without losing discrete events. | `SOC-W3` |
| **REQ-SOC-012** | M2 `C0/C1/C2` | Distinct `C0` (scalar full), `C1` (SIMD full with dispatch counters), and `C2` (SIMD retained damage + opaque subtraction + glyph/decoration cache) producing bit-exact pixels vs `C0`. | `SOC-W3` |
| **REQ-SOC-013** | M2 `W0..W5` | Deterministic `W0` idle, `W1` 3-window GUI, `W2` interactive drag/resize/snap, `W3` load typing, `W4` 100 fullscreen + 1,000 open/close soak, and `W5` glass/reduced-motion workloads. | `SOC-W3` |
| **REQ-SOC-014** | M3a `H1` | Bounded host GPU staging slot state machine, retained generation-keyed images, non-blocking fence poll, daemon kill/restart mid-drag recovery, and fail-closed strict `H1`. | `SOC-W4` |
| **REQ-SOC-015** | M3b `V1` | VirtIO-GPU 2D baseline + Venus capset/`CTX_CREATE`/blob/`SUBMIT_3D` pipeline, Engine2D bindings, `H1`-disabled isolation, `C0` bounded-AA comparison, device-loss recovery, and strict `V1` fail-closed. | `SOC-W4` |
| **REQ-SOC-016** | NET-01 | Guest DNS, TCP, verified TLS 1.3 (`os.tls13` hostname + validity + CA store, no bypass), HTTP/1.1 redirects/cookies/cancellation, and offline visible error recovery. | `SOC-W5` |
| **REQ-SOC-017** | APP-01 / `S1..S7` | Unified `/usr/bin/simple-browser` manifest, app-owned WM surface replacing demo panel in production flow, non-blocking async navigation, and `S1..S7` + `ControlledSearchOrigin` + `E2E-SEARCH-01` verdicts. | `SOC-W5` |
| **REQ-SOC-018** | Formal TLA+ | `WmFocusCaptureQueue.tla` and `GpuSlotFenceLifecycle.tla` models registered in `model_registry.spl` with positive replay and guard-mutant counterexample rejection. | `SOC-W6` |
| **REQ-SOC-019** | Formal Lean 4 | `SimpleOsWmProofs.lean` (`0 sorry`) proving viewport clipping, damage coverage, stride offset bounds, and strict monotonic generation rejection. | `SOC-W6` |
| **REQ-SOC-020** | M4 / M5 Closure | Pure-Simple PNG captures across 4 themes scoring `30/30 >= 9.0/10` (`gui_guide.md` + `icon_guide.md`), reconciled `production_status.sdn`, and honest environment-blocked vs passed qualification report. | `SOC-W7` |
