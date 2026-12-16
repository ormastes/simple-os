# SimpleOS 4-Theme Desktop Visual Audit & Qualification Bundles Specification

- **Source spec:** `test/03_system/os/wm/simpleos_desktop_visual_audit_spec.spl`
- **Status:** Executable SPipe manual (`0` stubs)

## Covered Scenarios
1. **Pure-Simple 4-Theme PNG Generation (`640x400`):** Renders `liquid_dark`, `liquid_light`, `aqua_light`, and `aqua_dark` desktop captures with system bar, Studio File Vault, Terminal perf monitor, focused Simple Browser search window, and frosted 5-icon squircle dock via `common.image.png_encode.encode_argb_to_png`. Verifies PNG magic bytes and IHDR `640x400` dimensions.
2. **Hashed Qualification Bundles:** Emits and verifies `manifest.sdn`, `timings.sdn`, `trace_summary.sdn`, `memory_series.sdn`, and `verdict.sdn` under `build/wm-qualification/release-1.0.0-w7/run-01/` for `C0`, `C1`, `C2`, `H1`, and `V1`.
