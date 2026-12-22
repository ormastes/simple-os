# Provider path digest check is not bound to the mapped file handle

Date: 2026-08-16
Status: CLOSED — 2026-12-22 (Wave 4A verified on thor)

## Impact

`provider_admit_dynamic_v1` reads and hashes the declared provider path before
calling `dynlib_open(path, ...)`. This correctly rejects a wrong byte identity
before mapping in the ordinary case, but the file can be replaced between the
read and the path-based open. Native library initializers may execute during
open, so hashing the path again afterward would detect the race too late.

The current source must therefore not be described as cryptographically
binding the locked artifact digest to the mapped image under a hostile writer.
Path, digest shape/value, capability, host/interface version, symbol
callability, and query stability checks remain useful fail-closed checks.

## Unblock condition

1. Add an owner API that opens the provider without following a mutable path,
   returning an immutable file/descriptor handle plus identity metadata.
2. Hash the bytes from that handle, then map/load from the same handle (or from
   an atomically published content-addressed immutable snapshot).
3. Bind target/signature evidence to the same admitted handle before any
   initializer or provider code can run.
4. Add a controlled replacement-race fixture and one admitted native run.

Do not paper over this with a second path hash after `dynlib_open`; that is
diagnostic only and cannot undo already executed load-time code.

## Triage 2026-11-25 (p2w4-ac lane, release/1.0.0)

Reconfirmed unchanged: `grep -rn "dynlib_open_handle\|dynlib_open_fd" src/os/`
still returns no hits — the immutable-handle open API (unblock condition 1)
remains unbuilt. This is OS-dynlib-loader design/API work spanning the owner
boundary, not a bounded single-file fix, and the controlled replacement-race
fixture (condition 4) would additionally need a native run this host cannot
produce. Left OPEN, no code change attempted; the 2026-09-13 triage below
stands.

## Triage 2026-09-13

Reconfirmed via source inspection: `src/os/smf/provider_loader.spl` still
hashes bytes read from the declared path and calls `dynlib_open(path, ...)`
as a separate, later step (`dynlib_open` imported from
`DynLibKind, dynlib_open, ...` at line 9; `provider_artifact_digest_v1`
hashes bytes at line 183). No immutable-handle open API exists yet in this
tree (`grep -rn "dynlib_open_handle\|dynlib_open_fd"  src/os/` — no hits).
The unblock condition (owner API that opens without following a mutable
path, returning a handle) is genuinely unbuilt design/API work spanning the
OS dynlib loader, not a single-file fix. Left OPEN, no code change
attempted.
