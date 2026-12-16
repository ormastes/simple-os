# Local Research — SimpleOS Desktop Completion & Performance Qualification

**Date:** 2026-12-14 (KST)  
**Baseline:** `origin/release/1.0.0` @ `3e5ba646867b7edced31b95ff8cae61222f36e8d`

## 1. Existing Compositor, Shell, GPU, Browser & Verification Modules

| Area | Audited Repository Paths | Observed State at `3e5ba646867b` |
|---|---|---|
| **WM Frame Executor & Pacing** | `src/os/compositor/engine2d_wm_frame_executor.spl`, `frame_pacer.spl`, `dirty_rect.spl`, `perf_counters.spl`, `wm_production_acceptance.spl` | `Engine2dWmFrameExecutor` integrates `DirtyTilePyramid`, `DamagePlan`, `Engine2D`, and `host_gpu_ivshmem`. `FramePacer` uses integer `1000 / fps` (`16 ms` at 60 Hz). `WmPerfCounters` caps rolling ring at `MAX_SAMPLES = 128`. `WmProductionAcceptanceV1` caps `measured_frames` at `10..256`. |
| **Shell Input Loop & Chrome** | `src/os/desktop/_DesktopShell/shell_runtime_methods.spl`, `src/os/compositor/desktop_chrome.spl`, `src/os/compositor/host_gui_event_router.spl` | `shell_runtime_methods.spl` preserves PS/2 partial state and copy-commits compositor mutations, using a `65536`-iteration idle poll counter for `remote_bootstrap_polls_left` / `remote_event_polls_left`. `desktop_chrome.spl` already replaced `_draw_icon_finder` with Studio File Vault layered folder tab (`"Files"`). |
| **Host GPU Offload (`H1`)** | `src/app/simpleos_gpu_host/daemon_runner.spl`, `src/os/lib/gpu_bridge/host_gpu_ivshmem.spl`, `scripts/check/check-simpleos-x86-64-wm-host-vulkan-pixel-evidence.shs` | Dual-receipt gate correlates guest `[wm-frame] host-gpu-presented` `(frame, submit_id, fence_id)` with host `HOST_GPU_DAEMON_DRAWIR`. Lacks generation-keyed retained resource slots and daemon mid-drag crash/epoch-recovery state machine. |
| **Guest Vulkan (`V1`)** | `src/os/compositor/vulkan_compositor_backend.spl`, `src/os/drivers/virtio/virtio_gpu_venus_*.spl` | `VulkanCompositorBackend` keeps `is_available() == false` and rejects all draws per its Honesty Contract until real VirtIO-GPU Venus session negotiation (`capset`, `CTX_CREATE`, blob ring, `SUBMIT_3D`) is bound. |
| **Browser & Network (`NET-01` / `APP-01`)** | `src/os/apps/simple_browser/main.spl`, `scripts/os/simple_browser_board_gate.shs`, `src/os/compositor/simple_web_qemu_panel.spl`, `src/os/tls13/_CertVerify/peer_policy.spl` | `simple_browser/main.spl` is a `spl_start()` direct-boot VFS render entry; `simple_browser_board_gate.shs` exits `2` documenting missing `x86_64-unknown-simpleos` Simple userland ELF target. `os.tls13` already provides `verify_peer_certificate` (RFC 6125 hostname + validity). |
| **Production Status & Guards** | `doc/08_tracking/os/production_status.sdn`, `test/01_unit/os/arch/duplicate_owner_spec.spl`, `test/03_system/os/wm/simple_wm_performance_spec.spl` | `duplicate_owner_spec.spl` enforces ABI v1 single-owner parity and bans `*_v2.spl` under `src/os/`. `simple_wm_performance_spec.spl` defines 8 `fail(...)` runtime helper stubs. |
| **Formal Packages** | `src/verification/ui_compositor/`, `spec/tla/`, `src/app/verify/model_registry.spl` | `UiCompositor` compiles under Lean 4.30.0 (`Basic.lean`, `Theorems.lean`); `spec/tla/` holds 14 TLA+ models registered in `model_registry.spl`. |

## 2. Host Execution Capabilities (`thor`)

- `aarch64` Linux host: `qemu-system-x86_64` 8.2.2 + OVMF available under `/home/yoon/.local/simpleos-tools/`; x86-64 QEMU runs in TCG (`accel=tcg`), headless TTY (`XDG_SESSION_TYPE=tty`), no Vulkan ICD (`libGLX_nvidia.so.0` error), and no `virtio-gpu-gl` / `venus=true`.
- Pure-Simple Stage-2 admitted compiler (`pinned-ff342f3001e9/.../stage2-admitted/simple`) + Rust bootstrap SSpec runner (`src/compiler_rust/target/bootstrap/simple`) available locally.
