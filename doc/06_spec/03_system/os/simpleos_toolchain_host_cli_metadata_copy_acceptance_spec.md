# SimpleOS Toolchain Host CLI Metadata-Copy Acceptance Specification

> Acceptance evidence for the compiler-owned B-HOST-CLI blocker of the SimpleOS toolchain/desktop umbrella (`simpleos_toolchain_deployment_desktop_boot_blockers_2026-08-14`): proves scalar-ID aligned-array metadata copying (append, update, missing-source no-op), verifies the production MIR owner keeps only scalar local IDs across its copy boundary, and confirms guest/OS QEMU qualification blockers R1-R6 remain tracked and fail-closed.

| Tests | Active | Skipped | Pending |
|-------|--------|---------|--------:|
| 3 | 3 | 0 | 0 |

<details>
<summary>Full Scenario Manual</summary>

# SimpleOS Toolchain Host CLI Metadata-Copy Acceptance Specification

Acceptance evidence for the compiler-owned B-HOST-CLI blocker of the SimpleOS toolchain/desktop umbrella (`simpleos_toolchain_deployment_desktop_boot_blockers_2026-08-14`): proves scalar-ID aligned-array metadata copying (append, update, missing-source no-op), verifies the production MIR owner keeps only scalar local IDs across its copy boundary, and confirms guest/OS QEMU qualification blockers R1-R6 remain tracked and fail-closed.

## At a Glance

| Field | Value |
|-------|-------|
| Category | System (OS / Compiler Toolchain) |
| Status | Active |
| Requirements | `simpleos_toolchain_deployment_desktop_boot_blockers_2026-08-14` |
| Bug Record | `doc/08_tracking/bug/simpleos_toolchain_deployment_desktop_boot_blockers_2026-08-14.md` |
| Verify Unit Spec | `test/01_unit/compiler/scalar_metadata_copy_spec.spl` |
| Native Fixture | `test/fixtures/native_scalar_metadata_copy/main.spl` |
| Source | `test/03_system/os/simpleos_toolchain_host_cli_metadata_copy_acceptance_spec.spl` |
| Updated | 2026-12-13 |
| Generator | `simple spipe-docgen` (Simple) |

## Overview

The SimpleOS toolchain/desktop umbrella (`doc/08_tracking/bug/simpleos_toolchain_deployment_desktop_boot_blockers_2026-08-14.md`) was first blocked by a host CLI crash (`B-HOST-CLI`): self-hosted Stage 3 died with SIGSEGV in `MirLowering.remember_local_hir_type`, called from `maybe_copy_array_value`, because a `HirType` aggregate crossed a native method boundary as an argument. The fix is the scalar-ID helper `MirLowering.copy_local_hir_type_metadata(source_local_id, destination_local_id)` in `src/compiler/50.mir/mir_lowering_types.spl`.

This acceptance manual is for compiler maintainers and SimpleOS owners. It proves:

1. the aligned-array copy pattern behaves correctly (append, update, missing source) when the aggregate never leaves its owner;
2. the production MIR owner keeps only scalar local IDs at its copy boundary and never restores the crashing aggregate-argument call;
3. the remaining guest/OS/hardware blockers (R1-R6) stay tracked and fail-closed rather than falsely marked PASS.

### Operator Workflow

Run this acceptance specification:

```sh
bin/release/<triple>/simple test test/03_system/os/simpleos_toolchain_host_cli_metadata_copy_acceptance_spec.spl
```

Run the companion unit contract verification spec:

```sh
bin/release/<triple>/simple test test/01_unit/compiler/scalar_metadata_copy_spec.spl
```

Run the native proof of the same pattern (requires an admitted pure-Simple Stage-2/P4 compiler):

```sh
sh scripts/check/check-native-scalar-metadata-copy.shs
```

### Compatibility and Limitations

This spec does not boot QEMU and does not build an OS image. Guest/OS/hardware qualification remains owned by `test/03_system/os/simpleos_toolchain_deployment_desktop_boot_spec.spl`, which stays fail-closed until real R1-R6 receipts exist. Seed-runner execution of this spec verifies the host/compiler contract only and is not closure authority for the umbrella bug.

## Examples

```simple
val table = CopyMetadataTable.create()
table.copy_by_scalar_id(7, 11)
table.copy_by_scalar_id(7, 9)
table.copy_by_scalar_id(404, 13)
```

**Requirements:** `simpleos_toolchain_deployment_desktop_boot_blockers_2026-08-14`
**Bug Record:** `doc/08_tracking/bug/simpleos_toolchain_deployment_desktop_boot_blockers_2026-08-14.md`
**Detail Record:** `doc/08_tracking/bug/stage3_post_file_copy_exit139_2026-08-14.md`
**Coverage:** `src/compiler/50.mir/mir_lowering_types.spl` (80%), `src/compiler/50.mir/mir_lowering_stmts.spl` (80%)

## Scenarios

### SimpleOS toolchain host CLI: scalar-ID HIR metadata copy

#### copies aggregate metadata between aligned arrays using only scalar ids

- Create a table whose aligned arrays hold aggregate metadata
- Append: copy id 7 into new id 11
- Update: copy id 7 over existing id 9
- Missing source: copy from unknown id 404 is a no-op
   - Expected: `table.ids.len()` equals `3`
   - Expected: `table.ids[2]` equals `11`
   - Expected: `table.values[1].name` equals `array`
   - Expected: `table.values[1].depth` equals `1`
   - Expected: `table.isolation_states[1]` equals `2`
   - Expected: `table.resource_states[1]` equals `4`
   - Expected: `table.values[2].name` equals `array`
   - Expected: `table.resource_states[2]` equals `4`
   - Expected: `table.ids.contains(13)` is `false`


<details>
<summary>Executable SSpec</summary>

Runnable source: 17 lines folded for reproduction.
Reproduction: this block contains the complete executable scenario source.

```simple
step("Create a table whose aligned arrays hold aggregate metadata")
val table = CopyMetadataTable.create()
step("Append: copy id 7 into new id 11")
table.copy_by_scalar_id(7, 11)
step("Update: copy id 7 over existing id 9")
table.copy_by_scalar_id(7, 9)
step("Missing source: copy from unknown id 404 is a no-op")
table.copy_by_scalar_id(404, 13)
expect(table.ids.len()).to_equal(3)
expect(table.ids[2]).to_equal(11)
expect(table.values[1].name).to_equal("array")
expect(table.values[1].depth).to_equal(1)
expect(table.isolation_states[1]).to_equal(2)
expect(table.resource_states[1]).to_equal(4)
expect(table.values[2].name).to_equal("array")
expect(table.resource_states[2]).to_equal(4)
expect(table.ids.contains(13)).to_be(false)
```

</details>

#### keeps the production MIR copy boundary scalar-only

- Read the MIR metadata owner and the statement lowering caller
   - Expected: `types` contains `me copy_local_hir_type_metadata(source_local_id: i64, destination_local_id: i64)`
   - Expected: `types` contains `if source_type == None or source_type == 0:`
   - Expected: `statements` contains `self.copy_local_hir_type_metadata(init_local.id, result_arr.id)`
- The crashing aggregate-argument call must not return
   - Expected: `statements.contains("self.remember_local_hir_type(result_arr.id, init_hir_type")` is `false`


<details>
<summary>Executable SSpec</summary>

Runnable source: 11 lines folded for reproduction.
Reproduction: this block contains the complete executable scenario source.

```simple
step("Read the MIR metadata owner and the statement lowering caller")
val types = read_repo_text("src/compiler/50.mir/mir_lowering_types.spl")
val statements = read_repo_text("src/compiler/50.mir/mir_lowering_stmts.spl")
expect(types).to_contain(
    "me copy_local_hir_type_metadata(source_local_id: i64, destination_local_id: i64)")
expect(types).to_contain("if source_type == None or source_type == 0:")
expect(statements).to_contain(
    "self.copy_local_hir_type_metadata(init_local.id, result_arr.id)")
step("The crashing aggregate-argument call must not return")
expect(statements.contains(
    "self.remember_local_hir_type(result_arr.id, init_hir_type")).to_be(false)
```

</details>

#### keeps guest and OS qualification tracked instead of passing it

- Read the umbrella record and the frozen guest scenario
   - Expected: `record` contains `B-HOST-CLI~~ RESOLVED`
   - Expected: `record` contains `| R2 | B-GUEST-LLD |`
   - Expected: `record` contains `| R4 | B-DESKTOP-LIVE |`
   - Expected: `record` contains `Close this umbrella only when R1-R6 have real receipts.`
- The guest scenario still demands a real in-guest Hello World receipt
   - Expected: `guest_spec` contains `guest_stdout=Hello World`
   - Expected: `guest_spec` contains `fail("blocked: missing `


<details>
<summary>Executable SSpec</summary>

Runnable source: 12 lines folded for reproduction.
Reproduction: this block contains the complete executable scenario source.

```simple
step("Read the umbrella record and the frozen guest scenario")
val record = read_repo_text(
    "doc/08_tracking/bug/simpleos_toolchain_deployment_desktop_boot_blockers_2026-08-14.md")
val guest_spec = read_repo_text(
    "test/03_system/os/simpleos_toolchain_deployment_desktop_boot_spec.spl")
expect(record).to_contain("B-HOST-CLI~~ RESOLVED")
expect(record).to_contain("| R2 | B-GUEST-LLD |")
expect(record).to_contain("| R4 | B-DESKTOP-LIVE |")
expect(record).to_contain("Close this umbrella only when R1-R6 have real receipts.")
step("The guest scenario still demands a real in-guest Hello World receipt")
expect(guest_spec).to_contain("guest_stdout=Hello World")
expect(guest_spec).to_contain("fail(\"blocked: missing ")
```

</details>

## Scenario Summary

| Metric | Count |
|--------|------:|
| Total scenarios | 3 |
| Active scenarios | 3 |
| Slow scenarios | 0 |
| Skipped scenarios | 0 |
| Pending scenarios | 0 |


## Related Documentation

- **Requirements:** `simpleos_toolchain_deployment_desktop_boot_blockers_2026-08-14`
- **Bug Umbrella:** `doc/08_tracking/bug/simpleos_toolchain_deployment_desktop_boot_blockers_2026-08-14.md`
- **Detail Root Cause:** `doc/08_tracking/bug/stage3_post_file_copy_exit139_2026-08-14.md`
- **Verify Unit Spec:** `test/01_unit/compiler/scalar_metadata_copy_spec.spl`
- **Guest Qualification Spec (Frozen):** `test/03_system/os/simpleos_toolchain_deployment_desktop_boot_spec.spl`
- **Native Repro Fixture:** `test/fixtures/native_scalar_metadata_copy/main.spl`
- **Native Repro Script:** `scripts/check/check-native-scalar-metadata-copy.shs`


</details>
