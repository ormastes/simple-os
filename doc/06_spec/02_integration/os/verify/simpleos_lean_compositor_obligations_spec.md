# SimpleOS Lean 4 Compositor Obligations Specification

- **Source spec:** `test/02_integration/os/verify/simpleos_lean_compositor_obligations_spec.spl`
- **Status:** Executable SPipe manual (`0` stubs)

## Covered Scenarios
1. **Lean 4 Source & Zero-Sorry Gate:** Verifies `os.ui_compositor_wm` is registered, `SimpleOsWmProofs.lean` contains `clip_contained_in_viewport`, `merge_covers_old_and_new`, `stride_pixel_offset_in_bounds`, and `coalesced_seq_strictly_increasing` with `0` `sorry`/`admit`/`axiom`, and is imported by `UiCompositor.lean`.
2. **Runtime Property Parity:** Exercises `clip_rect_to_viewport`, `merge_damage_rects`, padded `DisplayModeController` last-pixel byte offset bounds, and `SeatEventRouter` monotonic sequence preservation under coalescing.
