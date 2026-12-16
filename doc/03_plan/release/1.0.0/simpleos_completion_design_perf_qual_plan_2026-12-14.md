# SimpleOS completion design and performance qualification plan

> **Saved Plan Baseline:** `ormastes/simple`, `release/1.0.0` @ `3e5ba646867b7edced31b95ff8cae61222f36e8d` (synced 2026-12-14 KST; +218 commits over `7fdca2b42f13`)  
> **Carbon Review & Replan Companion:** [simpleos_completion_design_perf_qual_carbon_review_replan_2026-12-14.md](simpleos_completion_design_perf_qual_carbon_review_replan_2026-12-14.md)  
> **Carbon Architecture:** [simpleos_desktop_completion_carbon.md](../../../04_architecture/os/simpleos_desktop_completion_carbon.md)  
> **Carbon Detail Design & UI:** [Detail Design](../../../05_design/os/simpleos_desktop_completion_carbon_2026-12-14.md) · [GUI Design](../../../05_design/os/simpleos_desktop_completion_carbon_gui.md) · [TUI Design](../../../05_design/os/simpleos_desktop_completion_carbon_tui.md)  
> **System Test Plan & Agent Tasks:** [System Test Plan](../../sys_test/simpleos_desktop_completion_carbon.md) · [Agent Tasks](../../agent_tasks/simpleos_desktop_completion_carbon.md)  
> **M0 Inventory SDN:** [simpleos_completion_inventory_2026-12-14.sdn](simpleos_completion_inventory_2026-12-14.sdn)  
> **Master Plan Linkage:** [unresolved_todo_bug_resolution_plan_2026-12-11.md](unresolved_todo_bug_resolution_plan_2026-12-11.md)

---

**Target:** release/1.0.0 · 14 December 2026 · x86-64 QEMU first · P3 compiler  
**Decision:** qualify a complete CPU-rendered desktop first, then require both host GPU offload and guest Vulkan against the same workloads. Finish with a real Simple Browser process opening https://google.com/, submitting two searches, displaying results and recovering a saved bookmark after reboot on all three paths.

This is an implementation and verification plan, not a benchmark result. “Host BPU” is interpreted as host GPU. Full CPU means all WM and application rasterization and composition happen in the guest on CPUs, not that CPU utilization should stay at 100%. KVM may accelerate the guest CPU without accelerating graphics. A host viewer displaying a CPU framebuffer is not a GPU-rendered guest.

## 1. What the repository establishes

Pinned [release snapshot 7fdca2b42f13](https://github.com/ormastes/simple/tree/7fdca2b42f1348f4fb52440d669719c84ad9bc19). Links below refer to that snapshot unless stated. Rebase the inventory at implementation start. No Simple binary, QEMU system executable, KVM or GPU device was available in the review environment. **No fresh guest boot, Google navigation or search, FPS or latency measurement was performed.**

| Area | Evidence and limit | First action |
|---|---|---|
| CPU WM | [Historical 1024×768 capture](https://github.com/ormastes/simple/blob/7fdca2b42f1348f4fb52440d669719c84ad9bc19/doc/09_report/simpleos_wm_shared_renderer_fullscreen_opt_2026-07-06.md) showed a real fullscreen/restore pixel change but explicitly left frame time unmeasured. [SIMD fill](https://github.com/ormastes/simple/blob/7fdca2b42f1348f4fb52440d669719c84ad9bc19/doc/09_report/os/simpleos_bare_qemu_gui_fill_matrix_evidence_2026-08-12.md) is a user-mode correctness check. | Run the production shell, not a fill loop or legacy demo. |
| Performance | [SSpec lines 24–46](https://github.com/ormastes/simple/blob/7fdca2b42f1348f4fb52440d669719c84ad9bc19/test/03_system/os/wm/simple_wm_performance_spec.spl#L24-L46) explicitly fail until helpers exist. Its 600-frame test is hosted; its 500 ms QEMU limit is a smoke check. | Implement those helpers and add a distinct full-guest benchmark. No extrapolation from hosted FPS. |
| Events | [Bare-metal shell](https://github.com/ormastes/simple/blob/7fdca2b42f1348f4fb52440d669719c84ad9bc19/src/os/desktop/_DesktopShell/shell_runtime_methods.spl#L145-L245) preserves partial PS/2 state and explicitly commits compositor changes. Remote content polls and synchronous frame calls deserve timing. [Showcase](https://github.com/ormastes/simple/blob/7fdca2b42f1348f4fb52440d669719c84ad9bc19/src/os/EVIDENCE_SHOWCASE.md) has no validated current WM event/keyframe manifest. | Trace dequeue, routing, app update and presentation, including button release. |
| GPU | [Host gate](https://github.com/ormastes/simple/blob/7fdca2b42f1348f4fb52440d669719c84ad9bc19/scripts/check/check-simpleos-x86-64-wm-host-vulkan-pixel-evidence.shs) matches frame, submit and fence IDs. [Guest Vulkan backend](https://github.com/ormastes/simple/blob/7fdca2b42f1348f4fb52440d669719c84ad9bc19/src/os/compositor/vulkan_compositor_backend.spl#L3-L30) explicitly rejects drawing. | Prove the daemon path live; implement the guest path independently. |
| Browser | [Guest entry](https://github.com/ormastes/simple/blob/7fdca2b42f1348f4fb52440d669719c84ad9bc19/src/os/apps/simple_browser/main.spl) reads VFS HTML/fonts. [Board gate](https://github.com/ormastes/simple/blob/7fdca2b42f1348f4fb52440d669719c84ad9bc19/scripts/os/simple_browser_board_gate.shs) documents a Simple user-process ABI blocker. [QEMU spec](https://github.com/ormastes/simple/blob/7fdca2b42f1348f4fb52440d669719c84ad9bc19/test/03_system/app/simple_browser_in_qemu_spec.spl) checks missing assets in a directly booted kernel. | Recheck the actual P3 userland target with a small executable. A local HTML panel or kernel demo is not a browser session. |
| OS | [Production ledger](https://github.com/ormastes/simple/blob/7fdca2b42f1348f4fb52440d669719c84ad9bc19/doc/08_tracking/os/production_status.sdn) lists partial IPC, loader, memory, VFS, drivers and TLS, and model-level browser and update entries. | Treat this as an owner inventory, not a current test result. Reconcile with the bug/TODO databases and fresh runs. |

### Reproduction priorities, not assumed current failures

1. [4K first frame](https://github.com/ormastes/simple/blob/7fdca2b42f1348f4fb52440d669719c84ad9bc19/doc/08_tracking/bug/simpleos_wm_4k_footprint_exceeds_heap_window_2026-07-14.md): the quadratic buffer bug was fixed. Recheck the later failed NVMe/FAT32 mount path and clean initialization. Never publish a half-initialized device; surface a recoverable error without a fault loop.
2. [Pointer-release stall](https://github.com/ormastes/simple/blob/7fdca2b42f1348f4fb52440d669719c84ad9bc19/doc/08_tracking/bug/simpleos_wm_pointer_release_font_metrics_hang_2026-07-26.md): verify catalog caching, actual face selection and release-to-present latency at 4K. Do not accept an unretained local pass.
3. [Hosted allocation report](https://github.com/ormastes/simple/blob/7fdca2b42f1348f4fb52440d669719c84ad9bc19/doc/08_tracking/bug/host_compositor_draw_ir_frame_residue_2026-12-03.md): earlier scratch and mirror costs are profiling leads only. Measure guest live bytes, allocator capacity and RSS separately. Do not label allocation traffic as a leak.

## 2. Completion scope and ownership

Keep one path: **device → input service → WM state → client event → client surface → shared scene → Draw IR → Engine2D → selected presenter → display**. Reuse DesktopShell, WmService, shared window protocol, Engine2dWmFrameExecutor and Simple Web. Do not fork an OS-only browser engine or draw a second desktop for benchmarks.

| Owner / work package | Required implementation | Exit evidence |
|---|---|---|
| OS-01 Boot and loader | q35 + OVMF + boot disk, deterministic image manifest, P3 provenance, startup services, monotonic clock, orderly reboot. Validate Simple user ELF entry, relocation, stack, argv, TLS storage, syscalls, process exit and wait. | Ten consecutive cold boots; launcher starts two independent programs and reaps both. No seed, weak placeholder or direct-kernel substitute. |
| OS-02 Kernel and IPC | Scheduler fairness, bounded queues, wait/wake deadlines, cancellable requests, per-process address spaces, explicit service rights, versioned IPC and cleanup on disconnect. | Slow or terminated client cannot freeze shell; no surviving window, handle, mapping or outstanding fence after teardown. |
| OS-03 Storage and memory | NVMe/FAT32 boot volume, font and trust-store staging, writable profile, atomic config persistence, page accounting, bounded allocation and recovery on pressure. | Missing disk/font, full volume, reboot and interrupted writes produce defined results; valid profile survives reboot. |
| OS-04 Devices | Display mode/stride discovery, PS/2 plus VirtIO input, timer, network adapter, RTC, hotplug/reset and error reporting. | Each driver tested through the guest; no host input shortcut. Verify non-default stride and 720p, 1080p, 4K changes. |
| WM-01 Shell | Focus, Z-order, capture, resize, snapping, minimize, restore, fullscreen, closing, switcher, dock, taskbar, launcher, notifications, clipboard, accessibility and scaling. | State and pixel assertions agree; recover from compositor/client restart and display resize. |
| NET-01 Network | Guest IP configuration, routing, DNS, TCP, secure TLS, HTTP, redirects, cancellation, bounded response buffering and cache. | Deterministic local origin and separate external HTTPS run, with no host fetch adapter. |
| APP-01 Browser | Load real user process, share engine and UI, input, async navigation, history, layout, JS, paint and surface commits. | Complete §7 on each required renderer. |
| SYS-01 Operation | Service supervision, logs/crash dump, configuration schema, package install/update/rollback, sane defaults and resource limits. | Interrupted update rolls back; previous boot remains usable; restart and diagnostic bundle verified. |

**Separate release claims:** x86 desktop qualification is not general OS completion. Track POSIX/TTY and shell, SSH, containers, web/database services, LLM profiles, audio, suspend/resume and physical GPU/board support separately. For each claimed feature require a named owner, packaged executable, live operation, failure/recovery test and measured resource budget. Repeat the desktop suite on ARM64 and RV64 after x86; never transfer an x86 pass. Declare unsupported hardware explicitly.

## 3. Measurement before optimization

### 3.1 First reproducible run

From a clean checkout, build and admit P3 and its matching runtime by the repository bootstrap process. Verify the admission record, compiler/runtime hashes, firmware, image and font inputs. Use an isolated output directory per run. Existing entry points, not a claim these have run:

```sh
: "${SIMPLE_BIN:?set absolute path to the admitted compiler}"
export SIMPLE_BIN
export BUILD_DIR="$PWD/build/wm-review/$(date -u +%Y%m%dT%H%M%SZ)-$$"
mkdir -p "$BUILD_DIR"
export REPORT_PATH="$BUILD_DIR/report.md"
sh scripts/check/check-simpleos-x86-64-wm-render-event-evidence.shs
```

This [compatibility wrapper](https://github.com/ormastes/simple/blob/7fdca2b42f1348f4fb52440d669719c84ad9bc19/scripts/check/check-simpleos-x86-64-wm-render-event-evidence.shs) delegates to the canonical fullscreen check. Inspect its generated command, actual mode and backend. A passing run establishes only the assertions it executes. Extend the owner rather than claiming it measures FPS. Run the [behavior suite](https://github.com/ormastes/simple/blob/7fdca2b42f1348f4fb52440d669719c84ad9bc19/test/03_system/os/wm/simpleos_wm_behavior_evidence_spec.spl) and retain host-fixture and live-guest results separately.

### 3.2 Proposed reference environment

Start with Linux x86-64, KVM, q35 machine version pinned, 4 vCPUs, 4 GiB RAM, OVMF, identical fresh disk overlays, 60 Hz display target. Repeat CPU-only under TCG with a pinned emulated CPU model and separate baseline. Do not mix TCG/KVM results. Record CPU model/features, power policy, host load, QEMU version/argv, vCPU affinity, GPU/driver, display mode/DPI, theme, image hashes and network mode. Use the same virtual display where feasible; when devices differ, show that difference in results. Run headless throughput and visible presentation separately.

| ID | Guest rendering | Configuration evidence |
|---|---|---|
| C0 | Scalar full redraw | SIMD off, no host daemon or GPU bridge, full damage; correctness oracle |
| C1 | SIMD full redraw | Same workload, SSE2 baseline and optional detected AVX2; count actual dispatches |
| C2 | SIMD retained | Production damage tracking, partial present, identical scene; compare to C0 |
| H1 | Host GPU | Guest Draw IR → shared memory → Vulkan daemon → verified display; guest Venus disabled |
| V1 | Guest Vulkan | Guest API/driver → virtio-gpu Venus → host renderer; custom daemon disabled |

Run C0–C2 at 720p, 1080p and 4K, H1/V1 at least 1080p and 4K. 8K is optional capacity research. Include both forced full-screen changes and ordinary partial activity; a stationary desktop is not an FPS workload.

### 3.3 Workloads and instrumentation

For each active row: perform three independent boots, discard 60 warmup frames per boot, then collect at least 600 **distinct completed presentations** per workload per boot. Use fixed scene seeds and input timestamps independent of render speed. Stop at a declared timeout, retain partial data and mark incomplete. Never omit a slow run. For sustained pacing, add a fixed 60-second replay and report missed deadlines even when no new frame arrives.

| Workload | Stimulus and correctness oracle |
|---|---|
| W0 Idle | 60 s after settle, notifications/clock changes accounted for; measure wakeups, CPU and redundant presents, not FPS. |
| W1 Full CPU GUI | Three real windows: terminal, animated GUI and scrolling local browser. Change full background each tick; require real glyphs, images, shadows, transparent overlap and taskbar. Compare fixed frames against scalar oracle. |
| W2 Interactive | Drag a translucent window across two others, resize continuously, cross screen edge, release outside, snap and restore. Check old exposure, cursor trail and final geometry. |
| W3 Input under load | Type while browser scrolls and terminal updates. Exercise focus swaps and key repeat; assert exact final text and no lost transitions. |
| W4 Lifecycle | 100 fullscreen/restore pairs and 1,000 open/close cycles. Track handles, live pages, GPU allocations and latency slope. |
| W5 Effects | Repeat fixed animation with glass on/off, fixed timestamps at start/middle/end, verify blur halo, occlusion and reduced-motion mode. |
| W6 Network | Local deterministic HTTPS and Google separately. Report network time apart from dispatch, layout, raster and present. Do not compare live-site FPS across changing content. |

**Trace contract:** preallocate bounded per-CPU binary trace rings. Record run ID, monotonic timestamp, event sequence/range, device, target window, scene/surface generation, frame ID, backend, damage pixels, bytes copied, submit/fence IDs and status. Count overflow; invalidate incomplete traces. Drain in batches outside the hot loop. Measure instrumented versus uninstrumented overhead. Do not stream serial text or QMP screenshots per frame.

- Timestamp guest ingress, dequeue, route, client receipt, state mutation, content commit, scene build, raster start/end, submit, completion and display handoff. Track presentation feedback separately. Never equate a submitted command with a displayed frame.
- Use one calibrated monotonic clock per latency calculation. For host injection to host visible update use host timestamps at both ends, correlated by IDs or a controlled visual marker. If scanout feedback is unavailable, label guest completion as **input-to-commit**, not input-to-visible. Validate sampled screen changes with QMP and a visible-window run; physical input requires operator attestation.
- FPS = (distinct presents − 1) / seconds between first and last. Report frame intervals and input latency p50/p95/p99/max, nearest-rank, per boot. Include deadline misses, repeated/stale frames, coalescing, queue peaks, CPU time per frame, GPU time, host RSS, guest high-water/live bytes and memory slope. No average of percentiles.
- Record guest CPU time separately from QEMU host CPU. Report measured copy bytes, not inferred bandwidth only. A 32-bit 4K surface is 31.64 MiB; one extra full copy at 60 Hz moves 1.99 GB/s of payload, roughly 3.98 GB/s read plus write before cache effects. This is arithmetic, not a measured bottleneck.

### 3.4 Proposed gates and results sheet

Targets below are engineering goals on the pinned KVM host, not projections. Calibrate against the first clean baseline without retroactively passing failed runs. Keep TCG correctness mandatory and performance separately trended.

| Active workload | Sustained FPS floor | p95 frame interval | p95 ingress → confirmed present |
|---|---:|---:|---:|
| C2 1080p interactive | 55 | 20 ms | 33.4 ms |
| C2 4K interactive and C1 1080p full redraw | 29 | 33.4 ms | 33.4 ms |
| H1 / V1 1080p and 4K interactive | 58 | 16.7 ms | 33.4 ms; stretch 16.7 ms |
| C0 diagnostics, C1 4K full redraw | report actual | report actual | report actual |

Require zero lost discrete events or stale presents, no unexplained idle redraw, no sustained live-memory growth after warmup and no crash during a 24-hour mixed soak. Measure a 1-hour soak nightly. Report each row independently. The [existing admission contract](https://github.com/ormastes/simple/blob/7fdca2b42f1348f4fb52440d669719c84ad9bc19/src/os/compositor/wm_production_acceptance.spl) also enforces 30 s boot, 33.4 ms p95 frame and input, 256 MiB guest heap high-water, nonpositive heap delta and 10–256 samples. Preserve those checks: add a versioned long-run schema or validate **all** consecutive 200-frame windows plus the full distribution. Do not truncate to a favorable window. Keep the required physical-input run separate from QMP automation.

| Run | Current FPS / p95 / latency | Evidence needed |
|---|---|---|
| C0/C1/C2 KVM and TCG | Not measured | Raw samples per mode, correctness captures, copy and SIMD counters |
| H1 | Not measured | Matched daemon and guest completion, pixels, timings |
| V1 | Not measured; backend incomplete | Negotiated guest device, submission, fence, scanout |
| Google | Not run | Guest process/network record, semantic checks, correlated screenshots |

## 4. CPU rendering improvement sequence

Use [frame pacer](https://github.com/ormastes/simple/blob/7fdca2b42f1348f4fb52440d669719c84ad9bc19/src/os/compositor/frame_pacer.spl), dirty_rect, perf_counters, baremetal_wm_present_owner and [frame executor](https://github.com/ormastes/simple/blob/7fdca2b42f1348f4fb52440d669719c84ad9bc19/src/os/compositor/engine2d_wm_frame_executor.spl) as integration points. Confirm each is actually called by the selected desktop build.

1. **Measure expensive stages.** Compare C0/C1/C2 on W1 and W2. If only W2 is slow inspect old/new damage, invalidation and queue delays; if W1 is slow inspect raster, text and bytes moved. If guest commit is fast but host display lags, investigate scanout before changing Engine2D.
2. **Remove allocation churn.** Keep per-window retained surfaces, fixed reusable frame buffers and bounded frame arenas retired after fences. Use generation-tagged handles. Cache font face bytes, glyph atlases, shaping and static decoration by DPI/theme/font revision. Verify real selected fonts including Hangul; count fallback. Never reparse an unchanged page for window motion.
3. **Minimize pixel work.** Track old and new extents plus shadows/blur radius, clip to viewport, subtract fully opaque coverage, merge tiles and use calibrated full redraw threshold. Preserve damage until successful present. Repair buffer age or force full repaint after resize/reset. Compare every scripted checkpoint with full redraw.
4. **Optimize hot loops.** Use contiguous spans, pitch-aware copies, SIMD fill/blend/blit with aligned and tail cases. Prefer cacheable composition plus streaming damaged transfers over repeated framebuffer reads. Benchmark direct writes against staging; do not assume MMIO is faster. Partition independent tiles only if scheduling overhead is measured lower.
5. **Pace frames.** Replace integer millisecond frame intervals where active with absolute monotonic deadlines and fractional remainder or presentation feedback. Avoid drift from 1000/60 truncation. Wake on input, damage, timers or fence completion; sleep when idle. Limit queued frames, prioritize input and discard superseded visual work, never discrete events.

Accept an optimization only after paired runs with matching output, no unexplained memory or storage growth, and improvement larger than observed noise. Investigate a reproducible >5% p95 regression; retain raw before/after runs and revert if unresolved.

## 5. Event handling design and checks

Use one authoritative event stream per seat. Preserve device order and decoder state across partial packets. Route to the topmost eligible window after scale/coordinate conversion. Pointer down establishes capture; release, cancellation, device loss or destruction clears it. Route keyboard to current focus, separate physical keys from text commits, clear modifiers on focus loss. Handle IME composition without double insertion.

Replace unbounded polling or tick-count waits found hot in traces with readiness notifications, monotonic deadlines and bounded work per dispatch. Only combine adjacent compatible motion events for the same capture and target; preserve total wheel movement. Reserve queue capacity for edges, apply backpressure and explicitly resynchronize on device overflow. Browser/network/GPU waits cannot hold the WM lock. Publish immutable scene snapshots; only the WM mutates focus and stacking.

| SSpec case | Required assertions |
|---|---|
| EVT-01 | Split PS/2 packets, interleave keyboard bytes, repeat with VirtIO; no partial state loss or duplicate delivery. |
| EVT-02 | Overlap, focus, drag outside, release, close captured client; correct target, final coordinates, no stuck capture. |
| EVT-03 | F11 down/up, Alt-Tab, Ctrl down/up, repeat, focus loss, typed ASCII and Korean commit; exact state and text. |
| EVT-04 | Wheel and click during resize at 1×, 1.5×, 2×, 3×; browser DOM target and screen position agree. |
| EVT-05 | 1,000 Hz motion for 60 s with button edges, slow client, delayed GPU and pending HTTP; compare sent/decoded/delivered sequence accounting and p99. |
| EVT-06 | Repeat 4K pointer release 100 times with cold/warm fonts; force delayed app response and stale generation; reject stale frame and retain focus. |

Drive QMP input-send-event through emulated hardware, not direct WM calls. Use at least 30 isolated inputs for smoke and 1,000 causal input samples for tail latency. For nonvisual key-up, verify state and next dependent visible action rather than requiring unrelated pixel changes. Run the full ordered sequence in wm_production_acceptance.spl plus a visible physical-input session. Keep original host fixture tests as fast regressions.

## 6. Two GPU paths, two independent proofs

### H1 — host GPU offload

Extend the existing SimpleOS GPU host daemon, shared-memory protocol and x86 host Vulkan pixel gate. Negotiate protocol version, device/backend, formats, limits and capabilities. Use bounded staging slots and retained image IDs keyed by generation. Submit changed Draw IR and missing resources only; track ownership from free → encoding → submitted → completed → presented → retired. A slot is reusable only when all consumers release it. Fence wait must not block input.

Match guest and daemon frame/submit/fence IDs and verify non-software device identity, completion and changed guest-visible pixels. Measure serialization, upload, execution, readback and present independently. Start with correct bounded readback, then test damage-only transfer and shared surfaces where supported. Kill/restart the daemon mid-drag; reject stale completions and rebuild resources. Strict H1 fails if the daemon is missing; an explicit recovery-mode CPU fallback is useful but never counts as H1.

### V1 — Vulkan issued by SimpleOS

QEMU supports Venus via virtio-gpu, but enabling the host device does not supply a SimpleOS guest driver. Venus is virtualized Vulkan, not direct physical GPU passthrough and not the custom H1 daemon. Use a known-good guest as a host capability control only.

1. Preflight QEMU device properties, virglrenderer Venus support, host Vulkan driver, usable render device, host-visible memory and compatible display. Example device fragment from [QEMU virtio-gpu documentation](https://www.qemu.org/docs/master/system/devices/virtio/virtio-gpu.html): `-device virtio-gpu-gl,hostmem=8G,blob=true,venus=true`. Adjust hostmem to the test machine; configure compatible GL display, eliminate ambiguous competing scanouts and record actual device selection. This fragment alone is not a launch command.
2. Implement or reuse guest VirtIO PCI discovery, feature negotiation, DMA buffers, control/cursor queues, interrupts, display modes and reset. Prove CPU-backed 2D scanout first. Then negotiate the Venus capset, context, blob resources, mappings, synchronization and command transport.
3. Choose a maintained compatible guest Venus implementation where ABI/dependencies permit, otherwise implement a version-pinned Simple transport and explicit Vulkan subset. Start with device enumeration, memory, command buffers, transfer, synchronization, clear/triangle and readback. Test unsupported features explicitly. Do not claim full Vulkan conformance from a WM subset.
4. Bind Engine2D pipelines for premultiplied alpha, clipping, images, glyphs, gradients, shadows and glass. Connect rendered images to display through supported scanout or a declared copy path. Count CPU raster fallback separately. Enable availability only after a live session and passing probe.
5. With H1 off, prove guest API calls, device-backed submissions, fence completion and matching scanout. Compare deterministic pixels to C0, with predeclared bounded tolerances for antialiasing only. Test device loss, mode change and disabled Venus. Strict V1 must fail without Venus; record recovery separately.

Run H1 and V1 with identical content and independent backend counters. Neither GPU path is automatically faster than CPU on small updates. Select a default only after comparing p95 latency, CPU time and memory on the same host.

## 7. Release gate: search Google from Simple Browser inside SimpleOS

**Required outcome — E2E-SEARCH-01:** Starting from a cold x86-64 QEMU boot, a user launches Simple Browser, submits two different multiword Google searches, reads and scrolls the results, saves a bookmark, and finds it after reboot. Run the entire scenario separately on CPU/SIMD (C2), host GPU (H1) and guest Vulkan (V1). Opening the homepage, typing without submitting, or showing suggestions never qualifies.

### One continuous desktop session plus a persistence reboot

Use a fresh writable guest disk overlay per renderer. Keep it across the reboot within that run. Use a disposable signed-out browser profile. Run through the visible QEMU window with a physical mouse and keyboard for release acceptance. QMP replay through emulated devices is a separate regression test. Do not inject DOM values, call the search API, open a prebuilt results URL, use clipboard paste, fetch on the host, or substitute a screenshot. DOM inspection is read-only for assertions.

| Step | User action | Required observation |
|---|---|---|
| S1 · Filesystem | Boot via OVMF from the NVMe disk. Open the guest file manager, create a test folder and save a short text file with a unique run token using the editor. Rename, close and reopen it. | Record the mounted volume, filesystem type and writable path. Read back the exact bytes through guest VFS. Verify the boot/app volume and writable profile separately if different. A RAM-only filesystem is insufficient. |
| S2 · GUI | Click the dock icon, drag the browser by its title bar, resize it, then click the address bar. | Guest loader starts the browser process and reads installed resources, fonts and CA data. The correct window gains focus; pointer release ends capture; layout and hit testing follow the new bounds. |
| S3 · Network | Type https://google.com/ using the guest keyboard and press Enter. | Guest DNS, connection, verified TLS, redirects and document load succeed. A visible search field accepts focus. Correlate the window with the guest process and network request. |
| S4 · Keyboard submission | Click the search field, type “QEMU virtual machinex”, press Backspace, confirm “QEMU virtual machine”, then press Enter. | Exactly one intended search is submitted. Correlate the key event to a new search request, response, updated result content and presented frame. Suggestions do not count. |
| S5 · Mouse and results | Read a visible result, scroll down and back with the wheel, click an appropriate non-ad documentation result and use Back. | Results contain the submitted query and at least one rendered, hit-testable organic result title/link. Scrolling moves content, the clicked link navigates to the selected destination, and Back restores the first query. Record any external destination failure separately. |
| S6 · Mouse submission | Select the old text with Ctrl+A in the field, type “Vulkan graphics API” and click the visible Google search control. | A second search completes without pressing Enter. Verify the new query, corresponding response and changed visible result titles/links, not just a repainted search box. Do not pin ranking, English labels, page hashes or CSS class names. |
| S7 · Persistence | Bookmark the second results page with a unique run label. Close the browser normally, reboot the same disk, reopen the text file and launch Simple Browser again. | Verify file bytes, bookmark title and destination after restart, not from restored RAM. Confirm the browser profile was written and read by the guest. Delete the test file and bookmark; verify removal after relaunch. |

**Filesystem scope:** exercise the planned NVMe/FAT32 boot path and the actual configured writable data filesystem. If NVFS or DBFS is a supported profile, rerun S1/S7 on each claimed configuration and report them separately. One filesystem passing does not certify the others. Add guest VFS tests for create, write, flush, close, reopen, directory listing, rename, delete, full disk and read-only errors. A read-only failure must not display a false “saved” confirmation.

**Evidence and timing:** give each search a distinct action ID. Join device → focused widget → submit → guest request/response → DOM revision → surface → present. Retain sanitized screenshots for homepage, both results pages, scrolled state and post-reboot bookmark. Measure submit-to-first-visible-feedback, submit-to-usable-results and response-to-results-paint separately. A reused HTTPS connection need not repeat DNS/TLS. While the response is pending, drag another window and type in the editor; verify no frozen desktop, misrouted keys or lost releases. Report both searches individually, not a p95 from two samples.

**Regression controls:** use a controlled HTTPS search fixture for repeated CI runs and simulated slow responses. Disconnect the guest network before a fresh uncached query, check a visible error and responsive WM, reconnect and retry. Return mismatched results and a stale first response in the fixture; the checker must reject both. A controlled run is never a live Google pass. If a consent screen, challenge or external restriction prevents completion, report the last completed step and leave the release gate pending.

### Implementation ladder

1. **Process:** prove P3 can build a Simple userland hello ELF, stage it on the boot disk and launch it via the real loader. Verify PID, user execution, VFS reads, IPC, exit and cleanup. If missing, complete the user ABI and runtime before browser packaging. Reconcile /usr/bin/simple-browser with the existing /sys/apps/simple_browser application identity using one manifest and launcher. Do not spawn a kernel entry as a user program.
2. **Window:** attach an app-owned WM surface, content revisions, input channel and resize acknowledgement. Reuse shared browser navigation, parser, style, layout, JS and paint libraries with guest filesystem, networking, time and font adapters. Replace the bounded [demo panel](https://github.com/ormastes/simple/blob/7fdca2b42f1348f4fb52440d669719c84ad9bc19/src/os/compositor/simple_web_qemu_panel.spl) in the production flow, retain it for diagnostics.
3. **Network:** configure guest egress through QEMU networking, validate guest DNS and TCP independently, provision correct time and a maintained CA store, verify hostname, certificate chain, validity and SNI. Negotiate only implemented protocols; support HTTP/1.1 initially, add HTTP/2 as needed. Handle redirects, compression, cookies, Unicode, resource deadlines, cancellation and bounded retries. Never disable TLS verification to pass.
4. **Interactive page:** provide asynchronous fetch and incremental parsing, stylesheet/font/image loading, DOM events, form controls, JS tasks and microtasks, layout invalidation, scroll and paint. Bound JS work so the desktop can still switch windows. Maintain origin and process separation; test an unprivileged fresh profile, no personal account.
5. **Test progression:** packaged local page → controlled HTTP origin → controlled HTTPS origin with redirects and a JS-updated search field → public Google. For the controlled test use a per-run random visible token and assert it in response, DOM and screenshot. Reject expired or wrong-host test certificates with a visible error. Exercise offline mode and navigation cancellation.

### Live verdicts

| Result | Conditions |
|---|---|
| PASS-SEARCH | All S1–S7 pass for the named renderer with physical input and live Google results. Require three independent renderer passes for M4. |
| PARTIAL | Homepage, typed text, only one completed search, QMP-only evidence or missing reboot proof. Not a release pass. |
| PARTIAL-CONSENT | Genuine regional consent page reached. Record connectivity separately; no automatic consent, no search-page pass. |
| BLOCKED-EXTERNAL | External policy, restricted egress, rate limit or challenge positively identified. Stop, retain redacted evidence and retry only in an authorized environment. |
| FAIL | Guest DNS/TLS failure on a working test network, blank/stale page, missing essential resources, wrong input target, crash, local substitute or incorrect backend. |
| NOT-RUN | Prerequisite or runner missing. Never convert this to success. |

Capture cold and warm navigation times, DNS/connect/TLS, first byte, first useful paint, usable search field, resource failures and interaction latency. Use a fresh live session with cache disabled for the cold proof. Record sanitized origins/statuses, process and surface IDs, backend, screenshot hashes and timing; omit cookies, credentials and personal content. Use the controlled origin for repeatable performance comparisons. A Google homepage pass does not establish general web compatibility.

## 8. Delivery order, CI and closure

| Milestone | Dependencies | Definition of done |
|---|---|---|
| M0 Evidence baseline | P3, host preflight | Boot production shell, retain first C0/C1/C2 measurements or exact first blocker; implement missing measurement helpers. |
| M1 Desktop correctness | M0 | OS-01–04 desktop dependencies, WM-01, EVT-01–06, validated 4K restore and guest browser process. |
| M2 CPU optimization | M0 baseline; M1 for exit | Profile-ranked changes with paired reports; C2 targets, deterministic pixels and one-hour soak pass. |
| M3a Host offload | M0 protocol and scene | H1 strict positive/negative runs and CPU comparison. |
| M3b Guest Vulkan | M0 device inventory | V1 driver → probe → WM → recovery, independent of H1. |
| M3c Browser | OS-01/03/04, NET-01 | Local and HTTPS tests then E2E-SEARCH-01 on C2. Can proceed alongside GPU work. |
| M4 Desktop release | M1–M3 | C2, H1 and V1 each achieve PASS-SEARCH and pass desktop and event tests; visible physical-input session, 24-hour soak, upgrade/rollback and reproducible evidence. |
| M5 Wider OS | Feature-specific dependencies | Independent service and platform matrices, explicit remaining exclusions, release ledger reconciled. |

**Proposed SSpec additions:** extend test/03_system/os/wm with guest_frame_pacing, event_trace_replay, gpu_backend_identity and desktop_soak specs; add simple_browser_guest_https and simple_browser_google_live, guest_vfs_reboot_persistence and browser_search_input_correlation under test/03_system/app. Keep reusable collectors under the existing QEMU harness and Simple code; retain SHS launchers as thin adapters. Proposed names are not existing commands.

- **PR:** unit/property tests for damage, clipping, focus, queue ordering, IPC generations, fence reuse, URL resolution and cancellation; software oracle and short deterministic boot where available.
- **Nightly:** pinned KVM and TCG runs, full performance matrix, controlled HTTPS, GPU negative controls and one-hour soak. Schedule public-site checks separately at low frequency.
- **Release:** clean P3 rebuild, three independent boots per performance row, operator-attested input, live browser on each renderer, 24-hour stress and cleanup. Do not substitute a classifier self-test, host fixture or historical report.
- **Formal checks:** model focus/capture and bounded queue transitions, buffer retirement and device reset in TLA+; verify no reuse before completion, no stale generation displayed and eventual release under explicit fairness assumptions. Use Lean 4 for rectangle clipping, damage coverage, buffer-offset bounds and sequence ordering. Replay counterexamples as SSpec regressions. Proofs complement rather than replace runtime tests.
- **Evidence bundle:** build/wm-qualification/<commit>/<run>/<backend>/<workload>/ containing manifest.sdn, timings, traces, serial and QMP logs, selected captures, memory series, diagnostics and verdict. Hash artifacts. Store exact failure stage, owner, reproduction and regression spec against each bug/TODO. Close only after a fresh pass on the affected path. Distinguish blocked environment, implementation missing, performance miss and failed correctness.

**First review question:** for the same W1/W2 scene, what are C1 and C2 frame p95, visible input p95, time in guest raster versus present, copied bytes and live memory after 600 frames? Until those rows exist, neither a CPU speed claim nor a GPU speedup claim is defensible.

### External implementation references

- [QEMU VirtIO GPU and Venus prerequisites](https://www.qemu.org/docs/master/system/devices/virtio/virtio-gpu.html)
- [QMP reference: input-send-event and screendump](https://www.qemu.org/docs/master/interop/qemu-qmp-ref.html)
- [QEMU 9.2 Vulkan virtualization announcement](https://www.qemu.org/2024/12/11/qemu-9-2-0/)
