# Detail Design — SimpleOS Desktop Completion & Performance Qualification (`release/1.0.0`)

**Date:** 2026-12-14 (KST)  
**Baseline:** `origin/release/1.0.0` @ `3e5ba646867b7edced31b95ff8cae61222f36e8d`

---

## 1. Module & Interface Specifications (Waves `SOC-W1` – `SOC-W6`)

### 1.1 Trace Ring & Qualification Contracts (`SOC-W1`)
- **`src/os/compositor/wm_trace_ring.spl`**:
  - `struct WmTraceEvent`: `cpu_id: i32`, `run_id: text`, `frame_id: u64`, `event_seq_first: u64`, `event_seq_last: u64`, `device_id: i32`, `target_window_id: u64`, `scene_generation: u64`, `surface_generation: u64`, `backend_id: text`, `latency_kind: text`, `ingress_us: i64`, `dequeue_us: i64`, `route_us: i64`, `client_receipt_us: i64`, `state_mutation_us: i64`, `content_commit_us: i64`, `scene_build_us: i64`, `raster_start_us: i64`, `raster_end_us: i64`, `submit_us: i64`, `completion_us: i64`, `display_handoff_us: i64`, `damage_pixels: i64`, `bytes_copied: i64`, `simd_dispatches: i64`, `submit_id: u64`, `fence_id: u64`, `status_code: i32`.
  - `class WmTraceRing`: fixed preallocated slots (`capacity: i32`), `record(ev)`, `drain_batch(max_items: i32) -> [WmTraceEvent]`, `overflow_count() -> i64`, `trace_valid() -> bool` (`overflow_count == 0`).
- **`src/os/compositor/wm_production_acceptance.spl`**:
  - Retains `WmProductionAcceptanceV1` & `wm_production_acceptance_admit_v1` unchanged.
  - Adds `WM_LONG_RUN_ACCEPTANCE_SCHEMA = "simpleos-wm-long-run-acceptance-v2"`, `WmLongRunAcceptance`, `nearest_rank_percentile_us(samples: [i64], pct: i32) -> i64`, `fps_from_distinct_presents(distinct_presents: i32, first_us: i64, last_us: i64) -> i64` (milli-FPS integer `x1000` for exact deterministic comparison), `memory_slope_bytes_per_sample(samples: [i64]) -> i64`, and `wm_long_run_acceptance_admit(...)` checking `warmup_frames >= 60`, `measured_frames >= 600`, every consecutive 200-frame window, `accel_mode`, zero lost discrete events, zero stale presents, and nonpositive memory slope.
- **`src/os/compositor/wm_qualification_bundle.spl`**:
  - `WmQualificationBundle` + `write_qualification_bundle(...)` generating `manifest.sdn`, `timings.sdn`, `trace_summary.sdn`, `memory_series.sdn`, `verdict.sdn` under `build/wm-qualification/<commit>/<run>/<backend>/<workload>/`.
- **`src/os/compositor/wm_performance_harness.spl`** backing all 8 runtime helpers in `test/03_system/os/wm/simple_wm_performance_spec.spl`.

### 1.2 OS Core, Storage, Devices & Seat Events (`SOC-W2`)
- **`src/os/kernel/loader/user_elf_validation.spl`**: `BootImageManifest`, `UserElfValidationResult`, `validate_simple_user_elf64(bytes: [u8]) -> UserElfValidationResult`, `BootLifecycleTracker` (10 cold boots + 2 independent process spawn/reap checks).
- **`src/os/services/wm/wm_disconnect_cleanup.spl`**: `IpcBoundedQueue`, `wm_client_disconnect_teardown(state, client_pid: u64)`.
- **`src/os/services/vfs/atomic_profile_store.spl`**: `NvmeFat32MountState` staged mount machine (`NeverHalfInitialized`), `AtomicProfileStore` (`.tmp.<gen>` write + flush + rename + crash/ENOSPC/read-only recovery).
- **`src/os/drivers/framebuffer/display_mode_stride.spl`**: `DisplayModeConfig` supporting `720p`/`1080p`/`4K` and non-default `pitch_bytes > width * 4` stride + buffer-age invalidation.
- **`src/os/services/update/transactional_rollback.spl`**: `TransactionalUpdateManager` A/B slot commit & automatic rollback on interrupted install or post-boot watchdog fail.
- **`src/os/compositor/seat_event_router.spl`**: `SeatEventRouter` unifying PS/2 partial packet state, VirtIO input, scale-aware hit-test (`1x/1.5x/2x/3x`), pointer capture/release, Hangul 2-beolsik IME commit, focus-loss modifier clear, 1 kHz motion coalescing with discrete edge reservation, overflow resync, and generation-gated 4K surface commit (`EVT-01..06`).
- **`src/os/desktop/_DesktopShell/shell_runtime_methods.spl`**: replace `65536` poll tick counter with monotonic readiness/deadline helper preserving `[remote-browser-ready]` & `[remote-browser-content-presented]`.

### 1.3 Microsecond FramePacer, `C0/C1/C2` & Workloads `W0..W5` (`SOC-W3`)
- **`src/os/compositor/frame_pacer.spl`**: preserve all existing public APIs; add `next_deadline_us: i64`, `accumulated_ns: i64`, `pace_step_us(now_us: i64, dirty: bool, pending_input: bool) -> FramePaceDecision`, wake reason flags, and `superseded_frames_dropped: i64`.
- **`src/os/compositor/cpu_render_modes.spl`**: `CPU_MODE_SCALAR_FULL` (`C0`), `CPU_MODE_SIMD_FULL` (`C1`), `CPU_MODE_SIMD_RETAINED` (`C2`) with retained per-window buffers, generation-tagged font/decoration cache, opaque-foreground damage subtraction, shadow/blur halo expansion, and exact pixel parity check vs `C0`.
- **`src/os/compositor/wm_workload_suite.spl`**: deterministic runners for `W0`..`W5` outputting `WmWorkloadResult` + raw sample arrays.

### 1.4 Host GPU Offload (`H1`) & Guest VirtIO-GPU Venus (`V1`) (`SOC-W4`)
- **`src/os/lib/gpu_bridge/host_gpu_slot_lifecycle.spl`**: `HostGpuSlotRing`, `HostGpuRetainedCache`, `HostGpuEpochSession` supporting mid-drag daemon kill/restart recovery and strict fail-closed `H1`.
- **`src/os/compositor/venus_guest_pipeline.spl` & `vulkan_compositor_backend.spl`**: `venus_preflight_probe`, `VenusGuestSession` (`2D scanout -> Venus capset -> CTX_CREATE -> blob -> SUBMIT_3D -> fence`), Engine2D bindings, `cpu_fallback_op_count`, bounded AA delta comparator vs `C0`, and honest `is_available()` gated solely on live verified Venus session.

### 1.5 Browser User Process, Guest HTTPS & `E2E-SEARCH-01` (`SOC-W5`)
- **`src/os/apps/simple_browser/browser_manifest.spl`**: unifies `/usr/bin/simple-browser` and `/sys/apps/simple_browser`.
- **`src/os/kernel/net/https_guest_client.spl`**: guest DNS + TCP + `os.tls13` verified TLS + HTTP/1.1 redirects/cookies/cancellation + offline error UI.
- **`src/os/apps/simple_browser/{browser_session_controller,controlled_search_origin,e2e_search_gate}.spl`**: non-blocking async navigation + `S1..S7` + `ControlledSearchOrigin` + §7 verdict classifier (`PASS-SEARCH`, `PARTIAL`, `PARTIAL-CONSENT`, `BLOCKED-EXTERNAL`, `FAIL`, `NOT-RUN`).

### 1.6 Formal TLA+ & Lean 4 (`SOC-W6`)
- **`spec/tla/WmFocusCaptureQueue.{tla,cfg}`** & **`spec/tla/GpuSlotFenceLifecycle.{tla,cfg}`** registered in `src/app/verify/model_registry.spl`.
- **`src/verification/ui_compositor/UiCompositor/SimpleOsWmProofs.lean`** (`0 sorry`, zero external deps) proving `clip_subset_rect_and_viewport`, `damage_union_covers_old_and_new`, `stride_offset_in_bounds`, and `strict_monotonic_generation_rejects_stale`.
