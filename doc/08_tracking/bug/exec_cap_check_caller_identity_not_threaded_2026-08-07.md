# `exec_cap_check`'s scalar-caller ABI cannot carry a real `CapabilitySet` — every non-kernel caller is unconditionally denied, not "checked"

**Date:** 2026-08-07
Status: VERIFICATION_PENDING (P2) — fixed in hosted code 2026-12-15; QEMU real-firmware + board run pending (see "Fix 2026-12-15" at end)
Status re-verified 2026-08-17 by source inspection (triage shard 01).
proven — re-verified 2026-08-10: `bin/simple test
test/01_unit/os/kernel/loader/cap_exec_gate_spec.spl --no-cover-check` →
`Results: 8 total, 8 passed, 0 failed`; threading a real caller identity into
it still requires the `Scheduler`/`TaskControlBlock` architecture change
described below and is out of scope for a spec-only or gate-only change)
**Severity:** Medium — not a live security hole (see "Reachability audit"
below: nothing userspace-reachable calls the affected entry points with a
nonzero caller today), but it blocks WP-21's stated goal of a genuinely
capability-gated `fs_exec_spawn` family.
**Plan:** `doc/03_plan/language/assurance/aerospace_hardening_plan_2026-08-07.md`
(WP-21)

## Summary

`src/os/kernel/loader/cap_exec_gate.spl`'s `exec_cap_check(caller: i64, path:
text) -> i32` is the gate every `fs_exec_spawn_as` / `fs_exec_spawn_with_recipe`
/ `fs_exec_spawn_ring3_with_recipe` call site consults before loading
executable bytes. Before this session's fix it built a **fresh, empty**
`os.kernel.ipc.capability.CapabilityManager` per call
(`records: [TaskCapRecord]` starts `[]`), so `check()` → `_find_record` → nil
→ `false` for every kind, for every caller, always. The old header comment
said "this gate never denies today" — that was only half true: an
always-empty manager can also never ALLOW. A nonzero caller was permanently
stuck at "always denied", regardless of what it actually held, which made any
deny-only spec against it vacuous (it would pass whether or not the
capability-matching logic works at all).

## What this session fixed

Added `exec_cap_check_caps(caps: CapabilitySet, path: text) -> i32` — the real
check, built on `CapabilitySet.has(...)`, the SAME model
`TaskControlBlock.capabilities` and `src/os/kernel/loader/spawn_authority.spl`
already use in production (not the disconnected `ipc.cap_manager`/
`TaskCapRecord` store, which is a documented dead store in its own right —
see `execve_spec_blocked_by_dead_ipc_cap_gate_and_missing_rt_copy_user_byte_2026-08-06.md`).
Proven both directions in
`test/01_unit/os/kernel/loader/cap_exec_gate_spec.spl` (8/8, sabotage-verified:
forcing the function to always return 0 turned the 4 deny cases red, reverting
restored 8/8) — a caller pledged to a `CapabilitySet` missing FileExec or
ProcessSpawn (or scoped to the wrong path prefix) is denied; a caller holding
both (or the unpledged ambient-full set) is allowed.

`exec_cap_check(caller, path)` itself is UNCHANGED in behavior: caller == 0
(kernel-origin sentinel) passes, every other caller is denied. It is now
explicit in both the code comment and this doc about WHY it can't do better.

## What's still missing: caller → `CapabilitySet` lookup

`exec_cap_check_caps` needs a real `CapabilitySet` to check. The only place
one exists for a given caller task is `TaskControlBlock.capabilities`
(`src/os/kernel/scheduler/scheduler_types.spl:92`), reachable only through a
live `Scheduler` (e.g. `scheduler.tasks[...]` or a lookup keyed by
`TaskId`). But `fs_exec_spawn_as` / `fs_exec_spawn_with_recipe` /
`fs_exec_spawn_ring3_with_recipe` (`src/os/kernel/loader/fs_exec_spawn.spl`)
take only a bare `caller: i64` scalar — no `Scheduler` or `TaskControlBlock`
handle — because `fs_exec_prepare_spawn_from_bytes` builds its OWN throwaway
bootstrap `Scheduler` internally
(`_fs_exec_new_bootstrap_scheduler()`, `fs_exec_spawn.spl:168`). This is the
exact same gap `_fs_exec_parent_caps`'s own `TODO(boot-seal)` comment already
names one line up:

> "thread the calling task's real `TaskControlBlock.capabilities` into
> `fs_exec_prepare_spawn_from_bytes`... Must land with the boot-side seeder in
> the arming session."

Closing this requires either (a) passing the live production `Scheduler`
into the fs-exec bridge instead of building a throwaway one (a real
architecture change — the bridge currently constructs a fresh 1-CPU
scheduler specifically so it doesn't need one), or (b) a separate persistent
`caller: i64 -> CapabilitySet` lookup table seeded at task-creation time,
independent of which `Scheduler` instance is in scope. Neither is safe to
improvise as a side effect of a capability-gate fix — pick one deliberately,
with its own design pass.

## Reachability audit (2026-08-07) — not a live hole today

Grepped `src/os/`, `src/app/`, and `examples/09_embedded/` for every call site
of the caller-less convenience wrappers (`fs_exec_spawn(`, `fs_exec_spawn_ring3(`)
and the caller-bearing ones invoked with a literal `0`:

- `src/os/kernel/arch/{riscv32,riscv64}/console.spl` call
  `fs_exec_spawn_with_recipe(0, SPAWN_RECIPE_CONSOLE_SHELL, path, argv, [])` —
  kernel console shell launch, trusted kernel-origin context. Legitimate.
- `src/os/kernel/loader/arm_fs_exec_spawn.spl`'s `arm_fs_exec_spawn_path` (arm64)
  calls `arm64_fs_exec_spawn(path, [], [])` — a boot/QEMU acceptance probe
  entry (`arm_fs_exec_spawn_hello_world_smf`), not userspace-reachable.
- No other production call site references the bare wrappers.

The REAL userspace-reachable syscalls that spawn/exec processes —
`_handle_exec_state` (`src/os/kernel/ipc/syscall_process.spl:307`),
`_handle_spawn_binary_state` (`:746`), `_handle_spawn_state` (:231`) — do
**not** go through `fs_exec_spawn` at all. They call `scheduler.get_current()`
(`_ambient_spawn_caller`, `:106`) for real caller identity and gate through
`spawn_authority_ambient_caps`/`_spawn_caps_for` directly. So
`Scheduler.get_current() -> TaskId` (`scheduler_lifecycle.spl:355`) IS a real,
already-used current-task-identity primitive — it's just not reachable from
inside the fs-exec bridge's own throwaway scheduler, which is the gap this
doc is about.

## Unblock condition

File tracked; unblock when either (a) or (b) above lands and
`exec_cap_check(caller, path)` is updated to build a real `CapabilitySet` for
`caller` and delegate to `exec_cap_check_caps` instead of denying outright.

## Fix 2026-12-15 (verification pending)

Option (a) for the one scalar-caller site that has a live `Scheduler`:

- `cap_exec_gate.spl`: new `exec_cap_check_caller(caller, caller_caps:
  CapabilitySet?, path)`. Order: `caller == 0` passes (kernel sentinel,
  unchanged, no lookup); `caller < 0` denied (malformed); `caller_caps` None
  denied (unknown caller); otherwise `exec_cap_check_caps`. The module stays
  scheduler-free. `exec_cap_check(caller, path)` is now its no-caps form, so
  `fs_exec_spawn_as` / `fs_exec_spawn_with_recipe` (no scheduler in scope; they
  return -13 after the gate anyway) keep the same fail-closed behavior.
- `fs_exec_spawn.spl`: `fs_exec_caller_caps_v1(scheduler, caller)` reads the
  caller's `TaskControlBlock.capabilities` via `Scheduler.get_task`.
  `fs_exec_adopt_authenticated_v1` gates on it and, for a resolved nonzero
  caller, uses that set as the `spawn_authority_spawn_caps` parent bound
  (same as `fs_exec_adopt_authenticated_with_launch_v1`).
- `fs_exec_adopt_authenticated_caps_v1` takes an already-pinned
  `caller_caps`; the arm64 with-launch path now passes its consumed
  scheduler capability snapshot through it, so the outer and inner gates and
  the child parent bound all use that one set. Before, the inner
  `exec_cap_check(caller)` denied every nonzero caller the outer
  `exec_cap_check_caps(caller_caps)` had admitted. Both gates still run.
- Kernel caller 0 keeps `_fs_exec_parent_caps` (its `TODO(boot-seal)` is
  unchanged).

Evidence: `test/01_unit/os/kernel/loader/cap_exec_gate_spec.spl` RED 15/17
(both admit cases) -> GREEN 17/17; sabotage (gate returns 0 for a resolved
caller) -> 14/17. Related specs `x86_64_fs_exec_spawn_spec` (1/6),
`fs_exec_live_scheduler_spec` (1/10), `spawn_enforcement_wiring_spec` (5/6)
fail with the same counts before and after the change (pre-existing; they
give no regression signal either way).

Still pending: SimpleOS QEMU real-firmware and physical-board run of an
authenticated fs-exec with a nonzero caller. No hosted spec drives
`fs_exec_adopt_authenticated_v1` / `_caps_v1` itself (needs a loader authority
token fixture); the resolver + gate composition is what is unit-tested.

Unmigrated recipe: `spawn_authority_spawn_caps` ignores the parent bound, so
while the bootstrap window is unsealed an admitted nonzero caller's child gets
`spawn_full()` (same as the existing with-launch seam). Production facades
(x86_64/arm64 authenticated entries) pass `submission.caller`; the arm64
with-launch admit path is the one newly reachable.

### Review fixes 2026-12-15

- `fs_exec_adopt_child_caps_v1(caller, caller_caps, recipe)` picks the child
  set for both adopt entries. A nonzero caller under an unmigrated recipe is
  refused (-13): that recipe takes the ambient path, which returns
  `spawn_full()` while bootstrap is unsealed (or for root) and ignores the
  parent bound. Kernel caller 0 is unchanged. Migrated recipes are minted
  from the caller's own set.
- `fs_exec_caller_caps_v1` returns None for a Zombie/PreparingExit task and
  documents its trust assumption: `caller` must already be an authenticated
  identity; ids are not generation-checked, so sites holding a pinned
  snapshot pass it to `fs_exec_adopt_authenticated_caps_v1`.
- Spec RED 19/21 (unmigrated escalation, zombie caller) -> GREEN 21/21.
  No hosted spec calls `fs_exec_adopt_authenticated_caps_v1` itself: it needs
  a loader-issued `ExecutableAuthorityTokenV1`, and the only tests that name
  the adopt entries are source-text contracts. The child-set helper it calls
  is asserted directly.
- Pre-existing, not fixed here: `arm64_authenticated_media_fixture.spl:130`
  passes 10 args to a 9-param fn; `fs_exec_adopt_authenticated_with_launch_v1`
  has the same unmigrated-recipe ambient path for nonzero callers.
