# Agent Task Breakdown — SimpleOS Completion Design & Performance Qualification (`release/1.0.0`)

**Date:** 2026-12-14 (KST)  
**Target Branch:** `release/1.0.0` (synchronized `3e5ba646867b7edced31b95ff8cae61222f36e8d`)  
**Sidecar Lanes:** `N/A` — executed directly across sequential waves `SOC-W0`..`SOC-W7` in one isolated worktree (`/home/yoon/dev/simple-wt-simpleos-carbon-20261214`) to guarantee interface consistency across `os.compositor`, `os.desktop`, `os.kernel`, `os.apps.simple_browser`, `spec/tla/`, and `src/verification/ui_compositor/` without colliding with concurrent `simple-wt-p3-*`, `simple-wt-rv64-*`, or `build/qualification/run-881ab7e` lanes.  
**Merge Owner:** Primary execution session (`work/simpleos-c-w<N>-*-20261214` -> `release/1.0.0`).  
**Final Reviewer:** Exact-head `gh pr diff` review + repo audits (`direct-env-runtime-guard`, `build-carbon-libs --check-versions`, `check-sdn-crc32-sealed`, `0` `_spec.spl` in `doc/06_spec`) + SPipe/Carbon 30-point visual review before `gh pr merge --admin --merge`.

## Frozen Shared Interfaces

- `src/os/compositor/wm_trace_ring.spl`: `WmTraceEvent`, `WmTraceRing`
- `src/os/compositor/wm_production_acceptance.spl`: `WM_LONG_RUN_ACCEPTANCE_SCHEMA`, `WmLongRunAcceptance`, `wm_long_run_acceptance_admit`, `nearest_rank_percentile_us`, `fps_from_distinct_presents`, `memory_slope_bytes_per_sample`
- `src/os/compositor/wm_qualification_bundle.spl`: `WmQualificationBundle`, `write_qualification_bundle`
- `src/os/compositor/seat_event_router.spl`: `SeatEventRouter`, `SeatEvent`, `SeatRouteDecision`
- `src/os/compositor/cpu_render_modes.spl`: `CPU_MODE_SCALAR_FULL`, `CPU_MODE_SIMD_FULL`, `CPU_MODE_SIMD_RETAINED`, `CpuRenderStats`
- `src/os/lib/gpu_bridge/host_gpu_slot_lifecycle.spl`: `HostGpuSlotRing`, `HostGpuEpochSession`
- `src/os/compositor/venus_guest_pipeline.spl`: `VenusPreflightResult`, `VenusGuestSession`, `venus_preflight_probe`
- `src/os/apps/simple_browser/e2e_search_gate.spl`: `E2ESearchVerdict`, `classify_e2e_search_verdict`

## Wave Execution Schedule

| Wave | Branch | Primary Scope | Exit Gate |
|---|---|---|---|
| `SOC-W0` | `work/simpleos-c-w0-carbon-plan-20261214` | Saved Plan + Carbon Replan + SPipe Docs + M0 Inventory SDN + Inventory Spec | Inventory spec PASS, PR merged |
| `SOC-W1` | `work/simpleos-c-w1-m0-measurement-baseline-20261214` | Trace ring, long-run acceptance, bundle writer, 8 perf helpers, M0 baseline | Perf + trace specs PASS, PR merged |
| `SOC-W2` | `work/simpleos-c-w2-os-wm-events-20261214` | `OS-01..04`, `SYS-01`, `SeatEventRouter`, `shell_runtime_methods` deadline | Event + VFS/OS specs PASS, PR merged |
| `SOC-W3` | `work/simpleos-c-w3-cpu-render-opt-20261214` | `FramePacer` µs, `WmPerfCounters`, `C0/C1/C2`, `W0..W5`, First Review Question report | Pacing + soak specs PASS, PR merged |
| `SOC-W4` | `work/simpleos-c-w4-gpu-h1-v1-20261214` | `H1` slot lifecycle + `V1` Venus pipeline + honest `thor` preflight | GPU identity spec PASS, PR merged |
| `SOC-W5` | `work/simpleos-c-w5-browser-https-search-20261214` | `NET-01` HTTPS, `browser_manifest`, `S1..S7`, `ControlledSearchOrigin`, live verdict gate | 3 Browser system specs PASS, PR merged |
| `SOC-W6` | `work/simpleos-c-w6-formal-tla-lean-20261214` | `WmFocusCaptureQueue.tla`, `GpuSlotFenceLifecycle.tla`, `SimpleOsWmProofs.lean`, FV2 bindings | TLA+ & Lean specs PASS, PR merged |
| `SOC-W7` | `work/simpleos-c-w7-qualification-closure-20261214` | Pure-Simple PNG 30/30 Carbon visual audit, qualification bundles, ledger reconcile, final report | All specs + audits PASS, PR merged, main synced |
