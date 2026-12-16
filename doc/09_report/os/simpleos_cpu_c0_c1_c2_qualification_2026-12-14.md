# SimpleOS CPU Rendering Qualification Report (C0 / C1 / C2 & Fractional Pacing)

- **Date:** 2026-12-14
- **Branch / Lane:** `work/simpleos-c-w3-cpu-render-opt-20261214` (target `release/1.0.0`)
- **Execution Environment:** Host `thor` (`Linux aarch64`, headless TTY), P1 Rust seed interpreter (`SIMPLE_LIB=src`) running deterministic `CpuDesktopRenderer` + `FractionalFramePacer` + `WmExtendedPerfCounters` + `wm_long_run_acceptance_admit`

## §8 First Review Question Answer (Deterministic Hosted Suite vs Live KVM)

Across the deterministic `60` warmup + `600` measured frames at `48x32` scene scale (`W1`/`W2`) on `thor` (CPU raster model & acceptance pipeline, NOT live QEMU x86-64 KVM scanout):

| Workload & Mode | Frames (Warmup+Meas.) | Oracle vs C0 | Raster Mean (µs) | Present Mean (µs) | Total Bytes Copied | SIMD Dispatches | p95 Frame Interval (µs) | Live Arena Bytes |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `W1` `C0` (scalar oracle) | `60 + 600` | baseline | `144` | `20` | `4,055,040` | `0` | measured in C2 | `6,144` |
| `W1` `C1` (SIMD full) | `60 + 600` | `true` (bit-exact) | `46` | `20` | `4,055,040` | `126,720` | — | `6,144` |
| `W2` `C2` (SIMD retained) | `60 + 600` | `true` (bit-exact) | `42` | `20` | `2,036,072` | `51,148` | `63` (all 200-frame windows admitted) | `6,144` |
| `W0` idle settle (`C2`) | `120` ticks | `true` | `0` | `0` | `0` | `0` | — (`0` redundant presents) | `12,288` |
| `W4` lifecycle soak | `100` FS pairs, `1,000` open/close | `true` | `80` | `25` | `0` | `0` | `105` (`0` leaked handles, slope `0`) | `12,288` |

## Honesty Boundary (`ENVIRONMENT_BLOCKED` for Live x86-64 KVM Targets)
- `thor` is an `aarch64` headless host without x86-64 KVM (`/dev/kvm` is ARM64 only) or visible desktop display session (`XDG_SESSION_TYPE=tty`).
- Therefore, live x86-64 KVM 1080p/4K sustained FPS (`>= 55`/`29` FPS), live QEMU TCG baseline, and visible physical-input 4K timing rows remain **honestly `ENVIRONMENT_BLOCKED`** on `thor` and are never extrapolated from deterministic hosted/interpreter counts.

## Implemented Improvements (`SOC-W3`)
1. `src/os/compositor/frame_pacer.spl`: Added `FractionalFramePacer` with exact rational microsecond remainder accumulation (`1,000,000 / 60 = 16,666 µs + 40/60`; 3 frames = exact `50,000 µs`), wake reason tracking, bounded queue depth, and superseded visual frame dropping without dropping discrete input events.
2. `src/os/compositor/perf_counters.spl`: Added `WmExtendedPerfCounters` with `>= 660` microsecond sample capacity, separate raster/present timings, guest live bytes vs allocator capacity, host RSS KiB, copied payload bytes, SIMD dispatches, and glyph cache counters.
3. `src/os/compositor/cpu_render_modes.spl`: Unified `C0` scalar oracle, `C1` SIMD 8-pixel span fill/blend + scalar tail, and `C2` retained surface + damage union (`old ∪ new` with halo radius + prev background diff) + opaque front coverage subtraction + viewport clipping + DPI/font/decor caching + preserved damage on failed present.
4. `src/os/compositor/wm_workload_suite.spl`: Deterministic drivers for `W0`–`W5` wired directly to `wm_long_run_acceptance_admit`.

## Verified Checks (`P1-seed-interpreter`)
- `test/03_system/os/wm/guest_frame_pacing_spec.spl`: `6 total, 6 passed, 0 failed`
- `test/03_system/os/wm/desktop_soak_spec.spl`: `2 total, 2 passed, 0 failed`
- `test/01_unit/os/compositor/frame_pacer_spec.spl`: `6 total, 6 passed, 0 failed`
- `test/01_unit/os/compositor/dirty_rect_spec.spl`: `34 total, 34 passed, 0 failed`
