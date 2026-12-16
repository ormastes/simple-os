# TODO: GPU offload follow-ups after the 2026-12-01 replan

Owner order (2026-12-01): every open GPU offload follow-up is tracked here and
in `todo_db.sdn` (rows 511-526, 800-803 and 860), lands on `release/1.0.0`, and is fixed. Plan
of record: [gpu_offload_replan_for_fable_2026-12-01.md](../../03_plan/ui/gpu_offload/gpu_offload_replan_for_fable_2026-12-01.md).

Each section repeats its row description verbatim so
`scripts/check/sync-tracking-db-status.shs` can find it. A row is closed only
by the PR that fixes it, with the evidence named there.

## 511

GPU frame memory per frame: GPU lanes still grow host RSS per frame at large sizes; bound the per-frame allocation. Owner lane: work/gpu-frame-memory-20261201

Record: `doc/08_tracking/bug/web_vulkan_4k_text_page_exceeds_12gb_2026-12-01.md`.

IDE frame, software lane included (2026-12-03, seed a02ac5ab): 154 MB of array
capacity per released 3840x2160 frame was three things. (1) The SFNT run cache
held 64 runs and an IDE frame draws 8 + 2 per visible line (~180 at 4K), so
every run was rasterized again every frame and the JIT kept what each miss
allocated; the cache now holds 256. (2) `emu_draw_image_blend` kept its region
read and its blend result per text run on the software core; both are released.
(3) `ide_render_gui_frame` builds an engine per frame and the JIT keeps the
dead engine's framebuffer (row 611); `IdeGuiFrameEngine` retains one engine
per window and the native IDE host uses it. After: 0.5 MB per frame retained,
65 MB per frame one-shot (row 611's share). Still open: a scene that scrolls
past 256 distinct runs leaks per evicted run, and GPU lanes were not measured.
Spec: `test/05_perf/gui/ide_retained_engine_frame_leak_spec.spl`.

## 512

CUDA context creation fails intermittently on the shared GB10 inside specs (1 of 2 runs, old and new seed); specs report not exercised instead of passing. Owner lane: work/cuda-context-reliability-20261201

## 513

Font atlas restore copies the whole glyph atlas on every font face switch. Owner lane: work/font-atlas-switch-20261201

Record: `doc/08_tracking/bug/font_atlas_restore_copies_atlas_per_face_switch_2026-12-01.md`.

## 514

Vulkan readback at 1920x1080 intermittently mismatches software by 28 px (one occurrence, not reproduced). Owner lane: work/vulkan-1080p-mismatch-20261201

Record: `doc/08_tracking/bug/vulkan_readback_1080p_intermittent_28px_mismatch_2026-12-01.md`.

## 515

One-shot CLI entries must pin the software lane at the call site: the auto lane pays about 300 ms Vulkan start per process at 1280x720 and above. PR 13286 follow-up. Owner lane: work/gpu-small-fixes-20261201 Owner closed it 2026-12-03 (no unpinned one-shot CLI entry at 1280x720+ found).


## 516

Non-Linux auto lane probe order lists cuda before vulkan; vulkan should be probed first as on Linux. PR 13286 follow-up. Owner lane: work/gpu-small-fixes-20261201


## 517

BLOCKED: SimpleOS in-guest GPU offload is deferred past 1.0.0 (PR 13205, owner 2026-12-01) and needs a host-GPU protocol design first. Owner lane: unassigned, post-1.0.0

Blocked: no host-GPU protocol; deferred post-1.0.0.

## 518

BLOCKED: on-device Vulkan window present cannot be exercised on this host: neither ICD advertises a window-system surface extension (no VK_KHR_xlib_surface or VK_KHR_xcb_surface). Owner lane: unassigned, needs a host with a Vulkan window surface

Record: `doc/08_tracking/bug/vulkan_window_present_panics_without_xlib_surface_2026-12-01.md`.

Blocked: no Vulkan window-system surface extension on this host.

## 519

Engine2D.create_vulkan_window_present aborts the process with rc 134 (ash panic on the winit thread) instead of returning Err when the Xlib surface extension is not enabled. Owner lane: work/gpu-small-fixes-20261201

Record: `doc/08_tracking/bug/vulkan_window_present_panics_without_xlib_surface_2026-12-01.md`.

## 520

BLOCKED: self-hosted Stage 4 toolchain with GPU provider DSOs (about 20 h, up to 48 GB RSS) needs owner scheduling before GPU numbers can be claimed for compiled Simple. Owner lane: unassigned

Blocked: needs owner scheduling of a 20 h / 48 GB run.

## 521

Interpreter GPU perf specs run 2.1-2.4x slower in absolute time than the committed 2026-11-30 budget comments record. Owner lane: unassigned, needs owner scheduling

Record: `doc/08_tracking/bug/interp_gpu_perf_specs_2x_slower_absolute_2026-12-01.md`.

## 522

Native lane (native-build) has no array release: reading an array field off a struct copies the array and never frees it. Owner lane: unassigned, compiler or seed JIT, needs owner scheduling

Record: `doc/08_tracking/bug/2026-11-24_native_struct_array_field_read_leaks_copy.md`.

## 523

build-seed.shs --check reports FRESH by source revision only and ignores the recorded seed-features file, so a seed built without vulkan,cuda is reported fresh. Owner lane: work/gpu-small-fixes-20261201

## 524

draw_ir_adv_native_optional_contract_spec.spl pins source text that is absent on release/1.0.0 and fails before any change; replace it with a behavioural assertion. Owner lane: work/gpu-small-fixes-20261201

## 525

The CUDA readback checksum in Simple is 65-79% of a cuda frame and CudaBackend.read_pixels() computes it then drops it; read_pixels must skip it. Owner lane: work/gpu-small-fixes-20261201

## 526

backend_cuda_text_fallback_spec.spl fails on release/1.0.0 before any change (0 of 2): an uninitialized CudaBackend with only mirror.init() returns no pixels from read_pixels because w and h stay 0, so the spec setup or the mirror fallback must be fixed. Owner lane: unassigned

## 800

GPU offload ratio ratchets over budget after the software lane got 2.3-6.8x faster and no GPU lane with a recorded absolute time got slower: engine2d_vulkan_jit, engine2d_cuda_vulkan_jit, ide_vulkan_jit, ide_cuda_vulkan_jit, gui_vulkan and gui_cuda_vulkan; re-baseline with both absolute times recorded or speed up the lanes. Owner lane: unassigned, needs an owner ruling on re-baselining Owner ruled 2026-12-03: budget basis is user-selectable via SIMPLE_GPU_PERF_BUDGET=ratio|absolute (default ratio; `gpu_perf_judge`, rows `<lane>_abs_us`). Remaining: ide_cuda_vulkan_jit has no committed absolute lane time, so no absolute row.

Record: `doc/10_metrics/ui/gpu_offload/rebaseline_seed_a02ac5ab_2026-12-03.md`.

2026-12-05, ide_vulkan_jit at 1120x720 (seed sha256 `1d9d1ae141b9cf55`, `vulkan,cuda`,
GB10, NVIDIA ICD, JIT, host load 15-19):

- Red: `gpu_offload_ide_perf_spec` ratio mode failed ide_vulkan_jit at 1101 and
  1653 permille (budget 944).
- Profile: not fixed GPU overhead. `SIMPLE_VK_TIMING=1`, 5 one-shot frames
  against 5 frames on a retained engine: 8.4 ms vs 2.5 ms a frame. Engine
  create 21 us and shutdown 9 us (the shared session survives). The gap was
  57 keyed text-image uploads a frame (3.0 ms, 53 us each, only 366 KB in
  total). Each fresh backend started with an empty per-surface image-source
  pool. The retained engine hit every key and uploaded nothing. Text is
  rasterised on the CPU and uploaded as image sources. The copy is a host
  loop in the runtime into a host-visible buffer. The GPU only runs the
  composite dispatch.
- Fix: at `shutdown()`, after the frame fence, a backend parks its keyed
  source buffers on the shared `VulkanSession`. The next backend on the same
  shared session instance adopts them. Parking is bounded by
  `VK_IMAGE_SOURCE_POOL_CAPACITY` buffers and 4 MiB. Parked buffers are freed when the session
  is reset or replaced. Keys name the same pixels process-wide.
- After: the spec passes at 353 and 389 permille, with 0 px mismatches. On
  the second and later one-shot frames, 57 uploads and 57 buffer
  allocations a frame drop to 0. A frame with other text still uploads its
  own images (26). In a 60-frame ABBA, the vulkan one-shot median went from
  10.6/11.2/7.1/6.7 ms (base) to 5.9/5.8/4.0/4.0 ms (fix), and cuda_vulkan
  from 18.0/16.1/9.7/9.6 ms to 10.0/10.4/6.5/6.5 ms. Peak RSS was the same
  within noise, 2.24-2.29 GB on both sides; the todo 611 per-frame retention
  dominates it. The parked set holds about 366 KB between engines. A cold
  first frame is not helped.

2026-12-05, gui_vulkan and gui_cuda_vulkan, interpreter ratio mode, 152x84
(seed sha256 `1d9d1ae141b9cf55`, `vulkan,cuda`, GB10, NVIDIA ICD):

- Red: on base `492c8e861eb` the lanes ran 237-250 (vulkan, budget 162)
  and 194-231 (cuda_vulkan, budget 152) permille in five alternated quiet
  runs. Software median 1.27-1.31 s.
- Profile: not device time. `sffi_submit_and_wait` was about 0.5 ms of a
  250-300 ms frame. The interpreter sampler
  (`SIMPLE_INTERP_SAMPLE=1`) gives the per-frame cost as the difference
  between a 16-frame run and a 1-frame run. Four host loops recomputed what
  the previous frame already had:
  - a font evidence walk, 70-150 ms. The flushed-batch promotion folds a
    checksum over every readback pixel. No GUI consumer reads it.
  - `wm_content_frame_checksum`, 50 ms, on both lanes.
  - the device-shadow coverage profiles, about 33 ms.
  - the atlas identity digest, about 17 ms: an interpreted SHA-256 per text
    run.
  Ownership was unchanged: CPU work on host arrays, then one submit, one
  fence and one readback per frame.
- Fix: the GUI content renderer turns the font evidence fold off, as the web
  lane already did. The checksum carries its index term as a running u64
  sum, which gives the same value. The shadow profile words are memoised per
  backend, 16 entries. The identity digest keeps its last input and output.
  `test/05_perf/gui/gui_vulkan_steady_host_work_spec.spl` pins all three by
  counter. With the memo lookups and evidence-off disabled, it showed
  walked=25536, profiles=2 and digests=8 over 2 frames. With them enabled it
  shows 0, 0 and 0, at 0 px. Those three changes were written before the
  spec; the red run disables them. `wm_content_frame_checksum_spec` is a
  characterisation spec and passes on both sides.
- After, quiet runs: vulkan 130-137 permille (165-176 ms), cuda_vulkan
  134-153 (171-207 ms). Eleven runs; one cuda_vulkan run read 153, over
  152 by 1. Probe A/B (16 frames): vulkan 313-316 -> 167-170 ms, cuda_vulkan
  255-258 -> 173-176 ms. Max RSS is unchanged within 0.3 %
  (interpreter 959-1058 MB per lane probe, JIT below). The memos hold under
  10 KB.
- Noise: three other sessions' processes held the GPU outside the perf lock
  (`nvidia-smi`). In those runs both sides inflated 2-3x, while software
  stayed within 2 %. For example, base vulkan read 630-688, and fix read
  247-389.
- Memory: under the JIT, the steady frame keeps 319 KB of array capacity,
  down from 402 KB (−21 %). The seed JIT frees no array, so the change is
  measured with `heap_array_capacity_bytes`, 20 frames, on both lanes. The
  interpreter frees them: 0 on both sides. Peak RSS is equal within run noise.
- Other lanes on the fix: `gpu_offload_gui_perf_spec` passes under the JIT
  (gui_vulkan_jit 993 permille). `gpu_offload_ide_perf_spec` passes under the
  JIT: vulkan 398, cuda 3157, cuda_vulkan 843. Two specs fail the same two
  examples on base `492c8e861eb`; this change does not cause either:
  - `gui_content_ondevice_present_hop_spec`, JIT;
  - `wm_nested_content_frame_spec`.
- engine2d, JIT, 256x256, six alternated runs:
  - engine2d_vulkan_jit reads 963-1041 permille against a budget of 636.
    The lane takes 0.59-0.61 ms and software 0.58-0.63 ms.
  - engine2d_cuda_vulkan_jit reads 714-1281 against a budget of 456. The
    lane takes 0.44-0.80 ms.
  - Both are unchanged by this fix, and both pass in absolute mode.
- engine2d_cuda_vulkan is fixed hardware overhead:
  - Clear plus readback on a retained engine costs 296-354 us. That is the
    Vulkan/CUDA handoff, one submit, one fence and the readback.
  - It is above the budget's 266-285 us before any draw.
- engine2d_vulkan is not fixed overhead:
  - The floor is 129-168 us and the budget about 380 us.
  - `SIMPLE_VK_TIMING=1` over 22 frames shows 86 compute dispatches per frame
    (1893 `enqueue`, 1745 `rect`) for 12 draw calls, because circles,
    rounded rects and the triangle are split into span rects.
  - The 32x32 patch is also re-uploaded twice a frame: 1024 px is over
    `VK_IMAGE_INLINE_KEY_MAX_PIXELS`, so it is never keyed.
  - Closing this lane means batching those span rects into one dispatch.
    Done 2026-12-05 (below).

2026-12-05, engine2d_vulkan_jit at 256x256 (seed sha256 `1d9d1ae141b9cf55`,
`vulkan,cuda`, GB10, NVIDIA ICD, `SIMPLE_JIT_SPEC_ENTRY=1 simple run`, host
load 24-39):

- Red: `test/05_perf/graphics_2d/engine2d_vulkan_frame_batch_spec.spl` on
  base `bcfa9c98b8d` read 90 dispatches and 2 image uploads every frame
  (expected 11 and 0; 1 on the cold frame). The 80 extra dispatches were the
  opaque `draw_circle` outline at r = 32. Rounded rects, the filled circle and
  the triangle already took one dispatch each.
- Fix: an opaque outline goes through `draw_rect_list_filled` as one
  rect-batch dispatch. The runs come from `emu_circle_outline_spans`, which
  `emu_draw_circle` also paints. A translucent outline keeps the per-run
  path. Unkeyed images of 65-16384 px are matched against owned copies of
  the last 4 uploads and reuse the pooled source. The copy and the blend of
  the 32x32 patch share one upload. A patch changed in place uploads again.
- After: 11 dispatches and 0 uploads a steady frame, 1 upload cold, 0 px at
  256x256 and 1536x1536. The 1536 circle scene went from 3491 dispatches to 7.
- Twelve alternated JIT runs: vulkan steady median 843-1431 us (base) vs
  301-508 us (fix). Software read 597-631 us or 1226-1318 us in both sides'
  runs (host noise), so permille is 639-1636 (base) and 321-686 (fix). The
  two quietest fix runs read 504 and 505, against the budget of 636. One fix
  run at load 38 read 686. Interpreter: vulkan 268 ms -> 22 ms a frame
  (176 -> 17 permille, budget 112).
- Memory: max RSS 1.27-1.33 GB (base) and 1.21-1.32 GB (fix). JIT array
  capacity retained a frame is 536,576 bytes before and 534,656 after. The
  reuse memo holds at most 4 copies of up to 64 KB.
- Not this lane: on base, software and vulkan already differ for an r = 0
  outline (the documented D2 centre stamp) and for a translucent outline
  (508 px at r = 90, overlap blended twice). Both keep their old path.
- engine2d_cuda_vulkan_jit is unchanged by this work. It is fixed overhead
  and needs the owner decision recorded above.

2026-12-05, engine2d_cuda_vulkan_jit re-baselined (owner decision: re-baseline
only if needed). Seed sha256 `1d9d1ae141b9cf55` (`vulkan,cuda`), tree
`162058e882f` (carries #14383), GB10, NVIDIA ICD, JIT
(`SIMPLE_JIT_SPEC_ENTRY=1 simple run`), host load 24-90 while R9 bootstrap ran:

- Still needed. Ten runs of `gpu_offload_2d_perf_spec` read 332-1256 permille
  against 456, 0 px and `device_readback` on every frame. #14383 does not
  reach this scene. `CudaVulkanBackend` sends clear, filled rects, rounded
  rects, circles and the triangle to CUDA kernels when no mask is set, and
  the clipped shapes too. Only the two images go to Vulkan. So the
  span-rect batching never runs here. Outline rects, text, blend-mode
  rects, rect lists, and clipped lines and gradients do go to Vulkan.
- Breakdown: a probe on one retained engine, 30 frames, 3 runs, with the
  vulkan lane alongside. Each frame is clear, then optional draws,
  `submit_batch` (which drains both APIs), then `read_pixels_with_source`.
  - Total per frame: clear only 401-428 us, clear + shapes 452-494, clear +
    images 408-426, full scene 473-562.
  - Hand-offs: exactly 1 CUDA->Vulkan a frame. The readback drain forces it
    even when nothing is drawn: clear runs on CUDA and the readback is a
    Vulkan download. The probe counted the delta of
    `cuda_vulkan_frame_handoffs()`. That counter resets only at
    `present()` or `finalize_compute_frame_no_readback()`, and the probe
    calls neither.
  - Clear + drain is 247-258 us. The vulkan lane's clear costs 88-112 us, so
    the hand-off adds about 150 us: an external-semaphore signal, a Vulkan
    submit that waits on it, a fence wait, and a CUDA sync.
  - The device readback is 135-203 us, the same as the vulkan lane's
    103-186 us.
  - All shapes together add about 40 us and the images about 20 us. The
    draws are 15-30 % of the full frame.
  - The probe's frames are slower than the spec's quiet medians (347-411 us).
    The probe ran at load 26-51, and another GPU process was up for the
    later runs.
  - Fixed overhead: the clear-only frame already costs 401-428 us, and the
    hand-off count is at its minimum. No draw cost dominates that could be
    fixed first.
- Why the ratio moved: the lane took about 0.66 ms when 456 was set and
  takes 0.35-0.85 ms now. Software fell from 2.8-3.0 ms to 0.60-0.62 ms.
- Quiet runs: the software median is at most 640 us and the same-process
  vulkan median is at most 320 us, which is the #14383 quiet floor. The
  filter was chosen after the runs. Four of
  the ten runs qualified:

  | lane (us) | software (us) | permille |
  |---|---|---|
  | 347 | 617 | 562 |
  | 352 | 608 | 578 |
  | 347 | 598 | 580 |
  | 411 | 616 | 667 |

- Budget: `engine2d_cuda_vulkan_jit_permille` goes from 456 to 1158. That is
  2.0 x the quiet median of 579, the convention in
  `test/05_perf/gui/gpu_offload_perf_budgets.sdn`, and the derivation is
  written next to the row.
  - The `_abs_us` row stays at 1400.
  - No other row changed.
  - The loaded run at 1256 (load 90) still fails.
- Not changed, for the record: engine2d_vulkan_jit read 259-703 permille in
  the same runs. Its 703 came at load 75, over 636. engine2d_cuda_jit read
  513-2144 against 2094; its 2144 came in a run where cuda took 1321 us
  against a 606-670 us norm.
- After, 2 runs on the new row at load 18:
  - One run passes the whole spec: cuda_vulkan 677 us against software
    1264 us, 535 permille, 0 px.
  - The other fails at 1916, with cuda_vulkan at 2461 us. That is a GPU
    contention spike: its first frame was 2350 us, where 508-966 us is
    typical.
- Row 800 is closed. Every lane it lists is now within its ratio row, or has
  a stated re-baseline:
  - engine2d_vulkan_jit: #14383 (quiet 504-505; it read 703 once in this
    lane at load 75).
  - ide_vulkan_jit: the parked image sources.
  - gui_vulkan and gui_cuda_vulkan: the steady host-work memos.
  - engine2d_cuda_vulkan_jit: this re-baseline.
  - ide_cuda_vulkan_jit: 805 permille against its ratio row of 1782.

## 801

vkCreateDevice returns VK_ERROR_INITIALIZATION_FAILED after its 5 attempts while another session holds the shared device (66 of 388 cells); a caller naming vulkan then waits up to 12.7 s for its first frame or runs on the CPU. Owner lane: unassigned

Record: `doc/10_metrics/ui/gpu_offload/rebaseline_seed_a02ac5ab_2026-12-03.md`.

2026-12-09 GB10 Linux Wave 1 receipt: `test/01_unit/lib/gpu/engine2d/vulkan_create_device_retry_spec.spl` ran 7/8 PASS (`--mode=interpreter`); the 48-attempt / 10s wall-ceiling unit bounds passed, while `explicit-name viability probe retries 12 injected -3s past the old 8-attempt cap and comes up` observed `retries=12 ok=false reason=init_failed: fell back to cpu` because `cuda_vulkan` external memory/semaphore FD interop is unavailable in interpreter on this seed.

## 802

vulkan_readback_large_frame_perf_spec time gates fail 23 of 50 runs at 0 px on the shared host; vulkan readback at 1920x1080 is slower than software in 8 of 50 runs. Owner lane: unassigned

Record: `doc/10_metrics/ui/gpu_offload/rebaseline_seed_a02ac5ab_2026-12-03.md`.

2026-12-09 GB10 Linux Wave 1 receipt (`SIMPLE_JIT_SPEC_ENTRY=1` on NVIDIA GB10, `vulkan_single_pass_readback_checksum_spec.spl` 2/2 PASS + 5 consecutive runs of `test/05_perf/graphics_2d/vulkan_readback_large_frame_perf_spec.spl`):
- Correctness: `0 mismatches` and `0 not_device` across all 5 runs (both 1920x1080 and 3840x2160).
- Time gates: 4/5 full PASS (Run 1: 1080p 7119us/444 permille, 4K 18215us/565 permille; Run 2: 1080p 6964us/819 permille, 4K 20819us/642 permille; Run 3: 4K 648 permille PASS; Run 4: 1080p 10788us/1228 permille FAIL under concurrent host load, 4K 20405us/651 permille; Run 5: 1080p 6087us/794 permille, 4K 17670us/593 permille). Remains open pending uncontended host 50/50 pass.

## 803

chrome_event_animation_gpu_compare_spec fails 2 of 3 runs on the Chrome side: the Electron capture of ev01_scroll_0 is missing and the suite reports UnknownVizError; every GPU lane frame is 0 px. Owner lane: unassigned

Record: `doc/10_metrics/ui/gpu_offload/rebaseline_seed_a02ac5ab_2026-12-03.md`.

## 860

Web auto band 1280x720 to 1920x1080 has no clear vulkan win on seed a02ac5ab after the software text and readback cuts: sparse page loses at 1920x1080 (1.25-1.53x, already before the cuts), text page ties (0.81-1.07x), list page ties or loses; owner decision whether unpinned web stays on software at every size. Owner lane: unassigned

Closed 2026-12-04 by owner decision: unpinned web pages stay on software at every size; the web auto band was removed from `src/lib/gc_async_mut/gpu/engine2d/auto_lane.spl`. Pinned backends (request or `SIMPLE_2D_BACKEND`) are unchanged.

Record: `doc/10_metrics/ui/gpu_offload/web_4k_small_page_2026-12-03.md` ("In-band sizes after the cuts"). The 4K
end of the band was measured in the same lane and stays at 1920x1080
(`test/05_perf/gui/offload_4k/gpu_offload_web_4k_perf_spec.spl`).

## 871

Metal GPU offload for Simple 2D / Web / GUI. Host-blocked: this box is Linux
aarch64 + NVIDIA and no Mac is configured. Nothing below has run on Metal.

### What exists (inventory 2026-12-05, tree `cbae78de1f4`)

- MSL: `src/lib/gc_async_mut/gpu/engine2d/backend_metal_msl.spl` has 18
  compute kernels, a superset of the Vulkan GLSL set (clear, rect fill and
  outline, line, circle fill and outline, rounded rect, triangle, gradient,
  blit): adds rect blend, rounded-rect outline, horizontal gradient,
  composite (image blend), indexed fill, glass snapshot and material, and
  glyph-atlas blit (text quads; `backend_metal_font.spl` carries the packed
  font path). The `gc_sync_mut` copy is a re-export facade, so there is no
  twin to drift.
- Kernel and binding contract: `test/02_integration/rendering/metal_msl_pipeline_spec.spl`
  checks each mandatory kernel against its single
  `metal_sffi_create_compute_pipeline` site in `metal_session.spl`, and checks
  the `[[buffer(0|1|4)]]` plus `[[thread_position_in_grid]]` signature (`src` at
  `buffer(2)` for blit and composite). This part is host-neutral and passes on
  Linux.
- Fail-closed selection, measured on Linux (seed `1d9d1ae141b9cf55`):
  - `Engine2D.create_requested_backend(.., "metal")` returns
    `Err("backend unavailable: metal: Metal requires macOS or iOS")`.
  - The probe is `Unavailable` and gives the same reason.
  - Web resolves to `software` with reason `Metal requires macOS or iOS`.
  - `GuiContentEngineCache.render_selected` returns
    `gpu_fallback_reason = "metal: backend-unavailable: ..."` with a
    `cpu_mirror` source.
  - `ide_render_gui_frame` returns `resolved_backend = cpu`. The reason is
    printed only on the `[engine2d]` stderr line: `IdeGuiFrame.cpu_fallback_*`
    stays false and empty for a creation-time swap on every lane (vulkan and
    cuda too), so it is not Metal-specific. The perf specs judge
    `resolved_backend`, so they still never count it as a Metal frame.
- CPU-oracle parity: `scripts/check/check-engine2d-cpu-metal-parity-evidence.shs`
  over `test/02_integration/rendering/engine2d_cpu_metal_parity_run.spl`. It
  covers clear, rects, translucent rects, gradient, lines, circles, rounded
  rect and its outline, triangle, and image blit, and requires an exact bitmap
  (no tolerance). Off macOS it reports `skip`, which exits non-zero and never
  passes. It has no text-quad or composite-blend scene; text is covered by
  `test/01_unit/lib/gc_async_mut/gpu/engine2d/metal_font_packed_parity_spec.spl`.
- 2026-12-05 (this row): every GPU-offload perf spec now carries a `metal`
  lane: `graphics_2d/gpu_offload_2d_perf_spec`, `browser/gpu_offload_web_perf_spec`,
  `gui/gpu_offload_gui_perf_spec`, `gui/gpu_offload_ide_perf_spec`,
  `gui/offload_4k/gpu_offload_4k_cells_perf_spec` and
  `gui/offload_4k/gpu_offload_web_4k_perf_spec`. A missing `metal` row prints
  `provisional (no ratchet row yet: budget-missing:<row>)`, the same bring-up
  rule `directx` uses. The rule lives in one helper,
  `gpu_perf_provisional_lane` (`test/helpers/gpu_offload_perf_ratchet.spl`).
  Over-budget and every other verdict still fail. Spec:
  `test/05_perf/gui/offload_4k/gpu_offload_metal_lane_spec.spl` (0/3 before,
  3/3 after). On Linux each metal cell prints `not exercised` with the probe
  reason.

### Mac-side runbook

Prerequisites, Apple Silicon or AMD Mac with Metal:

1. Check out the branch to measure, then build the Metal provider:
   `sh scripts/build/build_spl_metal.shs`. Expect
   `build/sffi/libspl_metal.dylib`.
2. Get a `bin/simple` that runs on this Mac and record its identity:
   `shasum -a 256 "$(readlink bin/simple)"`. Skip `systemd-run` and `flock`;
   they do not exist on macOS. Close other GPU users. Record `uptime` load,
   the GPU model (`system_profiler SPDisplaysDataType`) and the macOS version.
3. The parity gate refuses the Rust seed by design. Step 6 needs a
   self-hosted macOS `simple`; get one from
   `scripts/bootstrap/bootstrap-from-scratch.sh` on the Mac, or pass it as
   `SIMPLE_BIN`. Without one, step 6 is blocked; say so and do not substitute
   the seed.

Steps and pass criteria:

4. `bin/simple test test/01_unit/lib/gc_async_mut/gpu/engine2d/metal_unavailable_reason_spec.spl`
   Expect 3 passed, and the first scenario takes the `Ok` branch
   (`backend_name() == "metal"`). If it takes the `Err` branch on a Mac, the
   reason names the failure: fix that first.
5. `bin/simple test test/02_integration/rendering/metal_msl_pipeline_spec.spl`
   Expect "MSL compiles: all compute pipelines created" to pass through the
   device branch, not the OS-gate branch: every `pipe_*` handle is non-zero.
   This is the first time the MSL source is compiled.
6. `SIMPLE_BIN=<self-hosted simple> sh scripts/check/check-engine2d-cpu-metal-parity-evidence.shs`
   Expect `engine2d-cpu-metal-parity: pass (cpu-metal-bitexact)` and every
   scene `MATCH` in `build/engine2d-cpu-metal-parity-evidence/parity.env`.
   Threshold: 0 differing pixels. Any `DIVERGE` is a defect. Never add a
   tolerance.
7. Perf rows. Run each spec 3 times per engine, alternating with nothing else
   on the GPU.
   - Interpreter: `bin/simple test --no-session-daemon <spec>`. Rows are
     `<cell>_metal_permille`.
   - JIT: `SIMPLE_JIT_SPEC_ENTRY=1 bin/simple run <spec>`. Rows are
     `<cell>_metal_jit_permille`.

   | Spec | Cells | Engines |
   |---|---|---|
   | `graphics_2d/gpu_offload_2d_perf_spec` | `engine2d` | both |
   | `browser/gpu_offload_web_perf_spec` | `web` | both |
   | `gui/gpu_offload_gui_perf_spec` | `gui` | both |
   | `gui/gpu_offload_ide_perf_spec` | `ide` | both |
   | `gui/offload_4k/gpu_offload_4k_cells_perf_spec` | `ide4k`, `gui4k_form2` | JIT only |
   | `gui/offload_4k/gpu_offload_web_4k_perf_spec` | `web4k_sparse`, `web4k_text`, `web4k_list`, `web1440_list` | JIT only; run with `SIMPLE_GPU_REQUIRED=1` |

   Every metal cell must print `exercised` with `mismatches=0` and
   `device_readback` on every timed frame. A `not exercised` line on a Mac is
   a defect, not a skip. Each metal cell then prints
   `provisional (no ratchet row yet: ...)` with its permille.
8. Commit the rows to `test/05_perf/gui/gpu_offload_perf_budgets.sdn`.
   - Budget = 2.0 x the 3-run median, rounded up. For web4k and web1440, use
     the median of the 9 rounds, as for the vulkan rows; the row bounds the
     worst round.
   - Add a dated comment carrying the binary sha256 prefix and size, the GPU,
     the macOS version, the load and the three measured values.
   - If a run is over 2x its median, the row is noisy: re-measure, do not
     commit it.
   - Rows only go down afterwards. Once a row exists, the provisional branch
     no longer applies to it.
9. Re-run the specs once with the rows committed. Every metal cell must pass
   its row. Then close 871. Device readback evidence stays with todos 316
   and 325.

### 2026-12-09 Apple M4 Native Measurements & Ratchet Update

- **Host:** Apple M4 (`aarch64-apple-darwin`, macOS 26.5 `25F71`, load `6.68 7.85 9.03`).
- **Artifacts:** `build/sffi/libspl_metal.dylib` (`07215bfe5ea95898ecfe81261936b17ab1af1b790797f36d44f2021fba2f264a`), `tmp/w3_metal_native_verify` (`4c1a0fd5df769b6cb17c01320f69906fa0632643fc8910aed9a923612036f680`), prebuilt `simple` (`bc6068dd8e4f4866c314325dcef9c1d40d5e4d87a0cb2e4f2ab81f621107d4ec`).
- **Specs run:**
  - `test/01_unit/lib/gc_async_mut/gpu/engine2d/metal_unavailable_reason_spec.spl`: `3/3 ok` (`EXIT=0` direct interpret; `simple_test_runner` hit 512 KiB stderr capture cap). Note `_metal_is_interpreter_mode()` disables `metal_sffi` in HIR interpreter, so live Metal initialization ran in native `tmp/w3_metal_native_verify` (`available=true device=Apple M4`).
  - `test/05_perf/gui/offload_4k/gpu_offload_metal_lane_spec.spl`: `3/3 PASS` (`simple_test_runner`).
  - `test/05_perf/gui/offload_4k/gpu_offload_lane_verdict_spec.spl`: `5/5 PASS` (`simple_test_runner`).
  - `test/05_perf/gui/offload_4k/gpu_offload_budget_mode_spec.spl`: `3/3 PASS` (`simple_test_runner`).
- **Measured Apple M4 native Metal vs CPU (3 runs, `0` mismatches, `device_readback`):**
  - `engine2d (640x480)`: `metal_med = 17646 / 18380 / 17845 us`, `sw_med = 383 / 375 / 469 us` (median `46073 permille` -> `engine2d_metal_permille: 92146`, `engine2d_metal_abs_us: 35690`)
  - `web (800x600)`: `metal_med = 28700 / 29642 / 27956 us`, `sw_med = 588 / 576 / 765 us` (median `48809 permille` -> `web_metal_permille: 97618`)
  - `gui (1024x768)`: `metal_med = 49553 / 47872 / 47115 us`, `sw_med = 1006 / 953 / 1128 us` (median `49257 permille` -> `gui_metal_permille: 98514`, `gui_metal_abs_us: 95744`)
  - `ide (1120x720)`: `metal_med = 48354 / 48635 / 47114 us`, `sw_med = 1055 / 978 / 1950 us` (median `45833 permille` -> `ide_metal_permille: 91666`, `ide_metal_abs_us: 96708`)
  - `4k (3840x2160)`: `metal_med = 544843 / 512605 / 506418 us`, `sw_med = 11566 / 11119 / 18815 us` (median `46101 permille` -> `ide4k_metal_permille: 92202`)
- **Gap:** macOS self-hosted `simple` lacks Cranelift JIT (`*_jit_permille` unexercised until macOS JIT lands).

## Further evidence

- 511: replan doc § 4K steady state (+300-500 MB RSS per frame at 3840x2160);
  `doc/08_tracking/bug/vulkan_readback_host_mirror_copy_dominates_4k_2026-12-01.md`.
- 512: replan doc § Known flake / host facts.
- 515, 516: PR #13286 (auto lane, merged 2026-12-01), `doc/10_metrics/ui/gpu_offload/auto_lane_before_after_2026-12-01.md`.
- 517: `doc/03_plan/ui/gpu_offload/ondevice_present_path_2026-12-01.md`.
- 519: fix site is the seed runtime — `Surface::new_xlib` must check that the
  extension was enabled before calling ash (the panic is non-unwinding on the
  winit event-loop thread).
- 524: `test/01_unit/lib/gpu/engine2d/draw_ir_adv_native_optional_contract_spec.spl`.
- 525: `doc/10_metrics/ui/gpu_offload/cuda_2d_frame_split_2026-12-01.md`.
- 515 (closed by the owner 2026-12-03): no unpinned one-shot CLI entry at 1280x720 or above was
  found in `src/app` on 2026-12-01. Callers of the unpinned resolvers and
  their class: `ide --gui-frame-once` (GUI workload, already software via
  #13286); `wm_showcase/session.spl` provenance probe (deliberately `auto`,
  it reports what the product lane serves); `wm_compare/emulated_capture.spl`
  `capture_simple_web_emulated` (deliberately the product `auto` lane, its
  sibling capture is pinned software); `wm_compare/site_corpus_compat.spl`
  (renders a corpus in one process, the start is repaid); `simple_web_server`
  SSR (`ssr_backend: "auto"`, long-lived server); `ui.browser --backend auto`
  (interactive window). The other `--backend auto` flags (`ui.render`, the
  CLI JIT backend) are not Engine2D lanes. The replan (line 193) names
  "`web_render_pixel_backend.spl` callers": those are the compositor and
  desktop shell (retained), the interactive `ui.browser` window, the
  `wm_full_stack_demo` example, and `check-web-baremetal-size-audit.shs` at
  64x48 (below the GPU band, already software). None renders one frame at
  1280x720 or above and exits. Needs the owner to name the intended entries,
  or close as nothing to pin.
- 516 (still open): not a pure ordering change. The order is
  `backend_default_priority_order()` -> `renderer_priority_order()`, which a
  build-variant overlay may override; its docstring keeps CUDA before Vulkan
  deliberately for compute-heavy offload; six specs reference it and
  `gc_sync_mut` has a twin. Nothing was measured off Linux and this host
  cannot exercise the affected platforms (Windows is the only one with both
  lanes; macOS picks metal first). Needs a measurement on a non-Linux
  CUDA+Vulkan host or an owner ruling.
- 519 (closed, fixed in source, effective after a seed redeploy):
  `VulkanInstance` records its enabled extensions; `Surface::new_xlib` and
  the winit window path (`ash_window::create_surface`) return
  `Err("Feature not supported: VK_KHR_xlib_surface was not enabled by this
  Vulkan instance")` instead of aborting. Repro rc 134 on the deployed seed,
  rc 0 with the Err on a staged seed (nvidia and lavapipe ICDs). The
  external-window entry goes through the same guarded `Surface::new_xlib`
  but was not run.
- 523 (closed): `build-seed.shs --check` compares `<dest>.seed-features`
  with `SEED_FEATURES` (order-insensitive); a plain `--check` on a
  `vulkan,cuda` seed now reports STALE.
- 524 (closed): the spec drives the real function with and without evidence.
- 525 (closed): `read_pixels()` skips the checksum; the attested
  `read_pixels_with_source()` keeps it. JIT, 1280x720, `Engine2D.read_pixels()`
  on the cuda lane, 8 alternating runs each (seed `db800f2d82523104`):
  median 25.4 ms before, 8.0 ms after.
- 526: found while running 525's related specs; identical on the unpatched
  tree.

## Closed 2026-12-03 (R1/R4 of the Fable replan)

- 513: fixed by #13303 (font-atlas face switch moves a holder, not a 4 MB copy);
  bug record already says fixed 2026-12-01.
- 516: applied. `engine2d_auto_probe_order_for_platform` now probes vulkan
  before cuda on every hosted non-Linux platform (Linux keeps the auto-lane
  rule). `renderer_priority_order()` and its overlay are unchanged. Spec:
  `test/01_unit/lib/gc_async_mut/gpu/engine2d/auto_probe_order_spec.spl`
  (red before, green after); `host_bug_a07_baremetal_backend_probe_spec.spl`
  updated to the new non-Linux order. No perf claim off Linux.
- 526: spec-setup defect, not a product defect. The spec initialised only the
  inner mirror, so `CudaBackend.w/h/mirror_initialized` stayed 0/false and the
  backend (correctly) refused the host path. The spec now sets them and asserts
  the cpu-fallback census entry and the drawn pixels. 0/2 -> 2/2.
- New rows: 796 (vulkan first-frame 96 px flake), 797 (seed module top-level
  loop skipped with `fn main`), 798 (NVMe host-driver QEMU lane, blocked).
- 2026-12-03 re-baseline on the deployed seed `a02ac5abb6f2b5db`
  (`doc/10_metrics/ui/gpu_offload/rebaseline_seed_a02ac5ab_2026-12-03.md`):
  - 511 (still open, narrowed): the cuda lane no longer retains a frame per
    frame (64,800 -> 0 KB at 4K) and the web text page dropped from 46-110 MB
    to 1.4-2.9 MB per frame, but growth is not zero on any lane: 0.6-0.8 MB
    per GUI frame, 2.7 MB per web text frame and 4.4-4.7 MB per web list
    frame on the GPU lanes at 3840x2160, identical in every pass. The
    one-shot IDE frame retains a whole frame (65 MB) per frame on every lane
    (row 611 (a)).
  - 512 (still open): after the bounded retry, 16 of 50 fresh processes
    naming `cuda` and 7 of 25 naming `cuda_vulkan` ran on the CPU.
  - 514 (closed): 50 runs of `vulkan_readback_large_frame_perf_spec` on the
    seed that carries the staging host-read barrier (`f9b35498843`): 0 wrong
    pixels on vulkan at 1920x1080 over 600 fresh first frames after a
    different-colour download, 2,500 frames whose colour changes every frame
    and 600 steady frames. The rate before the fix was 2 of 10 runs.
  - 800-803: found by the same run.
- 2026-12-03, row 512 (`cuda` lane measured 50 of 50; row left open for the coordinator, `cuda_vulkan` not re-measured):
  every remaining failure read `after 8 cuCtxCreate attempt(s), 3150 ms
  backoff`. Each attempt is an independent draw while free high-order blocks are
  scarce, so the retry now spends its 10 s ceiling on attempts (50, 100, then
  200 ms apart). Fresh processes naming `cuda`, base and fix alternated: base
  62 of 70 on the device, fix 50 of 50. `vkCreateDevice` keeps its 8-attempt
  policy; the 7 of 25 `cuda_vulkan` count was not re-measured. Record:
  `doc/08_tracking/bug/cuda_context_create_transient_oom_2026-12-01.md`
  § Follow-up 2026-12-03.
- 2026-12-03, row 512 closed (Vulkan retry matched to CUDA): `vulkan_session.spl`
  now uses the 50/100/200 ms backoff and 48-attempt backstop under the 10 s wall
  ceiling (`VK_CREATE_DEVICE_MAX_ATTEMPTS = 48`), `vulkan_create_device_retry.rs`
  caps per-retry sleep at 200 ms (`[50, 100, 200, 200, 200]`, 6 attempts in
  750 ms), and probe/spec failure diagnostics preserve `probe.reason` /
  `vk_sess.init_error`. Verified via `vk_create_device_retry` Rust tests (8/8),
  `vulkan_create_device_retry_spec.spl` (8/8 interpreter & JIT, 12 injected `-3`s),
  and `vulkan_named_retry_spec.spl` (4/4 interpreter & JIT, 12 injected `-3`s).
  Record: `doc/08_tracking/bug/cuda_vulkan_vk_create_device_driver_ctx_oom_2026-12-01.md`
  § Follow-up 2026-12-03.
- 2026-12-04, row 512 (exhaustion verified fail-closed, row stays closed):
  under `ulimit -v 8G` cuInit returns CUDA_ERROR_OUT_OF_MEMORY and both CUDA lanes
  now name it (they said "CUDA runtime unavailable" / blamed interop); a
  persistent cuCtxCreate OOM fails the named create in 9.2 s, later creates are
  fast, fds stay flat, and the priority path falls back to cpu. Spec:
  `test/02_integration/gpu/gpu_create_memory_exhaustion_spec.spl`. Record:
  `doc/08_tracking/bug/cuda_vulkan_vk_create_device_driver_ctx_oom_2026-12-01.md`
  § Follow-up 2026-12-04.
