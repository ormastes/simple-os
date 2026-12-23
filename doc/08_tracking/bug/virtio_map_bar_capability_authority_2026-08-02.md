# Bug: VirtIO MapBar capability authority mismatch

Status: open

## Reproducer

Inspect syscall 83 dispatch and the VirtIO-GPU modern capability path:

- `src/os/kernel/ipc/syscall.spl` checks the fixed capability tuple
  `DeviceBarMap(0,0,0,0)` rather than the requested device and BAR.
- `src/os/kernel/ipc/syscall_device.spl::_handle_map_bar` accepts a
  caller-provided physical base and length without resolving them from a
  BDF/BAR grant.
- `VirtioGpuDriver.try_map_modern_pci_caps` resolves capability BAR physical
  addresses from PCI config and accesses `bar_phys | offset` without an
  authorized mapping.

## Impact

DEVICE_CFG or Venus `HOST_VISIBLE` SHM on BAR2/BAR4 cannot be mapped with
per-device authority. Physical/virtual conflation can also access the wrong
aperture when BAR and offset bits overlap.

## Required fix

Bind MapBar to packed BDF, BAR index, offset/length, owner token, and generation.
The kernel must resolve the BAR, validate checked containment, map UC/NX pages,
and return a CPU virtual address. Extend the bounded grant ABI beyond BAR0 or
add a per-BAR grant syscall. Then replace the VirtIO-GPU physical `| offset`
path with the authorized mapped aperture plus checked offset.

## Current regression evidence

`test/01_unit/os/drivers/virtio/virtio_gpu_venus_pci_caps_spec.spl` proves the
pure snapshot/parser contract fails closed for missing, invalid, overflowing,
or out-of-aperture grants while preserving the existing 2D-only row.

`test/01_unit/os/kernel/device/pci_bar_window_resolver_spec.spl` also proves the
pure kernel resolution contract for exact BDF/BAR selection, 32/64-bit memory
apertures, checked subranges, and fail-closed malformed authority. The bug
remains open because no live syscall consumes this result.

The live fix must add device-VMA ownership. Generic unmap currently returns
detached pages to PMM, which is invalid for MMIO, and current fork/COW risks
inheriting mapping authority. Shipping syscall 88 without both invariants would
not safely resolve this bug.

## Device ownership progress

`VMA_DEVICE` now prevents PMM release during kind-aware VMA unmap and blocks
COW/fork. The lifecycle resource policy also blocks fork/exec while BAR or DMA
resources are live. Compatibility syscall 83 now registers BAR mappings,
rolls back partial work, and includes USER|UC|NX permissions.

The bug remains open: compatibility syscall 83 still accepts raw physical
coordinates and maps the active address space. Required remaining work is the
explicit-space device-VMA transaction, collision preflight and dedicated
unmap, followed by BDF/BAR-authorized syscall 88 and VirtIO-GPU migration.

The explicit-space transaction is now implemented in the working tree with
collision preflight, atomic leaf rollback, strict provenance unmap, and a hosted
integration fixture. Focused source checks pass and the pure planner passes
14/14. The bootstrap runner cannot currently execute the PMM-backed transaction
fixture: it reports `no examples executed` after PMM initialization, and the
unchanged `memory_leveling_vmm_effects_spec.spl` reproduces the same environment
failure. This remains provisional until both fixtures execute under a rebuilt
pure-Simple runner; syscall 88 migration remains open.

## Live syscall progress

Syscalls 88/89 are implemented provisionally around exact BDF/BAR capability
checks, checked ABI decoding, restored PCI BAR probing, the pure aperture
resolver, explicit `ProcessVmSpace` mapping, and a pre-reserved immutable
ownership ledger. Exit cleanup consumes the same strict unmap transaction.
The deterministic `bar0_cap` field is not treated as security authority; live
capability generation remains kernel-owned. Focused leaf checks and pure tests
pass, while the aggregate syscall owners exceed the current bootstrap check
timeout and therefore still need rebuilt pure-Simple compile/runtime evidence.
VirtIO-GPU callers have not yet migrated, so this bug remains open.


---
## 2026-11-13 triage — lane live-p3-l6 (Windows host, seed bin/simple.exe, base f790f7f266e)

Concur with the most recent in-record triage; no fresh reproduction attempted
(record's own grant names another host/lane). No in-lane change; disposition
and owner unchanged.
Syscall 88/89 migration + VirtIO-GPU caller migration remain open feature work
in the OS lane; not chaseable in a P3 bug lane.

## 2026-12-23 (bugclose s1)

Syscall 83 no longer trusts a physical address. The live x86_64 entry checked no
capability at all: a ring-3 program without any capability mapped registers at
`0xFEB00000` (`test/03_system/os/syscall_authority`, kernel of `204b30c`). Since
`1567933` the range must lie in a BAR for which the caller holds the exact
`DeviceBarMap`, and it is mapped as syscall 88 does; the same program now gets -1.
Drivers inside the kernel keep the direct mapping.

Still open: VirtIO-GPU inside the kernel resolves BARs itself and uses
`bar_phys | offset`.
