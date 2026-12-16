# System Test Plan — SimpleOS Completion Design & Performance Qualification (`release/1.0.0`)

**Date:** 2026-12-14 (KST)  
**Source Plan:** [simpleos_completion_design_perf_qual_plan_2026-12-14.md](../release/1.0.0/simpleos_completion_design_perf_qual_plan_2026-12-14.md)  
**Carbon Replan:** [simpleos_completion_design_perf_qual_carbon_review_replan_2026-12-14.md](../release/1.0.0/simpleos_completion_design_perf_qual_carbon_review_replan_2026-12-14.md)

---

## 1. System Test Matrix (`SOC-SYS-01` – `SOC-SYS-10`)

| Scenario ID | Scope | Positive & Negative Verification Contract | Primary Spec Path(s) |
|---|---|---|---|
| **SOC-SYS-01** | M0 Inventory & Guardrails | Verify plan/arch/design/SDN inventory integrity, `0` `_spec.spl` in `doc/06_spec/`, and `0` new `*_v2.spl` in `src/os/`. | `test/01_unit/os/compositor/simpleos_completion_inventory_spec.spl` |
| **SOC-SYS-02** | Trace Ring & Long-Run Acceptance | Verify 12-stage preallocated trace ring overflow invalidation, `>= 60` warmup + `>= 600` frames, all consecutive 200-frame windows, and TCG/KVM separation. | `test/01_unit/os/compositor/wm_trace_and_long_run_acceptance_spec.spl` |
| **SOC-SYS-03** | Production WM Performance Helpers | Execute all 8 helpers in `simple_wm_performance_spec.spl` plus fail-closed provenance/negative controls. | `test/03_system/os/wm/simple_wm_performance_spec.spl` |
| **SOC-SYS-04** | Event Routing & Shell (`WM-01`, `EVT-01..06`) | Verify PS/2 split + VirtIO ordering, scale-aware hit-test, capture release, Hangul IME, 1 kHz motion coalescing, 4K release stale rejection, and `OS-02` client disconnect cleanup. | `test/03_system/os/wm/event_trace_replay_spec.spl` |
| **SOC-SYS-05** | OS Boot, User ELF, VFS & Update (`OS-01/03/04`, `SYS-01`) | Verify 10 cold boots + 2-process reap, user ELF64 validation rejecting kernel multiboot ELFs, atomic NVMe/FAT32 profile reboot persistence, ENOSPC/RO errors, non-default stride `720p/1080p/4K`, and A/B rollback. | `test/03_system/app/guest_vfs_reboot_persistence_spec.spl` |
| **SOC-SYS-06** | Frame Pacing & `C0/C1/C2` Parity | Verify zero-drift microsecond `FramePacer`, bit-exact `C0 == C1 == C2` pixel output on `W1`/`W2`, and `C2` copy/latency reduction. | `test/03_system/os/wm/guest_frame_pacing_spec.spl` |
| **SOC-SYS-07** | Workloads `W0/W3/W4/W5` & Soak | Verify `W0` idle zero redraws, `W3` typed text under load, `W4` 100 fullscreen + 1,000 open/close nonpositive slope, `W5` glass/reduced-motion. | `test/03_system/os/wm/desktop_soak_spec.spl` |
| **SOC-SYS-08** | GPU `H1` & `V1` Identity & Recovery | Verify `H1` nonce-correlated slot lifecycle & daemon crash recovery, `V1` Venus pipeline & device-loss reset, `C0` AA bounds, and honest `thor` preflight `ENVIRONMENT_BLOCKED`. | `test/03_system/os/wm/gpu_backend_identity_spec.spl` |
| **SOC-SYS-09** | Guest HTTPS, `S1..S7` Search & Live Gate | Verify `os.tls13` HTTPS + wrong-host/expired rejection, `S1..S7` `ControlledSearchOrigin` correlation + reboot persistence + concurrent drag/typing, and truthful Google live verdict classifier. | `test/03_system/app/{simple_browser_guest_https,browser_search_input_correlation,simple_browser_google_live}_spec.spl` |
| **SOC-SYS-10** | Formal TLA+, Lean 4 & Visual 30/30 | Verify `WmFocusCaptureQueue.tla` & `GpuSlotFenceLifecycle.tla` replays/mutants, `SimpleOsWmProofs.lean` (`0 sorry`), Pure-Simple 4-theme PNG 30/30 audit, and repo audits. | `test/02_integration/os/verify/{simpleos_tla_models_and_replay,simpleos_lean_compositor_obligations}_spec.spl` |
