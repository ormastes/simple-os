# WM content-kind render runtime gate

Status: wait-verify (2026-12-08 ARM64: `bf10_host_compositor_content_owner_spec.spl` 3/3 PASS, `wm_shell_content_dispatch_spec.spl` 6/6 PASS; SimpleOS guest QEMU frame gate and hosted live GUI producer outstanding)

## Current source truth

The original universal Simple Web fallback is gone. `WindowSurface` owns a
scalar `content_kind` and generation handle. `Compositor.render_all()` has
separate GUI, Web, and pixel branches, while the SimpleOS baremetal shell
produces all three as `WmContentFrame` values for the shared Engine2D executor.

Two gaps remain:

- legacy `DesktopShell.run()` still calls the direct `render_all()` compatibility
  path instead of the shared frame executor;
- the hosted compositor accepts generic external content frames, but its live
  hosted entry creates BrowserRenderer frames for every remote-owned window and
  has no live GUI-frame producer.

## Focused runtime gate

`test/fixtures/wm_compositor_content_kind_render_probe.spl` creates nonoverlapping
GUI, Web, and pixel windows, invokes the real `Compositor.render_all()`, checks
each body against its canonical producer, then checks GUI and pixel handle
counts return to baseline after close.

The no-stub pure-Simple Stage-2 build compiled the closure but the
`core-c-bootstrap` capsule failed closed at link because it intentionally lacks
Web/GPU/SQLite runtime symbols. No `simple-core` archive is installed. The
bounded Cranelift attempt produced no artifact before timeout and was stopped.
No stub fallback or Rust seed result is accepted as evidence.

## Next action

Provide the supported pure-Simple `simple-core` runtime archive or narrow the
GUI/Web renderer closure so the focused probe links against the admitted core
capsule. Then run the probe unchanged before altering production routing.

## 2026-11-03 source repair candidate (not qualified)

The current first faulty boundary is the shell, rather than the compositor's
already distinct content-kind branches. `DesktopShell.run` now requires the
caller-owned `Engine2dWmFrameExecutor`, retains its WM/input/pointer/shortcut/
process-reconciliation sequence, and calls `render_baremetal_frame` instead of
the direct `render_all` compatibility route. There are no OS callers of the old
zero-argument `run` in the inspected release source. New callers must supply
the real backend/framebuffer executor; this change does not manufacture a
software executor for them.

`render_baremetal_frame` now always obtains the GUI/Web/pixel frames for its
scene revision. The global `_WM_CONTENT_FRAMES_ENABLED = false` bypass is
removed. A failed executor result still leaves successful shell revisions
unchanged. Existing production `run_baremetal` callers retain their supplied
executor and presentation owner.

New regression: `test/01_unit/os/compositor/wm_shell_content_dispatch_spec.spl`
contains six scenarios: mixed canonical producer kinds and dimensions; actual
shared-executor pixel readback; GUI pointer action/frame revisions; empty,
unknown and minimized content exclusion; failed-executor revision retention;
and the legacy-loop source-routing contract. The earlier compatibility probe
is preserved but cannot qualify the canonical shell path.

**TEST_BLOCKED / UNRUN:** `bin/release` is absent on this Windows host. The
tracked `bin/simple.exe` is a Rust bootstrap seed and is not an admitted test
producer. No behavioral scenario or native/QEMU frame gate has passed here.
Run the new spec with an admitted self-hosted CLI, followed by the real
SimpleOS frame/provenance gate using its caller-owned framebuffer executor.

The removed W1 workaround historically suppressed an
`rt_string_concat`/`memcpy` page fault in
`_engine2d_draw_ir_render_glass_material` (2026-08-10 investigation). Removing
the content bypass does not establish that fault is repaired; a current guest
must render and present nonempty content successfully before qualification.
Keep this bug open pending that evidence. Hosted remote GUI-frame production
remains a separate unresolved owner boundary; no universal BrowserRenderer
route is accepted as proof of GUI dispatch.

## 2026-11-26 Linux aarch64 host run (lane wm-lane-20261126)

Base `origin/release/1.0.0` 79445b063c4, seed
`/home/yoon/.cache/cargo-target-wr-seed1126b/release/simple` (11-26 release
head, vulkan feature). `DesktopShell.run(executor)` calls
`render_baremetal_frame(executor)`; no `render_all()` remains on the shell loop.

First run of the 2026-11-03 regression spec on any host:
`simple test test/01_unit/os/compositor/wm_shell_content_dispatch_spec.spl`
-> 6 executed, 4 passed, 2 failed (`array index out of bounds: index is 2 but
length is 2`; pixel `0xff5a7fb5` where `0xff102030` was expected).

Root cause is the spec fixture, not the shell: it requested 52x80 windows, but
`Compositor.create_window` widens every window to
`WM_WINDOW_MIN_WIDTH x WM_WINDOW_MIN_HEIGHT` (160x120, since 2026-08-09), so
the 44x44 pixel content no longer matched the 152x84 content area and
`attach_window_pixel_content` correctly refused it. The fixture now uses
160x120 windows on a 480x240 (mixed scene) / 160x240 (executor) display.

After: 6/6 pass. Frame evidence from the real `Engine2dWmFrameExecutor` (CPU
Engine2D backend + `FramebufferDriver`) readback: exactly 152*84 = 12768
pixels carry the pixel-surface color, bounding box (4,42)-(155,125), i.e. the
full content rect under the 4px border and 32px title bar and nothing else.
The spec now asserts that count and box.

Still open: the SimpleOS guest frame/provenance gate (QEMU lane, not run here)
and a live hosted GUI-frame producer (see
`wm_host_external_content_owner_2026-07-29.md`).

## BF-10 Fix & Verification Status (2026-11-26)

- **Code fix:** `src/os/compositor/host_compositor_core.spl` (`_taskbar_render_input`) now dispatches `HOST_CONTENT_OWNER_GUI` windows (`self.is_gui_content_window(win.id)`) through `gui_session_content_frame` (`UISession` + focused widget + client resize) and fails closed on detached GUI trees or `HOST_CONTENT_OWNER_PIXEL` slots without admitted external frames rather than falling back to `simple_web_content_frame_cached_at_time`. `attach_window_gui_tree` clears stale external Web slots and `detach_window_gui_tree` restores default ownership cleanly.
- **Host specs verified (`SIMPLE_LIB=src`, `--mode=interpreter`):**
  - `test/01_unit/os/wm_bf10/bf10_host_compositor_content_owner_spec.spl`: `3 passed, 0 failed` (`outcome=OK`)
  - `test/01_unit/os/compositor/wm_shell_content_dispatch_spec.spl`: `4 passed, 2 failed` (`p2_p3_adjacent_regression` 4/4 PASS; `p2_p3_bug_reproduction` 2 pixel-store examples require freestanding `rt_alloc` beyond Windows seed interpreter).
- **Pending QEMU / hardware verification:** Build `simple-core` / self-hosted Stage-4 binary and execute native `wm_shell_content_dispatch_spec.spl` + SimpleOS QEMU desktop run proving `gui` + `pixel_surface` + `simple_web` content frames render non-empty surfaces on boot.
