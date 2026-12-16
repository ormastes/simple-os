# Profile-switchable container algorithms: platform qualification

Status: OPEN

This tracks the remaining item 7 work after PR #1830. The implementation
status is FAIL, so landing that PR is not completion evidence. The owning
requirements are `doc/02_requirements/feature/profile_switchable_container_algorithms.md`
and the acceptance plan is
`doc/03_plan/sys_test/profile_switchable_container_algorithms.md`.

## Shared implementation gate (TODO 341)

Finish typed collection planning and MIR selection, all applicable P6 metrics,
generic key/value coverage, guarded `--explain-collection-plan` output, and
profile admission/cache invalidation. Execute the item 7 SPipe and integration
specs with an admitted, source-matched pure-Simple CLI. Record the compiler
source identity and binary SHA-256. A Rust bootstrap seed is diagnostic evidence
only. Keep this gate open until REQ-PSC-001 through REQ-PSC-008 and
NFR-PSC-001 through NFR-PSC-005 have executable evidence.

## macOS (TODO 342)

On a macOS host, run the admitted compiler's interpreter and supported native
backends against the same attributed set/map fixtures. Capture and replay a
target-matched `.sprof`; prove per-instance auto/forced selection, semantics,
wrong-target rejection, and source/cache invalidation. Retain scaling, allocation,
warm latency, and peak RSS receipts for the macOS target. Record unsupported
backends explicitly instead of reporting them as passes.

## Linux (TODO 343)

On a Linux host, run the same source-matched interpreter/native differential and
capture/replay gates, including generic keys, collision pressure, and wrong-target
rejection. Retain scaling, allocation, warm latency, and peak RSS receipts with
the target triple and binary SHA-256.

## Windows (TODO 344)

On a Windows host, run the admitted compiler's supported interpreter, JIT, and
native paths against the attributed fixtures. Prove profile capture/replay,
per-instance isolation, semantic parity, target mismatch rejection, and the
NFR scaling/memory/latency gates. Record any unsupported backend as such.

## FreeBSD (TODO 345)

After a source-matched FreeBSD toolchain is admitted, run the applicable
interpreter/native item 7 gates in FreeBSD or the canonical QEMU guest. Prove
target-specific profile admission and semantics; retain the target, binary
identity, command/status, timing, memory, and log receipts. This is separate
from the existing general FreeBSD bootstrap TODO 319.

## SimpleOS and remaining supported targets (TODO 346)

For each supported SimpleOS target/backend, run the attributed collection
fixtures in an executable target or QEMU environment, then verify the same
semantic and profile-selection contract. Capture target identity and a
cross-target rejection case. Add any other supported target to the evidence
matrix before closing this row; label targets without an executable backend
as unsupported rather than passed.

Closing any platform row requires the shared implementation gate and retained
evidence for that platform. No platform row is marked complete by PR #1830.

## Re-scope and Linux seed-diagnostic run (2026-12-03)

Scope note: "container" in these rows means the collection algorithm of a
set or map (`@collection_algorithm`, `.sprof` v2 collection feedback). It does
not mean OCI or Podman containers. The Simple Orchestrator status doc
(`doc/03_plan/agent_tasks/simple_orchestrator_status_20261126.md`) tracks
OCI containers and has no item 7 content, so it is not updated here.

### Shared gate (TODO 341): NOT MET

- TODO 341 is still `open`.
- `test/03_system/seven_items_pending/item07_containers_spec.spl` holds eight
  `fail("NOT_IMPLEMENTED")` bodies, S7-I07-AC01 through AC08.
- `--explain-collection-plan` still emits `guard.typed_mir=unconnected`
  (`src/app/optimize/collection_plan_cli.spl:183`). This was re-checked on
  2026-12-03.
- Not re-audited on 2026-12-03 (source: the 2026-10-25 reconciliation and the
  sys_test plan): there is no typed planner-to-MIR lowering beyond literal
  membership, no aggregate-key `Ord` dispatch, and no adaptive-container
  resource benchmark.
- No admitted pure-Simple CLI exists on this host. `bin/simple` is the Rust
  seed (`--version` prints the seed warning), and there is no `bin/release/`.
  The self-hosted P4 rebuild belongs to another lane.
- Notable source changes since 2026-10-25 on the collection paths:
  - `25483f637d4` (W6 unified explain: `data_policy_explain`, `.sprof`
    ingestion, collection-site counter specs);
  - `3b704e2dc16` (C6 SortedArrayMap);
  - `263fe5e1122` (`.sprof` tag 260);
  - `c413a8b7b5d` (an unknown feedback site no longer matches the first
    profile);
  - `35baf4317e8` (AdaptiveTextMap presence);
  - nil-reader cleanups.

  None of these closes a gate item. Typed MIR is still `unconnected`.
- Running `item07_containers_spec.spl --tag in-development` on the seed gives
  8/8 FAIL, each with `NOT_IMPLEMENTED S7-I07-ACnn`.

Because the shared gate is not met, no platform row can close.

### Linux (TODO 343) seed-diagnostic receipts

These runs are diagnostic only. They do not count toward the row. Run details:

- Host: `aarch64-unknown-linux-gnu`, kernel 6.17.0-1032-nvidia.
- Source: `release/1.0.0` at `82c2471fa81`, in an isolated worktree.
- Binary: a pinned copy of the Rust seed, sha256
  `ea197a5440096eb56db34084fc02a42a5c9b3bcd25326571d8ff9cb17b63c9e1`. Its sha
  was identical before and after the runs.
- The seed reads `src/lib` from the worktree. strace showed it opening
  `<worktree>/src/lib/...`.
- Each run was a separate `systemd-run --user --scope -p MemoryMax=8G -p
  MemorySwapMax=0 timeout 1800 <seed> test --no-session-daemon <spec>`. Runs
  were serial, and each started only when available memory was at least 30G.
- Max RSS is the `/usr/bin/time -v` figure, which is the largest single
  process in the tree, not the sum of the tree.

| Spec | Result | Wall | Max RSS |
|---|---|---|---|
| `test/01_unit/compiler/parser/collection_algorithm_attribute_spec.spl` | 33/33 pass | 10 s | 298 MB |
| `test/01_unit/compiler/mir_opt/collection_plan_selection_spec.spl` | 31/31 pass | 2 s | 310 MB |
| `test/01_unit/compiler/mir_opt/collection_plan_explain_spec.spl` | 7/7 pass | 5 s | 304 MB |
| `test/01_unit/lib/nogc_sync_mut/src/collections/adaptive_text_map_spec.spl` | 10/10 pass | 4 s | 299 MB |
| `test/01_unit/lib/nogc_sync_mut/src/collections/adaptive_generic_collections_spec.spl` | 8/8 pass | 3 s | 304 MB |
| `test/01_unit/lib/nogc_sync_mut/src/collections/adaptive_profile_admission_spec.spl` | 5/5 pass | 6 s | 305 MB |
| `test/03_system/app/optimize/feature/sprof_loader_spec.spl` | 23/23 pass | 1 s | 308 MB |
| `test/02_integration/compiler/profile_switchable_attribute_it_spec.spl` | 8/8 pass | 5 s | 299 MB |
| `test/02_integration/compiler/profile_switchable_capture_arguments_it_spec.spl` | BLOCKED (0/1). `SIMPLE_QUALIFIED_RUNTIME` was unset, so `admit_source_matched_pure_simple_runtime()` admitted nothing and the child exec path was empty (`exec: : Permission denied`, rc 126). | 4 s | 299 MB |
| `test/03_system/app/compiler/feature/profile_switchable_container_algorithms_spec.spl` | BLOCKED (0/11), as designed. Run 1 had `SIMPLE_QUALIFIED_RUNTIME` unset: every case reports "no qualified pure-Simple runtime admitted". Run 2 set it to the pinned seed: every case reports "is the Rust bootstrap seed; this lane forbids seed evidence" (`MissingEvidence`). The seed-banner refusal therefore works. | 3 s | 310 MB |
| `test/02_integration/compiler/profile_switchable_cli_feedback_it_spec.spl` (`SIMPLE_BIN=<seed>`) | FAIL on the seed (0/1). The probe was rerun by hand under the same cap with `--collection-profile-out=build/cap_manual.sprof`. It exits rc 0 and prints `COLLECTION_PROFILE_CLI: PASS` along with the in-process hash switches after load, but **no `.sprof` file is written**. The flag is parsed only by the pure-Simple CLI (`src/app/io/collection_profile_run.spl`) and has no match in `src/compiler_rust`, so the seed ignores it. All file-dependent assertions are therefore empty. This is a seed capability gap. The case needs the pure-Simple CLI. | 6 s | 309 MB |
| `test/02_integration/compiler/profile_switchable_native_feedback_it_spec.spl` (`SIMPLE_BIN=<seed>`) | FAIL / UNVERIFIED on the seed. Case 1 (a collection flag with no value is rejected before compiling) FAILs: the seed's `native-build` does not emit `requires an argument`. Case 2 (embedding measured auto storage) hit the runner's 900 s child budget (`reason=child-timeout`) during a seed `native-build --backend=llvm --entry-closure` (peak about 2.2 GB). Both are seed limits. The cases need the pure-Simple CLI. | 901 s | 2.3 GB |

What the seed run shows:

- The parser attribute, selection, explanation, adaptive-runtime and `.sprof`
  loader units are green on the interpreter.
- These are the interpreter-level slices of REQ-PSC-001, -002, -004, -005 and
  -006.
- None of it is admitted evidence.
- **No NFR-PSC measurement was run on Linux.** Scaling, allocation,
  warm-latency and peak-RSS receipts need the adaptive resource benchmark that
  row 341 still owes. Seed numbers would not count in any case. The RSS and
  wall figures in the table above are runner costs, not NFR receipts.
- None of the 343 closing evidence exists yet:
  - capture and replay through `simple run`;
  - the interpreter-versus-native differential;
  - generic and aggregate keys under collision pressure;
  - wrong-target rejection on a real native build;
  - scaling, allocation, warm-latency and RSS receipts with the target triple
    and binary SHA-256.

### Per-row status (2026-12-03)

| Row | Status | What closes it | What exists | What is missing |
|---|---|---|---|---|
| 341 (shared) | OPEN | REQ-PSC-001..008 and NFR-PSC-001..005 executed by an admitted, source-matched pure-Simple CLI, with the source identity and binary SHA-256 recorded | Adaptive set and map runtimes. The parser attribute and site identity. `.sprof` v2 capture and loader. Literal-membership MIR consumer. Advisory selection and explanation. The unit, integration and system specs listed above. | Typed CollectionPlan-to-MIR lowering. Aggregate `Ord` dispatch. Applicable P6 and join metrics. The adaptive resource benchmark (the two existing collection benchmarks cannot serve). Hot-path no-I/O instrumentation. The eight S7-I07 bodies. An admitted CLI. |
| 342 macOS | BLOCKED | Row 341, plus the doc's macOS gates on an admitted macOS binary | Nothing macOS-specific | No macOS host on this machine, and no admitted macOS runtime |
| 343 Linux | BLOCKED | Row 341, plus the doc's Linux gates and receipts | The seed-diagnostic receipts above | An admitted Linux pure-Simple CLI, and every row-341 implementation item |
| 344 Windows | BLOCKED | Row 341, plus the doc's Windows interpreter, JIT and native gates | Nothing Windows-specific. The 2026-10-03 Windows launchers were seeds and were not run. | No Windows host here, and no admitted Windows runtime |
| 345 FreeBSD | BLOCKED | Row 341, plus an admitted FreeBSD toolchain (after TODO 319), then the gates in the canonical guest | A QEMU bootstrap lane only | An admitted FreeBSD compiler. The QEMU smoke proves bootstrap (TODO 319), not item 7, and its default `QEMU_MEM` is 32G, so it was not run. |
| 346 SimpleOS and others | BLOCKED | Row 341, plus an executable target backend for each target and a cross-target rejection case | Nothing | An executable SimpleOS backend for these fixtures, and the target matrix |

### Resume plans

**Linux (343).** On a Linux host with an admitted, source-matched pure-Simple
`simple`, and only after row 341 lands, run each command one at a time under
`systemd-run --user --scope -p MemoryMax=8G -p MemorySwapMax=0`. Retain logs,
`/usr/bin/time -v`, `uname -m`, the binary sha256 and the source sha.

```sh
export SIMPLE_QUALIFIED_RUNTIME=/abs/simple SIMPLE_BIN=/abs/simple
$SIMPLE_BIN test --no-session-daemon test/03_system/app/compiler/feature/profile_switchable_container_algorithms_spec.spl
$SIMPLE_BIN test --no-session-daemon test/02_integration/compiler/profile_switchable_cli_feedback_it_spec.spl
$SIMPLE_BIN test --no-session-daemon test/02_integration/compiler/profile_switchable_native_feedback_it_spec.spl
$SIMPLE_BIN test --no-session-daemon test/02_integration/compiler/profile_switchable_capture_arguments_it_spec.spl
$SIMPLE_BIN test --no-session-daemon --tag in-development test/03_system/seven_items_pending/item07_containers_spec.spl
```

The run also needs the adaptive resource benchmark that row 341 still owes.

**macOS (342).** Needs an Apple host (the M4 used for TODO 8 qualifies) with
an admitted macOS `simple`. Run the same commands with `SIMPLE_QUALIFIED_RUNTIME`
set. Record the triple `aarch64-apple-darwin`, the binary sha256, and the
backends that are unsupported, by name. Keep `.sprof` files per target.

**Windows (344).** Needs a Windows host with an admitted `simple.exe` and the
llvm-mingw toolchain. The commands are the same. The qualified-runtime helper
reads `SIMPLE_QUALIFIED_RUNTIME` through `cmd.exe`. Add the JIT path where the
admitted binary supports it, and record it as unsupported otherwise.

**FreeBSD (345).** First close TODO 319:
`sh scripts/check/check-freebsd-bootstrap-qemu.shs --full`, which needs about
32G for the guest. Then run the same specs inside the guest with the admitted
FreeBSD binary, and retain the target, binary identity, command and status,
timing, memory and logs.

**SimpleOS (346).** Needs an executable SimpleOS target backend for the
fixtures under `test/fixtures/profile_switchable`, booted on real firmware
(see `.claude/rules/board-runnable.md`). Run the fixtures per target, then
include a cross-target `.sprof` rejection. List every other supported target
in the matrix, and mark a target with no executable backend as unsupported.
