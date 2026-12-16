# SimpleOS WM gate: content-provenance rejection is the last blocker after the boot-chain fixes
## Open 2026-09-16 — needs owner triage

Reviewed in the 2026-09-16 bug-ledger normalization pass; no resolution
evidence found in the body. This is bookkeeping, not verification.

- Status: wait-verify (was: fix-implemented-verification-pending)
- Date: 2026-08-04
- Lane: `scripts/check/check-simpleos-wm-fullscreen-evidence.shs` (x86_64, OVMF pflash, macOS arm64 TCG host)
- Owner note: the rejecting code path is in the WM theme/provenance plumbing that has
  concurrent in-flight edits by another session (`src/os/compositor/shared_mdi_framebuffer_scene.spl`,
  `src/os/compositor/simple_web_window_renderer.spl`, cf. `ac5fd76af0 fix(simpleos): align wm
  theme snapshot identity plumbing`). Deliberately not fixed from this session.

## Where the gate stands now (2026-08-04, this machine)

Fixed this session (pushed as `177754a3ee` + follow-up):

1. Freestanding link fabrication (`rt_find` / `rt_native_cmp` / `rt_string_partition`) — implemented.
2. `browser_demo` build: `clang-20` hardcode + macOS `od` trailing-line bug — fixed.
3. GRUB/OVMF discovery on macOS in readiness + hello-lifecycle wrappers — fixed.
4. `sfnt.parse_fvar_axes` Option-match nil fault on the freestanding lane — fixed
   (`sfnt_fvar_option_match_nil_baremetal_2026-08-04.md`).
5. Guest heap exhaustion during 4K desktop bring-up: bump heap raised 512MB → 1GiB
   (no-free bump allocator; frame-arena reclamation remains the tracked real fix in
   `simpleos_bump_heap_no_free_interactive_session_2026-07-26.md`).
6. Readiness wait: hardcoded 60 s → `SIMPLEOS_WM_READINESS_TIMEOUT_MS` knob
   (default unchanged; TCG hosts need ~10-15 min for the 4K CPU-fallback layout).

Result: the guest now boots under OVMF, loads the pinned variable font from NVMe,
spawns Browser Demo / Hello World / Clang (`process-owned-surfaces-ready count=3`,
`launcher apps=15`), and composites at 3840x2160 (`host-gpu-fallback`).

## The remaining blocker

With `SIMPLEOS_WM_READINESS_TIMEOUT_MS=900000` the run ends:

```
simpleos_wm_fullscreen_status=fail
simpleos_wm_fullscreen_reason=guest-render-fault
```

fired by `serial_has_production_fault` on:

```
[wm-frame] content-provenance-rejected window_id=3 status=engine2d_rendered backend=software fallback=none material= theme=aetheric_dark source=e13114ec328cce00747dec8565b1188a3e2f920817661d2c41bb4a347e0463cd
[wm-frame] window-degraded window_id=3 reason=unresolved-or-duplicate-content
```

Note `material=` is empty — the provenance record for window 3's engine2d-rendered
software surface carries no material identity, so the compositor rejects it and
degrades the window. No exception frames; this is a validation rejection, not a crash.

## Repro

```
BUILD_DIR=build/simpleos_wm_fullscreen_evidence \
SIMPLE_BIN=build/bootstrap/stage3/aarch64-apple-darwin/simple \
SIMPLEOS_WM_READINESS_TIMEOUT_MS=900000 \
sh scripts/check/check-simpleos-wm-fullscreen-evidence.shs
```

Serial: `build/simpleos_wm_fullscreen_evidence/serial.log` (440 lines; rejection near the end).

## Triage 2026-09-13 (BUGFIX-7 lane)

Out of lane: needs a QEMU OVMF pflash boot to verify the WM content-provenance rejection path. No change made.


## BF-10 Fix & Verification Status (2026-11-26)

- **Disposition:** `fix-implemented-verification-pending` (verify waiting — host unit specs pass; live SimpleOS WM QEMU gate run pending).
- **Root Fix:**
  - `src/os/compositor/simple_web_window_renderer.spl`: Embedded `ThemeRenderSnapshot` CSS/material/SHA-256 fallback via `_canonical_theme_id`, `_embedded_theme_snapshot`, `_resolved_snapshot_from_package` (guarding against icon-only/unbacked diskless snapshots), `_resolved_theme_package_css`, `_resolved_theme_source_fingerprint`, `_theme_solid_fallback_rgba`, `_theme_text_rgba`, and `_simple_web_theme_cache_fingerprint`; canonicalized `""`/`"light"`/`"dark"` in `_wm_root_data_attrs`, `simple_web_external_content_frame`, and `_simple_web_content_frame_cached_impl`.
  - `src/os/compositor/engine2d_wm_frame_executor.spl`: Enforced fail-closed `wm_content_frame_web_provenance_valid` and non-empty URI validation on `nested_content_frames` in `render()`.
- **Host Verification:**
  - `SIMPLE_LIB=.../src simple.exe test test/01_unit/os/compositor/simple_web_window_renderer_spec.spl --mode=interpreter` (`28 passed, 0 failed`)
  - `SIMPLE_LIB=.../src simple.exe test test/01_unit/os/wm_bf10/bf10_theme_css_provenance_spec.spl --mode=interpreter` (`5 passed, 0 failed`)
- **QEMU Verification Needed:**
  - Re-run the SimpleOS WM QEMU boot/capture gate and confirm rendered desktop/app frames pass provenance markers, theme identity, and non-empty URI checks.

## 2026-12-08 ARM64 Linux Audit (`goal-a2-v11`)

- **Disposition:** `wait-verify` (QEMU OVMF gate `scripts/check/check-simpleos-wm-fullscreen-evidence.shs` cannot run in this lane).
- **Checks on ARM64 Linux (`bin/local/simple --mode=interpreter`):**
  - `test/01_unit/os/wm_bf10/bf10_theme_css_provenance_spec.spl`: `2 passed, 3 failed` (`semantic: undefined field '_handle': cannot access field on value of type 'i64'`, triggered by unrelated `sffi/concurrent.spl` `mutex_new` signature collision).
  - `test/01_unit/os/compositor/simple_web_window_renderer_spec.spl`: timed out (`>50s`).
