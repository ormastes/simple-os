# ARM64 SimpleOS VirtIO-BLK durable-write gap

Status: FIX-IMPLEMENTED-VERIFICATION-PENDING (P2)
Status re-verified 2026-08-17 by source inspection (triage shard 00).

Claimed: 2026-08-14 by the ARM64 server-executable lane.

## Reproducer

The ARM64 filesystem-exec kernel mounts a real FAT32 image through the
VirtIO-MMIO block device. Source now contains bounded sector-write and
negotiated FLUSH paths, but the canonical database runtime closure cannot yet
consume the target file/locking owners and FAT32 replacement rename is not
atomic. Consequently a filesystem-launched database server still cannot
honestly acknowledge a commit that survives a fresh QEMU boot.

## Implemented source prerequisites

- Bounded single-sector `VIRTIO_BLK_T_OUT` submission in the ARM64
  block-device owner, with the caller bytes copied into device-owned DMA.
- Negotiated `VIRTIO_BLK_T_FLUSH`, required by the file-sync owner.
- Existing single-owner queue discipline; no user pointer or raw
  pointer may cross into the device after submission.
## Remaining required proof and implementation

- Verify write/read parity and a fresh-QEMU reboot using the same writable disk
  image.  A serial marker, host-side image edit, or second in-memory read is not
  persistence evidence.

The block driver is necessary but not sufficient. The live FAT32
`rename_at` path currently links the destination and then deletes the source,
explicitly rejects destination replacement, and documents that the operation
is non-atomic. The database commit protocol requires atomic replacement of the
old database by the fsynced temporary generation. The filesystem owner must
therefore add crash-safe atomic replace semantics (including recovery of an
interrupted metadata update) before the target adapter may report ready.

`src/os/apps/servers_user/database_persistence_adapter.spl` is the fail-closed
target capability boundary. Until durable file sync, atomic replace, and crash
recovery are all true, `servers_user` exits before publishing its HTTP or
database listener. This preserves `DbServerCapsule`'s canonical contract; it
does not replace it with a target-specific save path.

The remaining adapter work must also remove the hosted implementation
assumptions in `std.database.atomic`: its lock retry/stale-owner path currently
shells through `rt_process_run` to `date`, `sleep`, and `ps`. SimpleOS needs
owned monotonic-time, bounded-wait/yield, and task-liveness operations (or an
equally strong kernel-owned lock primitive). Providing fake timestamps,
unconditionally deleting a lock, or treating a successful close as fsync is
not acceptable recovery.

## Adjacent root-cause shape

Reject payloads other than exactly 512 bytes and reject write/flush completion
timeouts or nonzero VirtIO status.  This covers the adjacent corruption risks
from partial sectors and falsely successful device completion.

Also reject a rename implementation that only creates a second directory
entry and later unlinks the first, or that fails whenever the destination
already exists. Both shapes violate the atomic replacement commit point even
when the underlying sector writes eventually succeed.

## 2026-08-14 capability preflight correction

The offline ARM64 gate previously called the adapter helper with only the
runtime ABI bitset. That helper implicitly read FAT32 mounted-state globals,
which are correctly unpublished in a host-side process, so the gate reported
`ready=false` before QEMU could mount and recover the image.

The adapter projection now takes explicit typed FAT32 evidence. Production
still supplies `fat32_atomic_replace_caps()` and therefore remains fail-closed
until mount/recovery publishes truth. The offline structural gate calls
`fat32_atomic_replace_caps_probe` with the canonical Simple SARD descriptor and
the harness's exact 256 MiB/512-byte-sector/32-reserved-sector geometry. The
descriptor constructor mirrors the `make_os_disk.c` provisioner fields and
CRC32C. Focused coverage rejects corrupt CRC, journal start/count, and sector
size. The gate neither publishes mount globals nor manufactures a production
capability.

## Verification 2026-08-17 (content classification, fleet lane I)
STILL-OPEN exactly as the doc states: the fail-closed adapter is present and
nothing beyond it has landed. `src/os/apps/servers_user/database_persistence_adapter.spl`
opens with the boundary contract in its own words — "This module deliberately
does not reimplement DbServerCapsule or SdnDatabase. It is the target boundary
that decides whether the filesystem below std.database.atomic can honour that
owner`s commit protocol. A target with only \"write then close\" is not a
degraded durability mode: it is unavailable and must fail before a database
listener is published." — and then defines the capability bitset
(FILE_ATOMIC_EXCLUSIVE_CREATE / BOUNDED_LOCK / PRIVATE_TEMP_WRITE /
DURABLE_SYNC / RENAME_OWNER), `file_atomic_cap`, and
`struct SimpleOsDatabasePersistenceCaps`, over `extern fn rt_simpleos_file_atomic_caps()`.
That is the gate, not the durable-write implementation the doc still requires.
This is the correct failure mode (unavailable, not silently non-durable), so
there is no silent-wrong-result defect to patch here — the row is a genuine
implementation gap.
NOT PROVEN: the required arm64 durability proof was not produced. It needs a
real-firmware arm64 boot with a power-cut/no-sync replay, which could not be run
(bootstrap at ~98% CPU held the host all session). Board-run BLOCKED, stated
explicitly rather than shipped as a QEMU-only or paper result.

## Triage 2026-09-13

Reconfirmed via source inspection: sector-write/FLUSH prerequisites are
implemented per this record, but a filesystem-launched database server still
cannot honestly acknowledge a commit surviving a fresh QEMU boot (same root
cause tracked in the sibling record
`fat32_database_atomic_replace_recovery_missing_2026-08-14.md`, where a
unit-level crash/recovery spec is now green but the QEMU power-cut/reboot
closure bar is unmet). Needs QEMU boot evidence to close, outside this
lane's scope. Left OPEN (P2), no code change attempted.

## Device-boundary correction 2026-09-22

The ARM64 VirtIO-BLK owner now treats a submitted descriptor chain as
device-owned until the used ring advances exactly once and returns the expected
head descriptor. A timeout, skipped used index, or mismatched head marks the
device failed and permanently quarantines the queue; the driver does not return
the descriptor chain or its DMA region to reusable storage. Single-sector
writes also reject payloads whose length is not exactly the negotiated sector
size.

`VirtioBlkDriver` now implements `BlockDeviceDurabilityPortV1`. Its ordered
flush succeeds only after negotiated `VIRTIO_BLK_T_FLUSH` completes with an OK
device status; timeout is reported as indeterminate and FUA remains explicitly
unsupported. Focused source-contract coverage and the existing interrupted
FAT32 replace/recovery fixture pass. The available `bin/simple` identified
itself as a Rust bootstrap seed, and no live ARM64 QEMU writable-disk reboot was
run in this lane, so the bug remains OPEN pending admitted self-hosted compile
and fresh-process hardware/QEMU persistence proof.

## Ownership repair follow-up 2026-09-23

The zero-copy interfaces remain enabled. Driver-owned, caller-region, and
`SharedDmaBuffer` requests acquire the same target-native atomic single-request
authority backed by boot-initialized static storage
before descriptors or scratch DMA are allocated. A successful or device-error
completion releases that scoped authority only after the exact used-ring head
is validated and descriptors are reclaimed. Timeout or malformed completion
permanently quarantines the queue, resets the VirtIO device, and waits for
status-zero acknowledgement before a caller-owned region can return. Failure
to acknowledge reset panics rather than exposing memory the device may still
access. This timeout-only reset adds no work to the successful zero-copy path.

Descriptor flags/next encoding, partial-allocation rollback, overflow-safe
capacity checks, and monotonic write/flush epochs now use production helpers
covered by the focused durability boundary spec.

TODO(simpleos-qemu): once the admitted ARM64 SimpleOS phase environment is
available, run the focused spec with the self-hosted runner, then run a
writable virtio-blk QEMU power-cut/reboot scenario proving acknowledged writes
become persistent only after FLUSH and a forced timeout/reset never permits DMA
into a returned or reused buffer. Capture latency and maximum RSS against the
prior zero-copy baseline; reject steady-state throughput or memory regression.
Also fault-inject the production CAS and reset-ack provider (not only the pure
transition helpers) to prove competing acquisition, partial descriptor rollback,
late completion quarantine, and non-acknowledged reset fail closed.

## 2026-11-03: preserve the VirtIO sector unit during initialization

Both `VirtioBlkDriver.init_ok` and `virtio_blk_arm_init` negotiated only the
FLUSH feature, then read the optional `blk_size` configuration field and
assigned it to `sector_size`. A nonzero 4096-byte hint made owned reads reject
the device's sector size and made 512-byte writes fail the exact-sector check.
Increasing the payload instead exceeded the bounded 1024-byte DMA scratch
slot. This prevented the existing FAT32 durable-write path from operating.

The two initialization routes now retain 512-byte transfer sectors and do not
read the unnegotiated hint. The
[VirtIO 1.2 block-device configuration contract](https://docs.oasis-open.org/virtio/virtio/v1.2/virtio-v1.2.html)
defines `blk_size` as an optional I/O hint; protocol sector units remain 512
bytes. Existing write/FLUSH completion and recovery checks remain necessary.

The focused durability-boundary spec records a structural regression for both
initialization routes. It is not a substitute for executing initialization
against device MMIO or for proving persistent storage. With an admitted ARM64
runtime, the required device fixture must expose capacity in 512-byte units,
offer FLUSH, set the unnegotiated `blk_size` field to 4096, and initialize through
each route. Assert `sector_size == 512`, no read of configuration offset 276,
exact 512-byte write/read parity at two adjacent LBAs, rejection of partial
sectors, and successful negotiated FLUSH. Repeat with `blk_size` 0 and 512,
and require FLUSH rejection when that feature is absent. A second QEMU process
must then read the acknowledged data from the same disk image before making
any durability acceptance claim. None of those target executions was run by
this source-repair lane; the bug remains open pending its full acceptance.
