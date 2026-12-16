# Non-Functional Requirements — SimpleOS Desktop Completion & Performance Qualification (`release/1.0.0`)

**Date:** 2026-12-14 (KST)

| NFR ID | Metric / Constraint | Target / Enforcement Contract | Truthfulness / Environment Rule |
|---|---|---|---|
| **NFR-SOC-001** | Boot to first frame | `<= 30,000 ms` (`wm_production_acceptance.spl`) across 10 consecutive cold boots. | Measure separately on KVM vs TCG; never extrapolate. |
| **NFR-SOC-002** | `C2` 1080p interactive (KVM target) | `>= 55 FPS` sustained, `p95 frame interval <= 20 ms`, `p95 input->present <= 33.4 ms`. | `thor` runs TCG (`aarch64` host) -> record TCG baseline & mark KVM target `ENVIRONMENT_BLOCKED: requires-native-x86_64-kvm-host`. |
| **NFR-SOC-003** | `C2` 4K interactive & `C1` 1080p full redraw (KVM target) | `>= 29 FPS` sustained, `p95 frame interval <= 33.4 ms`, `p95 input->present <= 33.4 ms`. | Same TCG/KVM separation as `NFR-SOC-002`. |
| **NFR-SOC-004** | `H1` & `V1` 1080p/4K interactive | `>= 58 FPS` sustained, `p95 frame interval <= 16.7 ms`, `p95 input->present <= 33.4 ms` (`16.7 ms` stretch). | Hardware GPU / QEMU 9.2+ Venus required; absent on `thor` (`ENVIRONMENT_BLOCKED`). |
| **NFR-SOC-005** | Long-run sampling & distribution | `>= 60` warmup discarded, `>= 600` distinct completed presents, nearest-rank `p50/p95/p99/max`, **all** consecutive 200-frame windows valid. | Zero truncation to favorable windows; no averaging of percentiles. |
| **NFR-SOC-006** | Memory stability | Guest heap high-water `<= 256 MiB`, nonpositive post-warmup live-memory slope (`<= 0`), zero leaked handles/surfaces across `W4` (100 fullscreen + 1,000 close cycles). | Measure live bytes, allocator capacity, and host RSS separately. |
| **NFR-SOC-007** | Event integrity | `0` lost discrete events (down/up/key/wheel), `0` stuck pointer captures, `0` stale-generation frames presented. | `input-to-commit` vs `input-to-visible` explicitly distinguished. |
| **NFR-SOC-008** | Visual & Icon Quality (`gui_guide.md` + `icon_guide.md`) | `30/30 >= 9.0/10` across `liquid_dark`, `liquid_light`, `aqua_light`, `aqua_dark`; opaque `--app-content-well` (`>= 97%`, `0px` blur); `>= 7.0:1` WCAG AAA text; zero Finder/Safari/traffic-light trade dress. | Pure-Simple Engine2D PNGs inspected directly via `read_file`. |
| **NFR-SOC-009** | Security & TLS integrity | Strict RFC 6125 hostname + validity + CA verification on every HTTPS connection; zero `insecure_disable_certificate_verification` bypass; zero CAPTCHA/consent bypass. | Expired/wrong-host certificates must fail visibly. |
| **NFR-SOC-010** | Repo structural invariants | `0` `*_spec.spl` in `doc/06_spec/`; `0` new `*_v2.spl` in `src/os/`; `0` stub assertions; all files `<= 800` lines; `direct-env-runtime-guard` & Carbon version/seal audits PASS. | Verified on every wave PR before merge. |
