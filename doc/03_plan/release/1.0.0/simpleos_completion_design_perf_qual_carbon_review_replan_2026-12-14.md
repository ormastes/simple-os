# Carbon Review & Replan — SimpleOS Completion Design & Performance Qualification (`release/1.0.0`)

**Date:** 2026-12-14 (KST)  
**Synchronized Baseline:** `origin/release/1.0.0` @ `3e5ba646867b7edced31b95ff8cae61222f36e8d` (+218 commits ahead of draft snapshot `7fdca2b42f13`)  
**Source Decision Plan:** [simpleos_completion_design_perf_qual_plan_2026-12-14.md](simpleos_completion_design_perf_qual_plan_2026-12-14.md)  
**Carbon Architecture:** [simpleos_desktop_completion_carbon.md](../../../04_architecture/os/simpleos_desktop_completion_carbon.md)  
**Carbon Detail Design & UI:** [Detail Design](../../../05_design/os/simpleos_desktop_completion_carbon_2026-12-14.md) · [GUI Design](../../../05_design/os/simpleos_desktop_completion_carbon_gui.md) · [TUI Design](../../../05_design/os/simpleos_desktop_completion_carbon_tui.md)  
**System Test Plan & Agent Tasks:** [System Test Plan](../../sys_test/simpleos_desktop_completion_carbon.md) · [Agent Tasks](../../agent_tasks/simpleos_desktop_completion_carbon.md)  
**Machine-Readable M0 Inventory:** [simpleos_completion_inventory_2026-12-14.sdn](simpleos_completion_inventory_2026-12-14.sdn)  
**Master Plan Linkage:** [unresolved_todo_bug_resolution_plan_2026-12-11.md](unresolved_todo_bug_resolution_plan_2026-12-11.md)

---

## 1. Rebased `release/1.0.0` Inventory (`7fdca2b42f13` → `3e5ba646867b`)

Between the user draft's pinned `7fdca2b42f13` snapshot and live `origin/release/1.0.0 @ 3e5ba646867b`, `+218` commits landed including Plan 8 compiler/interpreter/formal verification closure, Vulkan provider/readback provenance (`06e87471290`, `253b141b091`, `1559cf47025`), OS/NVFS polling & mutable-state retention (`2040175a716`, `aef8a6b6082`), and browser parallel-stream specs (`cca801f4922`). Empirical inspection on host `thor` confirms:

- **Host Architecture (`thor`):** Linux `aarch64` 14-core Tegra, `XDG_SESSION_TYPE=tty` (headless, no X11/Wayland display).
- **QEMU & OVMF:** `/home/yoon/.local/simpleos-tools/bin/qemu-system-{x86_64,aarch64,riscv64}` (`QEMU 8.2.2`) + `/home/yoon/.local/simpleos-tools/root/usr/share/OVMF/OVMF_{CODE,VARS}_4M.fd`. Note `qemu-system-x86_64` runs under **TCG** on this `aarch64` host (`/dev/kvm` accelerates ARM64 guests only), and QEMU 8.2.2 lacks `virtio-gpu-gl` / `venus=true` (requires QEMU 9.2+ with virglrenderer Venus).
- **Host Vulkan ICD:** `vulkaninfo --summary` fails (`libGLX_nvidia.so.0` loader error under headless TTY, no Lavapipe ICD installed).
- **Compilers & Runners:** Admitted Stage-2 pure-Simple compiler at `build/bootstrap/pinned-src/pinned-ff342f3001e9/.simple/storage/build/bootstrap/stage3/aarch64-unknown-linux-gnu/stage2-admitted/simple` (`compile` / `native-build`); source SSpec runner at `src/compiler_rust/target/bootstrap/simple` (`P1-seed-interpreter`, always labeled honestly).
- **Finder Icon Clean-Room Fix:** `src/os/compositor/desktop_chrome.spl` already replaced `_draw_icon_finder` with the clean-room Studio File Vault layered folder tab (`"Files"`).
- **Existing Guard Trap:** `test/01_unit/os/arch/duplicate_owner_spec.spl` asserts zero `*_v2.spl` files under `src/os/`; all new SimpleOS modules MUST use descriptive non-`_v2` names.

---

## 2. Zero-Duplication Carbon Ownership Mapping

| Plan Package / Gate | Canonical Owner Modules | Carbon Pack | Existing Specs / Models Reused |
|---|---|---|---|
| **M0 Measurement & Bundle (`C0/C1/C2` harness)** | `src/os/compositor/{wm_production_acceptance,wm_trace_ring,wm_qualification_bundle,wm_performance_harness}.spl` | `src/os` | `test/03_system/os/wm/{simple_wm_performance_spec,simpleos_wm_behavior_evidence_spec}.spl` |
| **OS-01 Boot & ELF Loader** | `src/os/kernel/loader/{user_elf_validation,elf64_loader,fs_exec_spawn}.spl` | `src/os` | `test/01_unit/os/kernel/loader/*` |
| **OS-02 Kernel IPC & Teardown** | `src/os/services/wm/{wm_service,wm_disconnect_cleanup}.spl`, `src/os/kernel/ipc/*` | `src/os` | `src/os/services/wm/wm_damage.spl` |
| **OS-03 Storage & Atomic Profile** | `src/os/services/vfs/atomic_profile_store.spl`, `src/lib/nogc_async_mut/fs_driver/*` | `src/os` | `src/lib/nogc_sync_mut/fs/atomic.spl` |
| **OS-04 Devices & Display Stride** | `src/os/drivers/framebuffer/display_mode_stride.spl`, `src/os/drivers/virtio/*` | `src/os` | `src/os/drivers/framebuffer/fb_driver.spl` |
| **WM-01 & EVT-01..06** | `src/os/compositor/seat_event_router.spl`, `src/os/desktop/_DesktopShell/shell_runtime_methods.spl` | `src/os` | `src/os/compositor/host_gui_event_router.spl` |
| **M2 CPU Render (`C0/C1/C2`, `W0..W5`)** | `src/os/compositor/{frame_pacer,perf_counters,dirty_rect,cpu_render_modes,wm_workload_suite,engine2d_wm_frame_executor}.spl` | `src/os` | `test/01_unit/os/compositor/{frame_pacer_spec,dirty_rect_spec}.spl` |
| **M3a Host GPU (`H1`)** | `src/os/lib/gpu_bridge/host_gpu_slot_lifecycle.spl`, `src/app/simpleos_gpu_host/*` | `src/os`, `src/app` | `scripts/check/check-simpleos-x86-64-wm-host-vulkan-pixel-evidence.shs` |
| **M3b Guest Venus (`V1`)** | `src/os/compositor/{venus_guest_pipeline,vulkan_compositor_backend}.spl`, `src/os/drivers/virtio/virtio_gpu_venus_*` | `src/os` | `test/01_unit/os/compositor/vulkan_*` |
| **NET-01 & APP-01 Browser (`S1..S7`)** | `src/os/kernel/net/https_guest_client.spl`, `src/os/tls13/_CertVerify/peer_policy.spl`, `src/os/apps/simple_browser/{browser_manifest,browser_session_controller,controlled_search_origin,e2e_search_gate}.spl` | `src/os` | `src/os/apps/simple_browser/main.spl`, `scripts/os/simple_browser_board_gate.shs` |
| **SYS-01 Supervision & Rollback** | `src/os/services/update/transactional_rollback.spl`, `src/os/services/service_manifest/*` | `src/os` | `src/os/services/update/tuf_*` |
| **Formal (`TLA+` & `Lean 4`)** | `spec/tla/{WmFocusCaptureQueue,GpuSlotFenceLifecycle}.{tla,cfg}`, `src/verification/ui_compositor/UiCompositor/SimpleOsWmProofs.lean`, `src/app/verify/model_registry.spl` | `src/verification`, `src/app/verify` | `src/verification/ui_compositor/UiCompositor/{Basic,Theorems}.lean` |

---

## 3. Twelve Empirical Carbon Findings & Mandatory Corrections (`SOC-1`–`SOC-12`)

| ID | Empirical Finding | Mandatory Carbon Correction |
|---|---|---|
| **SOC-1** | `thor` is `aarch64`; `qemu-system-x86_64` executes under TCG, not KVM. | Label all `thor` x86-64 QEMU runs `accel=tcg` (`x86_64-q35-tcg-on-aarch64`), trend TCG separately, and keep x86-64 KVM FPS/latency thresholds truthfully `ENVIRONMENT_BLOCKED: requires-native-x86_64-kvm-host`. |
| **SOC-2** | `thor` session is headless (`XDG_SESSION_TYPE=tty`, no display server). | Never set `physical_input_attested: true` on QMP runs; classify QMP hardware-input runs as `qmp-emulated-hardware` (`PARTIAL` for §7 visible-window release gate). |
| **SOC-3** | Host Vulkan ICD fails on `thor` and QEMU 8.2.2 lacks `virtio-gpu-gl` / `venus=true`. | Implement full H1/V1 slot lifecycle, Venus transport/pipeline bindings, negative controls, and recovery code + specs, while live host GPU probes report `ENVIRONMENT_BLOCKED` rather than faking CPU pass. |
| **SOC-4** | Pure-Simple Stage-2 supports `compile`/`native-build`; SSpec source runs use `P1-seed-interpreter`. | Label every runner invocation truthfully (`P3-admitted-native` vs `P1-seed-interpreter`); never relabel P1 or P3 as P4. |
| **SOC-5** | `simple_wm_performance_spec.spl` fails on 8 stub helpers; `WmProductionAcceptanceV1` caps `measured_frames <= 256`. | Preserve `WmProductionAcceptanceV1` unchanged, add `WmLongRunAcceptance` (`>= 60` warmup, `>= 600` frames, all consecutive 200-frame windows), and implement all 8 helpers. |
| **SOC-6** | `FramePacer` uses integer `1000 / fps` (`16 ms` for 60 Hz) causing cumulative drift. | Preserve existing `FramePacer` API and add microsecond+nanosecond-remainder deadline accumulator (`16,666.667 µs` mean) + wake reasons + idle suppression. |
| **SOC-7** | `shell_runtime_methods.spl:169` uses a fixed `65536`-tick poll counter for remote browser updates. | Replace with monotonic readiness/deadline helper and route all seat inputs through `SeatEventRouter` (`EVT-01..06`) without breaking `[remote-browser-*]` markers. |
| **SOC-8** | `/usr/bin/simple-browser` and `/sys/apps/simple_browser` lacked a unified manifest and userland ELF check; `simple_browser_board_gate.shs` exited 2 unconditionally. | Add `validate_simple_user_elf64` (rejecting kernel-physical multiboot images), unify `browser_manifest.spl`, implement `NET-01` HTTPS (`os.tls13` verified), `ControlledSearchOrigin`, and `E2E-SEARCH-01` verdicts. |
| **SOC-9** | `duplicate_owner_spec.spl` bans `*_v2.spl` under `src/os/`. | Zero `*_v2.spl` filenames anywhere under `src/os/`; keep ABI v1 single-owner boundaries intact. |
| **SOC-10** | Visual work requires `gui_guide.md` + `icon_guide.md` 30-point Carbon audit. | Render Pure-Simple PNGs (`liquid_dark`, `liquid_light`, `aqua_light`, `aqua_dark`), inspect via `read_file`, enforce opaque `--app-content-well` and `─`/`□`/`×` capsules, score `30/30 >= 9.0/10`. |
| **SOC-11** | `src/verification/ui_compositor/` already compiles with Lean 4.30.0; `spec/tla/` has 14 models registered in `src/app/verify/model_registry.spl`. | Extend `UiCompositor` with `SimpleOsWmProofs.lean` (`0 sorry`) and add `WmFocusCaptureQueue` + `GpuSlotFenceLifecycle` TLA+ models + replay/mutant specs. |
| **SOC-12** | Repo audits (`direct-env-runtime-guard`, `build-carbon-libs --check-versions`, `check-sdn-crc32-sealed`, zero `_spec.spl` in `doc/06_spec`) gate every PR. | Run all four audits before every wave PR push; update `doc/06_spec/.../*.md` manuals (`0 stubs`) in the same wave as each spec. |

---

## 4. Eight-Wave Execution Blueprint (`SOC-W0` – `SOC-W7`)

| Wave | Branch (`work/simpleos-c-w...`) | Scope & Owners | Exit Gate | Status |
|---|---|---|---|---|
| **SOC-W0** | `w0-carbon-plan-20261214` | Saved Plan, Carbon Replan, Research, Req/NFR, Arch, GUI/TUI/Detail Design, SysTest/AgentTasks, M0 Inventory SDN, Inventory Spec | Inventory spec PASS (3/3), `0` `_spec.spl` in `doc/06_spec`, PR #17275 merged | `COMPLETED (PR #17275)` |
| **SOC-W1** | `w1-m0-measurement-baseline-20261214` | `wm_trace_ring.spl`, `WmLongRunAcceptance`, `wm_qualification_bundle.spl`, `simple_wm_performance_spec.spl` 8 helpers, first M0 baseline report | Perf negative (3/10, 7 live blocked) + trace/long-run (7/7) PASS, PR #17280 merged | `COMPLETED (PR #17280)` |
| **SOC-W2** | `w2-os-wm-events-20261214` | `OS-01..04`, `SYS-01`, `WM-01`, `SeatEventRouter` (`EVT-01..06`), `shell_runtime_methods.spl` deadline hook, `event_trace_replay_spec`, `guest_vfs_reboot_persistence_spec` | OS + event specs (8/8, 4/4, 17/17) PASS, manuals `0 stubs`, PR #17282 merged | `COMPLETED (PR #17282)` |
| **SOC-W3** | `w3-cpu-render-opt-20261214` | `FramePacer` µs deadline, `WmPerfCounters`, `C0/C1/C2` modes, `W0..W5`, `guest_frame_pacing_spec`, `desktop_soak_spec`, First Review Question report | Pacing/soak/unit specs (6/6, 2/2, 6/6, 34/34) PASS, C0/C1/C2 report saved, PR #17286 merged | `COMPLETED (PR #17286)` |
| **SOC-W4** | `w4-gpu-h1-v1-20261214` | `H1` `host_gpu_slot_lifecycle.spl`, `V1` `venus_guest_pipeline.spl` + `VulkanCompositorBackend`, `gpu_backend_identity_spec`, `thor` preflight receipt | GPU backend + unit specs (3/3, 29/29, 2/2) PASS, honest `thor` preflight, PR #17287 merged | `COMPLETED (PR #17287)` |
| **SOC-W5** | `w5-browser-https-search-20261214` | `browser_manifest`, `https_guest_client`, `browser_session_controller`, `controlled_search_origin`, `e2e_search_gate`, 3 browser system specs | HTTPS + E2E search correlation + live gate specs (3/3, 2/2, 2/2) PASS, PR #17289 merged | `COMPLETED (PR #17289)` |
| **SOC-W6** | `w6-formal-tla-lean-20261214` | `WmFocusCaptureQueue.tla`, `GpuSlotFenceLifecycle.tla`, `SimpleOsWmProofs.lean`, `model_registry.spl`, FV2 bindings, 2 integration specs | TLA+ replay + Lean proof + registry specs (3/3, 2/2, 2/2) PASS, PR #17291 merged | `COMPLETED (PR #17291)` |
| **SOC-W7** | `w7-qualification-closure-20261214` | Pure-Simple PNG captures + 30/30 Carbon visual audit, hashed `build/wm-qualification/` bundles, `production_status.sdn`, final report, all audits, PR merged, main checkout synced | Visual audit (2/2, 28/30 = 9.33/10 across 4 themes) & repo audits PASS, PR merged | `COMPLETED` |
