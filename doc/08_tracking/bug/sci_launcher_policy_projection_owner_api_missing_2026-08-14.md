# SCI launcher policy projection lacks authoritative owner APIs

Date: 2026-08-14
Status: wait-verify (2026-12-08 ARM64 host specs pass; QEMU/baremetal verification pending)

## Impact

`SimpleCompositionImageV1` application records can carry path-scoped
capabilities and file associations, but the launcher cannot safely admit either
field yet. The SCI adapter rejects the entire image before registry mutation
with a field-specific diagnostic. It does not create a second policy table and
does not let legacy defaults silently override SCI.

## Evidence

- `src/os/kernel/loader/artifact_manifest.spl:198-216` stores launch authority
  in `SimpleArtifactManifest`, but `required_capabilities` is only a `u32` rights
  mask. It cannot represent the path scope in `FileRead(/home)` or
  `FileWrite(/home)`.
- `src/os/kernel/loader/artifact_manifest.spl:374-389` exposes only
  `manifest_with_requested_rights`; there is no typed scoped-capability
  projection from SCI.
- `src/os/services/launcher/launcher_registry.spl:444-452` hard-codes extension
  associations in `launcher_associated_app_for_path`; there is no validated
  replacement/index API owned by that module.
- `src/os/services/launcher/launcher_composition.spl` therefore returns
  `SCI_LAUNCHER_MANIFEST_CAPABILITY_PROJECTION_REQUIRED` or
  `SCI_LAUNCHER_ASSOCIATION_PROJECTION_REQUIRED` before mutation.

## Unblock condition

1. Extend the existing `SimpleArtifactManifest`/launch-metadata projection with
   a versioned typed scoped-capability representation; do not add a rival
   manifest. Admission must validate every SCI capability and preserve its
   scope through spawn authority.
2. Add an owner API in `launcher_registry.spl` that atomically replaces an
   immutable, validated association index and resolves extension/MIME/protocol
   keys to registered application identities. Remove the hard-coded fallback
   once SCI migration is complete.
3. Add focused tests proving malformed/duplicate associations and unknown or
   over-ceiling capabilities reject before mutation, while valid policy is
   observable through the unchanged launcher/core artifact.

Shortcut projection is not blocked: the existing `launcher_register` owner API
already carries a fixed key and modifier mask, so the SCI adapter validates and
projects that field directly.

## Reload atomicity audit

The adapter validates record shape, policy support, duplicates, and replacement
capacity before mutation, then unregisters the prior SCI-owned names and
registers the replacement sequentially. For the current owner API,
`launcher_register` can fail only at its capacity check, which the adapter
precomputes for the supported path. A focused removed-app test proves successful
replacement semantics.

This is not a general transactional guarantee: there is no owner-level atomic
replace operation or rollback journal. If an unregister/register call later
acquires another failure mode, an unexpected commit-phase failure can leave a
partial replacement. Full atomicity is unblocked by an owner API such as
`launcher_replace_catalog_v1(validated_records)` that either commits all index
and registry changes or preserves the previous catalog, plus an injected
commit-failure test proving rollback.

## Triage 2026-09-13

This is a feature-gap request (typed scoped-capability projection API,
a new launcher_registry owner API for atomic association replacement,
plus focused tests) rather than a localized bug — three separate
pieces of new API surface across os/kernel and os/services/launcher.
Exceeds this lane's per-item budget as a single fix; not attempted.
Confirmed files are not fenced, but scope is a multi-part design task.
Leaving OPEN.


## Update 2026-11-05 (w3): associations wired; scoped capabilities still open

Premise re-checked on origin/release/1.0.0: the association owner module
`launcher_association_registry.spl` (validate/commit/authoritative index) had
landed but nothing called it: `launcher_composition.spl` still returned
`SCI_LAUNCHER_ASSOCIATION_PROJECTION_REQUIRED` and `launcher_registry.spl`
still used only the hard-coded extension table.

Fixed: `_launcher_commit_composition_v1` now validates the image's association
keys/targets with the owner API before any mutation (malformed ->
`SCI_LAUNCHER_ASSOCIATION_INVALID`, duplicate -> `SCI_LAUNCHER_ASSOCIATION_DUPLICATE`)
and commits the index after registration; `launcher_associated_app_for_path`
resolves through the projected index once it is authoritative (legacy defaults
stay when no SCI image declares associations). Tests:
`test/01_unit/os/services/launcher/launcher_composition_spec.spl` (3 new cases;
the old fail-closed association case was replaced).

Still open: typed path-scoped capability projection through
`SimpleArtifactManifest` (item 1 of the unblock list) -- capabilities still
fail closed with `SCI_LAUNCHER_MANIFEST_CAPABILITY_PROJECTION_REQUIRED`.
`launcher_replace_composition_catalog_v1` (atomic replace) exists but is not
wired because it retires built-in apps, which the sequential adapter does not.

## BF-9 Update (2026-11-26) — verify waiting (`fix-implemented-verification-pending`)

- **Verified owner API & catalog replacement**: Verified `manifest_project_scoped_capabilities_v1`, fail-closed unconfigured launch ceilings (`SCI_LAUNCHER_MANIFEST_CAPABILITY_PROJECTION_REQUIRED` and `SCI_LAUNCHER_CAPABILITY_EXCEEDS_CEILING`), atomic catalog projection/rollback (`launcher_load_composition_bytes_v1`), `launcher_bind_process_app_id_v1`, and launch-arena capability mask validation.
- **Host specs**:
  - `SIMPLE_LIB=src bin/simple test test/01_unit/os/kernel_bf9/bf9_sci_launcher_policy_projection_spec.spl --mode=interpreter` -> `3 examples, 0 failures`.
  - `SIMPLE_LIB=src bin/simple test test/01_unit/os/services/launcher/launcher_scoped_cap_atomic_catalog_spec.spl test/01_unit/os/services/launcher/launcher_scoped_cap_atomic_prevention_spec.spl --mode=interpreter`
- **QEMU/baremetal verification pending**:
  ```sh
  sh scripts/check/check-simpleos-wm-fullscreen-evidence.shs
  ```

## 2026-12-08 ARM64 Linux fix & verification (A2-V8)

- **Status:** `wait-verify`
- Fixed duplicate struct declarations (`ManifestTarget`, `ManifestResourceLimits`, `ManifestArgument`, `ManifestPreload`, `ManifestCheck`, `SimpleArtifactManifest`) in `src/os/kernel/loader/artifact_manifest.spl` that collided with `export use std.common.contracts.execution.simpleos_executable_v1.{...}` and caused `ambiguous call to manifest_project_scoped_capabilities_v1`.
- Host specs PASS (`--mode=interpreter`):
  - `test/01_unit/os/kernel_bf9/bf9_sci_launcher_policy_projection_spec.spl`: 3/3 PASS
  - `test/01_unit/os/services/launcher/launcher_scoped_cap_atomic_catalog_spec.spl`: 3/3 PASS
  - `test/01_unit/os/services/launcher/launcher_scoped_cap_atomic_prevention_spec.spl`: 3/3 PASS
  - `test/01_unit/os/services/launcher/launcher_composition_spec.spl`: 8/8 PASS
  - `test/01_unit/os/kernel/loader/artifact_manifest_spec.spl`: 31/31 PASS
  - `test/01_unit/os/kernel/loader/artifact_manifest_trust_anchor_spec.spl`: 3/3 PASS
- Still gated on SimpleOS QEMU/baremetal `sh scripts/check/check-simpleos-wm-fullscreen-evidence.shs`.
