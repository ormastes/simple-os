# Architecture — SimpleOS Desktop Completion & Performance Qualification (`release/1.0.0`)

**Date:** 2026-12-14 (KST)  
**Baseline:** `origin/release/1.0.0` @ `3e5ba646867b7edced31b95ff8cae61222f36e8d`  
**Plan:** [simpleos_completion_design_perf_qual_plan_2026-12-14.md](../../03_plan/release/1.0.0/simpleos_completion_design_perf_qual_plan_2026-12-14.md)

---

## 1. Single Canonical Rendering & Input Pipeline (MDSOC+)

All desktop, browser, file manager, and benchmark workloads traverse **one** pipeline without forking a second OS-only browser or benchmark desktop:

```text
Hardware / QMP Emulated Device (PS/2, VirtIO-Input, VirtIO-Net, NVMe)
  -> Input Service (PS/2 partial-packet & VirtIO decoder)
  -> SeatEventRouter (scale-aware hit-test, capture, focus, IME, 1 kHz coalescing, bounded queue)
  -> DesktopShell / WmService (authoritative focus, Z-order, disconnect teardown, damage accumulation)
  -> Client Process (e.g. Simple Browser ELF / File Vault / Terminal via versioned IPC)
  -> Client Surface Commit (generation-gated SharedWmScene snapshot)
  -> Draw IR (common.ui.window_scene_draw_ir)
  -> Engine2D (Engine2dWmFrameExecutor)
       ├── C0: Scalar Full Redraw (SIMD off, correctness pixel oracle)
       ├── C1: SIMD Full Redraw (SSE2/AVX2/NEON span dispatch counters)
       ├── C2: SIMD Retained Damage (old+new+halo extents, opaque subtraction, tile merge, glyph/decor cache)
       ├── H1: Host GPU Offload (ivshmem bounded slot ring -> simpleos_gpu_host Vulkan daemon)
       └── V1: Guest Vulkan (VirtIO-GPU 2D -> Venus capset -> CTX_CREATE -> blob -> SUBMIT_3D -> fence)
  -> FramePacer (absolute µs + ns-remainder deadline, wake-on-event, idle sleep)
  -> Selected Presenter / Display Scanout (stride-aware framebuffer + QMP/trace verification)
```

## 2. MDSOC Layer Boundaries & ABI v1 Compliance

- **Kernel / Boot / Loader (`os.kernel.*`):** Preserves `os.kernel.abi.abi_v1` canonical owners (`0` `*_v2.spl` files under `src/os/`). `user_elf_validation.spl` enforces ELF64 userland entry/PT_LOAD/PT_TLS checks, strictly separating multiboot kernel images from ring-3 user executables.
- **Services (`os.services.*`):** `wm_disconnect_cleanup.spl` owns atomic window/capture/focus/fence cleanup on client disconnect; `atomic_profile_store.spl` owns staged NVMe/FAT32 mount verification and `.tmp.<gen>` + fsync + rename persistence; `transactional_rollback.spl` owns A/B update rollback.
- **Compositor (`os.compositor.*`):** Owns `wm_trace_ring.spl`, `wm_production_acceptance.spl` (preserving `v1` + adding `v2` long-run 200-frame-window verification), `wm_qualification_bundle.spl`, `seat_event_router.spl`, `cpu_render_modes.spl`, `wm_workload_suite.spl`, and `venus_guest_pipeline.spl`.
- **Network & Browser (`os.kernel.net.*`, `os.tls13.*`, `os.apps.simple_browser.*`):** `https_guest_client.spl` routes TLS unconditionally through `os.tls13._CertVerify.peer_policy.verify_peer_certificate`; `browser_session_controller.spl` shares `Simple Web` layout/DOM/JS engines with bounded task slices and replaces the diagnostic demo panel in the production flow while preserving `simple_web_qemu_panel.spl` for diagnostics.
- **Formal Verification (`spec/tla/`, `src/verification/ui_compositor/`):** Models and proofs sit completely outside runtime/kernel normal-build dependency graphs (`Zero Runtime Dep`).
