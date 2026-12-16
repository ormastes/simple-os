# SimpleOS

Multi-architecture microkernel OS written in the [Simple language](https://github.com/ormastes/simple).

## Supported Architectures
- x86_64 (QEMU q35)
- ARM64/AArch64 (QEMU virt)
- RISC-V 64 (QEMU virt + OpenSBI)
- RISC-V 32 (QEMU virt + OpenSBI, requires LLVM backend)

## Features
- Capability-based microkernel
- Desktop GUI with compositor, window manager, 16 apps
- PS/2 keyboard + mouse input
- Framebuffer graphics (ramfb, VBE, Limine)
- Multi-architecture boot (Multiboot, OpenSBI, direct ELF)

## Prerequisites
- Simple language compiler (`bin/simple` from https://github.com/ormastes/simple)
- Clang + LLD (cross-compilation linker)
- QEMU system emulators

## Quick Start
```bash
# Build for x86_64
simple native-build --entry arch/x86_64/entry.spl \
  --target x86_64-unknown-none -o build/simpleos.elf \
  --linker-script arch/x86_64/linker.ld --entry-closure

# Run in QEMU
qemu-system-x86_64 -machine q35 -m 128M -serial stdio \
  -display none -kernel build/simpleos.elf
```

## Project Structure
- `kernel/` — Microkernel (boot, memory, scheduler, IPC, interrupts)
- `drivers/` — Device drivers (framebuffer, input, PCI, virtio)
- `compositor/` — Window compositor with Z-ordering
- `desktop/` — Desktop shell, dock, app launcher
- `apps/` — 16 GUI applications (calculator, terminal, editor, paint, ...)
- `services/` — System services (VFS, FAT32, init)
- `arch/` — Per-architecture boot entries and linker scripts
- `lib/` — Vendored stdlib subset (UI widgets, baremetal runtime)
- `port/` — Porting infrastructure (LLVM, Rust, GUI apps)
- `sdk/` — SimpleOS SDK for app development
- `tools/` — Build and test tools

## Phase 1 Reconciliation & Verification (`2026-12-16`)

- Reconciled `src/os/` (2,656 files -> repo root) and `examples/09_embedded/simple_os/` (324 files -> `examples/simple_os/`) from `ormastes/simple` `release/1.0.0` at `e4b3a8fa0fbc2dae61c081ce1db44860a0d17571`, preserving existing root scripts (`build.spl`, `run.spl`, `run_tests.spl`).
- Package manifest: `package.sdn` (`id: simple-os`, `name: simple-os`).
- Standalone SDK check (`rc-1.0.0-rc.74` `linux-aarch64`): `compile apps/archive_manager/archive_model.spl --format=smf` PASS (`exit 0`, `sha256: cfad49fafce06d795bdbfe8e0ab1acb26aa30bd91dfd72768d0bb36d3efb4056`); deliberate arity error -> `exit 1`.

## Carbon Visual & Performance Showcase (Host WM & SimpleOS QEMU WM)

### Visual Captures (`1280x800` HD + `640x400` BGA)

| Surface / Theme | Liquid Dark | Liquid Light | Aqua Light | Aqua Dark | Parity / BGA Mode |
|---|---|---|---|---|---|
| **Host WM (`1280x800`)** | ![Host WM Liquid Dark](doc/screenshots/host_wm/host_wm_liquid_dark.png) | ![Host WM Liquid Light](doc/screenshots/host_wm/host_wm_liquid_light.png) | ![Host WM Aqua Light](doc/screenshots/host_wm/host_wm_aqua_light.png) | ![Host WM Aqua Dark](doc/screenshots/host_wm/host_wm_aqua_dark.png) | ![Host WM Parity](doc/screenshots/host_wm/host_wm_backend_parity.png) |
| **SimpleOS QEMU WM (`1280x800`)** | ![QEMU WM Liquid Dark](doc/screenshots/qemu_wm/simpleos_qemu_wm_liquid_dark_1280x800.png) | ![QEMU WM Liquid Light](doc/screenshots/qemu_wm/simpleos_qemu_wm_liquid_light_1280x800.png) | ![QEMU WM Aqua Light](doc/screenshots/qemu_wm/simpleos_qemu_wm_aqua_light_1280x800.png) | ![QEMU WM Aqua Dark](doc/screenshots/qemu_wm/simpleos_qemu_wm_aqua_dark_1280x800.png) | ![QEMU WM 640x400 BGA](doc/screenshots/qemu_wm/simpleos_qemu_wm_640x400_bga.png) |

### Rendering Pipeline & Qualification Metrics (`C0` / `C1` / `C2` / Host-GPU DrawIR)

| Target | Mode / Backend | Measured Timing | Bytes Copied / Payload | Oracle Diff / Honesty Status | Telemetry SDN |
|---|---|---|---|---|---|
| **Host WM** | `C0` Scalar / `C1` (`MMX`, `SSE2`, `AVX2`) / `C2` Retained | `C0` `10505271us` -> `C1 AVX2` `671133us` -> `C2` `10669us` (model `56us`+`21us`) | `7766624 B` -> `17024 B` (`C2`) | `0` diff (`100.00%` bit-exact); Vulkan/DX unavailable on host | [`host_wm_quality_perf.sdn`](doc/screenshots/host_wm/host_wm_quality_perf.sdn) |
| **QEMU WM (`1280x800`)** | `C0` Scalar BGA (`8-row` probe) | `p50=57011us`, `p95=57839us` | `4096000 B` (full `1280x800` FB) | Scalar oracle baseline (`PASS`) | [`simpleos_qemu_wm_qualification.sdn`](doc/screenshots/qemu_wm/simpleos_qemu_wm_qualification.sdn) |
| **QEMU WM (`1280x800`)** | `C1` SIMD BGA (`MMX` / `SSE2` / `AVX2`) | `MMX=34359us`, `SSE2=49665us`, `AVX2 p50=112982us` (`p95=117919us`) | `4096000 B` (`128000` SIMD dispatches) | `0` diff vs `C0` (`PASS`) | [`simpleos_qemu_wm_qualification.sdn`](doc/screenshots/qemu_wm/simpleos_qemu_wm_qualification.sdn) |
| **QEMU WM (`1280x800`)** | `C2` SIMD Retained Dirty-Rect | `p50=3168us`, `p95=4284us` | `403200 B` (`12600` SIMD dispatches, `1` merged tile) | `0` diff vs `C0` (`PASS`) | [`simpleos_qemu_wm_qualification.sdn`](doc/screenshots/qemu_wm/simpleos_qemu_wm_qualification.sdn) |
| **QEMU WM (`V1`)** | IVSHMEM Host-GPU DrawIR v3 + `VulkanCompositorBackend` | `build=3838us`, `serialize=45955us`, `roundtrip=900559us` | `6549 B` (`12` commands, checksum `609566`) | `VulkanCompositorBackend.is_available() == false` (`3` ops rejected); `host_vulkan_status: ENVIRONMENT_BLOCKED`; `qemu_live_boot: ENVIRONMENT_BLOCKED_NO_PREBUILT_ESP` | [`simpleos_qemu_wm_qualification.sdn`](doc/screenshots/qemu_wm/simpleos_qemu_wm_qualification.sdn) |
