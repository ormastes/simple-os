# Domain Research — SimpleOS Desktop Performance, GPU Offload, VirtIO-GPU Venus & Formal WM Proofs

**Date:** 2026-12-14 (KST)

## 1. Compositor Performance & Frame Pacing Architecture
- **Damage-Driven Retained Composition (`C2`):** Eliminates per-frame `31.64 MiB` (4K RGBA) full-surface redraws by intersecting old+new bounding extents (expanded for shadow/blur halo) with viewport bounds, subtracting fully opaque occluding foreground rectangles, coalescing adjacent dirty tiles, and preserving unpresented damage across dropped/deferred frames until presentation succeeds.
- **Zero-Drift Monotonic Pacing:** Integer truncation of `1000 / 60 = 16 ms` produces a `62.5 Hz` busy-cadence with steady phase drift against `60 Hz` (`16,666.67 µs`). Tracking absolute monotonic deadlines in microseconds plus nanosecond remainder eliminates drift and enables idle sleep when neither input nor damage is pending.
- **Allocation Discipline:** Separating guest live bytes from allocator high-water capacity and host RSS distinguishes genuine leaks (positive least-squares slope post-warmup) from bounded frame-scratch traffic.

## 2. Dual GPU Paths (`H1` Host Offload vs `V1` VirtIO-GPU Venus)
- **`H1` (Guest Draw IR → Shared Memory → Host Vulkan Daemon):** Requires explicit epoch/generation-tagged slot state (`Free -> Encoding -> Submitted -> Completed -> Presented -> Retired`), consumer release tracking before slot reuse, non-blocking fence checks so input never stalls, and epoch invalidation on daemon restart.
- **`V1` (QEMU VirtIO-GPU Venus):** Requires QEMU 9.2+ `virtio-gpu-gl` with `hostmem`, `blob=true`, `venus=true`, `virglrenderer` Venus support, and a healthy host Vulkan ICD. Guest driver performs PCI discovery, controlq 2D scanout baseline, Venus capset negotiation, `CTX_CREATE`, blob mapping, and fenced `SUBMIT_3D` independently of `H1`.

## 3. End-to-End Browser & Formal Verification Contracts
- **Browser Release Gate (`E2E-SEARCH-01`):** Joins input event sequence → focused widget → form submit → guest DNS/TCP/TLS/HTTP → DOM revision → surface commit → presented frame, with strict separation between controlled HTTPS regression fixtures and operator-attested visible-window live Google passes.
- **Formal Methods:** TLA+ finite state models bound focus/capture/queue transitions and GPU slot/fence lifetimes; Lean 4 core arithmetic proofs certify viewport clipping bounds, damage coverage, non-default stride buffer offset safety, and strict monotonic generation acceptance.
