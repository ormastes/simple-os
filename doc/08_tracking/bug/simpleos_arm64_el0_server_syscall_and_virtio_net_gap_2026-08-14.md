# SimpleOS ARM64 EL0 server syscall and VirtIO-net gap (2026-08-14)

**Status:** FIX IMPLEMENTED, VERIFICATION PENDING — projected from `bug_db.sdn` status `fix-implemented-verification-pending` on 2026-12-11; this record had no Status line.
## Open 2026-09-16 — needs owner triage

Reviewed in the 2026-09-16 bug-ledger normalization pass; no resolution
evidence found in the body. This is bookkeeping, not verification.

## Status

Claimed by `arm64_net_runtime_impl`; **partially fixed, still open** until real
VirtIO-net and QEMU evidence prove the affected paths. This record is the
source-edit ownership claim.

## Exact pre-fix reproduction

- `examples/09_embedded/simple_os/arch/arm64/boot/baremetal_stubs.c:1211`
  dispatches only exit, getpid, debug output, and device/DMA calls; every other
  mounted EL0 syscall returns `-38` (`ENOSYS`).
- `src/os/kernel/abi/syscall_shim_net.spl:45` through the syscall-76 shim send
  pointer-shaped POSIX arguments to `src/os/kernel/ipc/syscall_net.spl`, whose
  `_forward_net_ipc` is an unconditional `-38`. In particular, the ABI docs say
  `a1` is a `sockaddr` pointer while the IPC helper treats it as a packed IPv4
  scalar. An ordinary mounted HTTP executable therefore cannot bind, listen,
  accept, send, or receive.
- `examples/09_embedded/simple_os/arch/arm64/boot/baremetal_stubs.c:3439`
  leaves ARM64 VirtIO-blk writes as `ENOSYS`, so the FAT32 database durability
  path cannot honestly persist a value.
- ARM64 QEMU has no boot entry that discovers a real VirtIO-net transport,
  starts the shared `NetstackService`, and binds it to IPC port 2. Existing
  loopback support is not host-visible NIC evidence.

## Owner and boundary rationale

The shared pure-Simple ABI/network/file owners are inspected and fixed first:
`src/os/kernel/abi`, `src/os/kernel/socket_compat.spl`, `src/os/services/netstack`,
and `src/os/services/vfs`. C/assembly changes are permitted only for the proven
EL0 trap/runtime or MMIO boundary in the ARM64 boot capsule. The kernel owns
mutable fd, socket, filesystem, and NIC queue state; EL0 supplies bounded copied
bytes or validated user virtual addresses and receives scalar result receipts.
No user pointer becomes an unbounded shared loan.

## Acceptance and regressions

1. Raw syscall shims 71--76 validate and marshal POSIX `sockaddr_in` and byte
   buffers into the shared socket owner rather than `_forward_net_ipc`.
2. Invalid/null/short address inputs fail with `-EFAULT`/`-EINVAL`; this is the
   adjacent pointer-boundary regression.
3. ARM64's real SVC dispatcher reaches the same syscall contract for mounted
   EL0 code, with no marker/x86 substitution.
4. A real QEMU VirtIO-net device backs host-visible TCP, and the retained
   `SimpleOsServerExecutionReceiptV1` records mode `qemu-arm64-cpu`.
5. ARM64 block writes and reboot persistence are proven against the mounted
   filesystem, or this record remains open with the exact failing gate.

## Resume commands

Use the canonical ARM64 media builder and QEMU system gate selected by the
server execution matrix. Run each unchanged criterion once and stop after at
most three distinct fix cycles. Do not accept the x86 server gate, loopback, or
serial markers as ARM64 network/database proof.

## 2026-08-14 implementation handoff

- `src/os/kernel/abi/syscall_shim_net.spl` now routes IDs 71--76 to the shared
  POSIX socket owner. `sockaddr_in` and send payloads use
  the architecture-selected `user_copy` facade. ARM64 delegates to the recorded
  TTBR0 page-table owner, verifies every crossed page as EL0-accessible (and
  writable for copyout), rejects wraparound, and translates each byte before
  access. Other architectures retain the generic VMM walker. Null, short, wrapped,
  high-half/cross-boundary, oversized, and unsupported address-output shapes
  fail before dereference.
- Address representation was checked against all three owners:
  `socket_compat.sockaddr_in`, `socket_compat._ipv4_addr_text`, and
  `userlib.net._pack_sockaddr` store IPv4 octet 0 in the low byte; POSIX port
  bytes remain network-big-endian.
- ARM64 `userlib__syscall_raw__syscall` now selects exact kernel-local
  `spl_arm64_net_*_direct` exports only after the real MMIO NIC reports ready;
  otherwise it falls back to the generic owner or fails closed with `ENOSYS`.
  Syscall 33 removes/reuses network descriptors and then routes non-owned fds
  to VFS close. Syscall 78 reaches the filesystem sync owner.
- Adjacent regressions were added to both registered syscall-shim spec mirrors.
  The admitted Stage-2 compiler could not execute them: its single diagnostic
  compile stopped on pre-existing unsupported grammar in
  `src/os/kernel/loader/process_image.spl` and other shared kernel modules.
  This is not PASS evidence and was not retried.
- The ARM boundary now owns a modern VirtIO-MMIO NIC with bounded RX/TX rings,
  feature/status negotiation, cache maintenance, interrupt acknowledgement,
  and deterministic polling wired into the shared `NetstackService`. Host C
  syntax and `git diff --check` pass for the converged source.
- The ARM C network dispatcher now fails closed unless the architecture-neutral
  `spl_shim_net_capability_check` authorizes the current scheduler task through
  the canonical `IpcManager.cap_check` owner. This gate precedes both direct
  NIC and generic fallback dispatch; unlinked capability ownership denies.
- File open/read require the canonical `FileRead` authority; write/sync require
  `FileWrite`. Close remains always allowed because it only releases a
  caller-owned descriptor. The ARM launch installs the scheduler task's exact
  capability pouch into its fresh IPC manager before enabling either gate.
- Direct network descriptors are keyed by scheduler task, deny stale cross-task
  use, and are closed/removed at EL0 teardown. Every consumed VirtIO RX entry
  is reposted even for malformed ids/lengths or undersized caller buffers, so
  the bounded receive queue conserves descriptors. ARM ring-3 device syscalls
  80--87 now fail closed rather than exposing ambient device/BAR/DMA/IRQ
  authority. RX ownership is tracked per descriptor; a malformed or duplicate
  completion with no trustworthy posted owner fails and disables the device
  instead of guessing a descriptor identity.
- Still open: storage policy currently forbids builds/QEMU, so device init,
  cross-page EL0 copy, and host-visible HTTP remain unproved live criteria.

## 2026-11-03 transmit-ring owner repair

Current source contains the checked syscall shims, direct socket exports and
the VirtIO-MMIO transport; the original unconditional-ENOSYS description is
not the current implementation boundary. A concrete remaining transport bug
was found in `rt_arm64_virtio_net_send`: it published a reusable descriptor at
`avail.ring[descriptor_id]` instead of the split-ring producer position
`avail.idx % queue_size`. Outstanding descriptors retained after timeouts make
these values independent. The device can consume a stale descriptor ID and
leave the newly submitted frame waiting until timeout.

The publisher now indexes the ring by its producer cursor and stores the
selected descriptor ID as the entry value. Descriptor ownership, timeout
retention, completion validation and the shared network service are unchanged.

`python3 scripts/check/check-arm64-net-tx-ring-cursor.py [deleted 2026-11-26] --negative-control`
executes the extracted production C sender against a device-side available-ring
consumer. All 56 cursor/descriptor combinations, including 16-bit wrap, pass;
payload bytes and unrelated descriptor ownership are checked. Restoring the
old publication expression fails the same fixture. Before the repair, the
actual sender failed with producer 0, reusable descriptor 1 and timeout -110.
The complete C capsule also passed ARM64 freestanding syntax checking (one
pre-existing signed-shift warning at `_rt_int_fits_tagged`).

This is bounded host transport-logic evidence, **not** live NIC, EL0 syscall,
host-visible HTTP, firmware boot or durable database admission. The broader
record stays open/in progress until its real target acceptance gates pass.


## 2026-11-07 generic socket route + missing port-provenance owner

Re-checked on `origin/release/1.0.0` (`0e56cc6bade`) by code analysis and a
host spec; no QEMU or board run was available.

- **Headline not reproduced on the ARM64 route as written.** ARM64 EL0
  syscalls 70--76 dispatch at
  `examples/09_embedded/simple_os/arch/arm64/boot/baremetal_stubs.c:1474-1480`
  through `arm64_dispatch_net_shim` to the direct NIC exports or to the
  `spl_handle_net_*` shims (`src/os/kernel/abi/syscall_shim_net.spl`), which
  use `syscall_net_portable_v1`. None of them reach `_forward_net_ipc`.
- **Real defect on that same route.** The portable owner calls
  `posix_bound_port_for_fd` / `posix_server_port_for_fd`
  (`src/os/kernel/ipc/syscall_net_portable_v1.spl` 72/74/75/76 authority
  checks). No ancestor of `release/1.0.0` or `main` defines them: they came in
  as dangling references with the single-parent squash `e274cd33719`. So
  listen/accept/send/recv through the shim failed at resolution
  (`semantic: function posix_bound_port_for_fd not found`). Fixed in
  `src/os/kernel/socket_compat.spl` with plain parallel-array registries (no
  lock): bind records the bound port, accept records the listener's port on
  the accepted fd, close clears both.
- **Generic dispatcher fork.** `syscall_handler` (`src/os/kernel/ipc/syscall.spl`,
  used by the x86_64 trap bridge fallthrough) sent 70--76 to `_handle_net_*` ->
  `_forward_net_ipc`, behind wildcard `NetListen(0)`/`NetConnect(0)` checks.
  That forwarder did not even type-check (`IpcMessage` has no `payload_addr`).
  70--76 now go through the same portable owner (bind via
  `portable_net_bind_args_checked_v1`), and the dead handlers and forwarder
  were deleted. Real IPC forwarding to netstack port 2 already lives in
  `socket_compat` (`_net_ipc_request`); a second forwarder was not added.
- Syscall 77 (`_handle_net_if_config`) has no owner anywhere and still
  returns ENOSYS honestly.
- Spec `test/01_unit/os/kernel/ipc/generic_syscall_net_portable_route_spec.spl`:
  base 0/5 passed (-1 under the exact grant, IpcMessage semantic error, -1 where
  -14 expected); fix 5/5 passed. `portable_net_shim_capability_spec` 3/3.
  `riscv64_syscall_net_parity_spec` went 5/9 -> 7/9; the 2 that still fail want
  routing text in `src/os/kernel/arch/riscv64/syscall.spl` that is not there
  (riscv lane, not touched here). `syscall_spec` and `syscall_shim_spec` die
  with no exit status on this runner both before and after the change.
- Not restored: `e274cd33719` also rewound `socket_compat`'s loopback
  (`os.kernel.net.loopback_socket`) integration that the
  `syscall_shim_net.spl` docstrings still describe. Separate finding for the
  socket owner; not changed here.
- On non-x86_64 targets `socket_ipc_send_bytes` fails closed (ENOSYS -> EIO), so
  ARM64 sockets still work only through the direct VirtIO-net exports.

- **Review follow-up (same day).** The first version kept port provenance in
  side tables keyed by descriptor number and cleared them only in
  `posix_close_socket`. Raw `fd_close`, `fd_set` over an occupied slot,
  `fd_dup2`, close-on-exec and process exit then left a stale port on a
  reused number, so 72/74/75/76 could be checked against the wrong socket.
  Provenance now lives on the fd table's open-file description
  (`of_net_bound_ports` / `of_net_server_ports` in `src/os/kernel/fd_table.spl`):
  dup shares it, and every release path resets it. A port-0 (ephemeral) bind
  records 0, so listen on it needs exactly `NetListen(port: 0)`.
  `test/01_unit/os/kernel/socket_port_provenance_spec.spl`: 3/7 with the side
  tables, 7/7 now. The RV64 dispatcher (`src/os/kernel/arch/riscv64/syscall.spl`)
  has no 70--76 route and still returns ENOSYS; it does not share this owner
  yet. `syscall_fd_spec` is 8/12 both before and after this change.

**Still unverified:** no ARM64 QEMU real-firmware boot and no physical-board
run (board-runnable.md). Acceptance criteria 3--5 (live EL0 SVC route, real
VirtIO-net host-visible TCP, block-write persistence) stay open, and so does
this record.
