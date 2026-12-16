# nvfs_hosted_no_regression_spec

> NVFS Hosted Seam Specification

| Tests | Active | Skipped | Pending |
|-------|--------|---------|--------:|
| 5 | 5 | 0 | 0 |

<details>
<summary>Full Scenario Manual</summary>

# nvfs_hosted_no_regression_spec

NVFS Hosted Seam Specification

## At a Glance

| Field | Value |
|-------|-------|
| Category | Other |
| Status | Active |
| Source | `test/02_integration/storage/dbfs/nvfs_hosted_no_regression_spec.spl` |
| Updated | 2026-12-13 |
| Generator | `simple spipe-docgen` (Simple) |

NVFS Hosted Seam Specification

Runs the same hosted mount-table contract as FAT32 so NVFS can share the
filesystem regression seam used by FAT32 and DBFS.

## Scenarios

The canonical mount root is a directory. A trailing slash on a non-root path returns InvalidArg. Each file case checks the initial miss before creating and reopening the empty file.

### NVFS hosted seam — mount and stat

#### NVFS volume mounts without error

<details>
<summary>Executable SSpec</summary>

```simple
# @req REQ-SSPEC-INTEGRATION
step("NVFS volume mounts without error")
# evidence(protocol_json): asserted result fields below are the complete typed oracle
val mt = make_nvfs_mounted()
assert_mount_root_is_dir(mt, "/nvfs")
```

</details>

#### stat accepts the canonical NVFS root and rejects a trailing slash

<details>
<summary>Executable SSpec</summary>

```simple
# @req REQ-SSPEC-INTEGRATION
step("stat accepts the canonical NVFS root and rejects a trailing slash")
# evidence(protocol_json): asserted result fields below are the complete typed oracle
val mt = make_nvfs_mounted()
assert_mount_root_spelling(mt, "/nvfs")
```

</details>

### NVFS hosted seam — readdir and open

#### a fresh NVFS root has no directory entries

<details>
<summary>Executable SSpec</summary>

```simple
# @req REQ-SSPEC-INTEGRATION
step("a fresh NVFS root has no directory entries")
# evidence(protocol_json): asserted result fields below are the complete typed oracle
val mt = make_nvfs_mounted()
assert_empty_mount_root(mt, "/nvfs")
```

</details>

#### open on an NVFS path returns a valid handle

<details>
<summary>Executable SSpec</summary>

```simple
# @req REQ-SSPEC-INTEGRATION
step("open on an NVFS path returns a valid handle")
# evidence(protocol_json): asserted result fields below are the complete typed oracle
var mt = create_empty_readme(make_nvfs_mounted(), "/nvfs/README.TXT")
val handle = mt.open("/nvfs/README.TXT", OpenFlags.read_only()).unwrap()
expect(handle.id > 0).to_equal(true)
mt.close(handle).unwrap()
```

</details>

#### read on NVFS returns empty content rather than erroring

<details>
<summary>Executable SSpec</summary>

```simple
# @req REQ-SSPEC-INTEGRATION
step("read on NVFS returns empty content rather than erroring")
# evidence(protocol_json): asserted result fields below are the complete typed oracle
var mt = create_empty_readme(make_nvfs_mounted(), "/nvfs/README.TXT")
val handle = mt.open("/nvfs/README.TXT", OpenFlags.read_only()).unwrap()
expect(mt.read(handle, 13).unwrap()).to_equal("")
mt.close(handle).unwrap()
```

</details>

## Scenario Summary

| Metric | Count |
|--------|------:|
| Total scenarios | 5 |
| Active scenarios | 5 |
| Slow scenarios | 0 |
| Skipped scenarios | 0 |
| Pending scenarios | 0 |


</details>

<!-- sspec-maintain:traceability:start -->
## Traceability

Requirements covered by the scenarios in this manual:

- `REQ-SSPEC-INTEGRATION`
<!-- sspec-maintain:traceability:end -->

<!-- sspec-maintain:provenance:start -->
## Generation history

The historical generation receipt below predates the hosted fixture update.

- Canonical SPipe generation for source `c483fd1a7fdb65af28b6ed53f7b5b4beab0e9313f6b03fdb2bc1a35717f33993`; maintenance tool `1`, rules `ssdoc-rules/1`.

Source SHA-256: `c483fd1a7fdb65af28b6ed53f7b5b4beab0e9313f6b03fdb2bc1a35717f33993`.
<!-- sspec-maintain:provenance:end -->

<!-- sspec-maintain:scorecard:start -->
## SSpec documentization scorecard

Source SHA-256: `c483fd1a7fdb65af28b6ed53f7b5b4beab0e9313f6b03fdb2bc1a35717f33993`  
Analyzer: `1`; rules: `ssdoc-rules/1`  
Raw score: **87/100**; effective score: **49/100**; blockers: **1**.

SSpec documentization score: 49/100
source: test/02_integration/storage/dbfs/nvfs_hosted_no_regression_spec.spl
mirror: doc/06_spec/02_integration/storage/dbfs/nvfs_hosted_no_regression_spec.md (current)
findings: 3 blockers: 1
  narrative=100 structure=100 oracle=50
  traceability=100 evidence=100 coverage=100 maintainability=70
  cache=not-used suppressed=0
  lint-owned related rules=SPIPE001,SPIPE002,SPIPE003,SPIPE004,SPIPE005,SPIPE006,SPIPE007
  raw=87; blocker cap makes effective=49
doc/06_spec/02_integration/storage/dbfs/nvfs_hosted_no_regression_spec.md:1:1: advice SSDOC-MNT-005 [maintainability] (-10): generated manual lacks verification or troubleshooting guidance
  why: Operators need recovery and evidence interpretation guidance.
  improve: Author verification and recovery facts in SSpec and regenerate.
doc/06_spec/02_integration/storage/dbfs/nvfs_hosted_no_regression_spec.md:1:1: warning SSDOC-MNT-008 [maintainability] (-20): manual is missing: purpose, audience, scope, assumptions/preconditions, primary workflow, unsupported/limitations, recovery/troubleshooting
  why: A test dump is not a complete professional specification manual.
  improve: Author the missing facts in SSpec and regenerate through canonical SPipe docgen.
test/02_integration/storage/dbfs/nvfs_hosted_no_regression_spec.spl:1:1: blocker SSDOC-ORA-001 [oracle] (-50): no real executed assertion or compiler oracle
  why: A passing-looking document without an oracle is not conformance evidence.
  improve: Replace placeholders with an observable production assertion.
<!-- sspec-maintain:scorecard:end -->
