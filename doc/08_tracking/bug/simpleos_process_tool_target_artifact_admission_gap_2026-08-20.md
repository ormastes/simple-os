# SimpleOS process tool target artifact admission gap
## Open 2026-09-16 — needs owner triage

Reviewed in the 2026-09-16 bug-ledger normalization pass; no resolution
evidence found in the body. This is bookkeeping, not verification.

**Status:** OPEN — release blocker
**Owner:** process-tool package, launcher, loader, and target-build owners
**Found:** 2026-08-20

## Current state

The canonical process-monitoring implementation reads the bounded kernel task
snapshot through `os.userlib.process`, and `/usr/bin/ps` has an exact artifact,
package, and launcher contract. Shell direct, alias, background, pipeline, and
`which` paths cannot use the old in-process builtin or PATH fallback.

The package has no target-native bytes, digest, or loader-owned admission token.
The launcher therefore returns exit 126 with
`PROCESS_TOOL_TARGET_ARTIFACT_TOKEN_UNAVAILABLE`, and the primary-tool manifest
truthfully keeps the process row `Blocked`.

## Required closure evidence

- Build and stage exact `/usr/bin/ps` artifacts for x86_64, AArch64, and RV64.
- Bind artifact digests and loader authority without a public mint seam.
- Execute help, version, normal listing, filter, malformed-option, and task-list
  failure behavior from FAT32, DBFS, and NVFS.
- Retain target/runtime receipts and representative latency/RSS evidence.


## Round-10 verdict note (2026-11-06)
RELEASE BLOCKER reviewed in depth. Verdict: host-blocked (not closable by code in this lane). src/os/services/launcher/launcher_process_tool_gate.spl is correctly fail-closed: it returns PROCESS_TOOL_TARGET_ARTIFACT_TOKEN_UNAVAILABLE because the package digest and receipt id name no real bytes. Closure needs (1) target-native /usr/bin/ps for x86_64, AArch64 and RV64 built by the image pipeline, (2) independently computed digests bound by a loader-owned token with no public mint seam, (3) help/version/list/filter/malformed/task-list-failure runs from FAT32, DBFS and NVFS under real-firmware QEMU plus the board path (board-runnable rule), (4) latency/RSS receipts. Minting a token or flipping the manifest row from Blocked without those bytes would fake admission. The blocked contract is pinned by test/01_unit/os/process_tool_artifact_contract_spec.spl. Owner decision: ship with ps Blocked and documented, or hold for the QEMU artifact lane.


## Triage 2026-11-13 (lane p3-async-20261113, base 80a8116e5e2) — still host-blocked on this lane

No change possible from a Windows bug-fix lane: closure still requires
(1) target-native `/usr/bin/ps` bytes for x86_64, AArch64 and RV64 from the
image pipeline, (2) loader-owned digest/token binding with no public mint
seam, (3) help/version/list/filter/malformed/task-list-failure runs from
FAT32, DBFS and NVFS under real-firmware QEMU plus the board path, and
(4) latency/RSS receipts. The launcher gate
(`launcher_process_tool_gate.spl`) is correctly fail-closed on this base —
flipping the manifest row or minting a token without those bytes would fake
admission. The Round-10 verdict (2026-11-06) stands; owner decision is ship
with `ps` Blocked-and-documented vs hold for the QEMU artifact lane. No
source change.

## Lane note 2026-12-11 (rel100-ss2-lane-a) — malformed `-p` operand no longer traps

`ps_tool._parse_pid` called `text.parse_u64()`, which does not exist, so
`ps -p not-a-pid` failed with `method parse_u64 not found on type str` instead
of the usage error (exit 2) the artifact contract requires
(`process_tool_artifact_contract_spec` 3/4). It is now a strict 1..19-digit
decimal parse; the spec also pins empty, signed, trailing-garbage,
leading-space and 20-digit operands (4/4, Rust seed runner). The same missing
method is still called by `kill_tool.spl:69`, `nice_tool.spl:28` and
`netcat_tool.spl:44,95` (not changed here). The admission gap itself is
unchanged: still blocked on target-native `/usr/bin/ps` bytes, digest, loader
token and FAT32/DBFS/NVFS evidence.

## Lane note 2026-12-11 (rel100-ss2-p2a) — the remaining `parse_u64` call sites

`kill_tool`, `nice_tool` (PID and priority, which also called a nonexistent
`text.parse_u8()`) and `netcat_tool` (connect and listen port) now share one
strict parser, `os.tools.strict_decimal.parse_strict_decimal_u64` (1..19 ASCII
digits, no sign/whitespace/suffix); `ps_tool` uses it too instead of its own
copy. A malformed operand returns the tool's usage error before any syscall or
socket; netcat additionally requires 1..65535. Pinned by
`process_tool_artifact_contract_spec` (5/7 before, 7/7 after) and
`netcat_listen_spec` (3/4 before, 4/4 after), Rust seed runner, interpreter
mode. The admission gap itself is unchanged.
