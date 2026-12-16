# nvfs_encryption_v2_spec

> Verifies NVFS v2 hardened encryption: explicit 32-byte non-zero CSPRNG entropy admission, HKDF-SHA-512 domain-separated key hierarchy, partitioned writer nonces via AES-256-GCM `NonceCounterSealer`, snapshot-rollback counter defense, and resumable journaled migration (`Pending -> Copying -> Verified -> Cutover`).

| Tests | Active | Skipped | Pending |
|-------|--------|---------|--------:|
| 5 | 5 | 0 | 0 |

<details>
<summary>Full Scenario Manual</summary>

# nvfs_encryption_v2_spec

Verifies NVFS v2 pure-Simple encryption end to end against `src/os/services/nvfs/core/encryption_v2.spl`.

## At a Glance

| Field | Value |
|-------|-------|
| Category | OS / NVFS Security |
| Status | Active |
| Source | `test/01_unit/os/nvfs/nvfs_encryption_v2_spec.spl` |
| Target Module | `src/os/services/nvfs/core/encryption_v2.spl` |
| Generator | `simple spipe-docgen` (Simple) |

## Purpose and audience

Verifies that NVFS v2 removes all legacy AES-128-GCM, XOR-mixing KDF, deterministic keygen, and default passphrase paths, enforcing fail-closed 32-byte entropy admission, HKDF-SHA-512 key separation, atomic monotonic nonce allocation, snapshot-rollback counter guards, and crash-safe journaled migration.

## Operator workflow

Run `SIMPLE_LIB=$(pwd)/src SIMPLE_TIMEOUT_SECONDS=0 /home/yoon/dev/simple/bin/local/simple test test/01_unit/os/nvfs/nvfs_encryption_v2_spec.spl` and confirm `Results: 5 total, 5 passed, 0 failed`.

## Compatibility and limitations

Covers the M4 pure-Simple encryption state machine, key derivation, AEAD sealing/opening, rollback defense, and journaled migration transitions in host unit tests.

## Scenarios

### NVFS v2 Hardened Encryption (M4)

#### fails closed on empty, short, oversized, or all-zero entropy and accepts 32-byte non-zero CSPRNG entropy

- Reject empty (`[]`), 16-byte, all-zero 32-byte, and 33-byte inputs; accept 32-byte non-zero CSPRNG entropy into `NvfsEntropy32`.

<details>
<summary>Executable SSpec</summary>

```simple
# @req REQ-NVFS-ENC-V2-001
step("reject invalid entropy lengths and zero blocks, accept valid 32-byte entropy")
expect(_test_entropy_admission()).to_equal(true)
```

</details>

#### derives domain-separated wrapping, master, and per-(arena, generation) DEKs via HKDF-SHA-512

- Derive distinct 32-byte keys with `"nvfs-v2-wrap"`, `"nvfs-v2-master"`, and `"nvfs-v2-dek"` + `(arena_id, generation)`, and wrap/unwrap the master key under AES-256-GCM.

<details>
<summary>Executable SSpec</summary>

```simple
# @req REQ-NVFS-ENC-V2-002
step("verify HKDF-SHA-512 key separation and AES-256-GCM master key wrap/unwrap")
expect(_test_hkdf_hierarchy_and_wrap()).to_equal(true)
```

</details>

#### partitions writer IDs, enforces monotonic nonce allocation, and blocks exhausted writers

- Reject duplicate `writer_id` registrations, isolate nonces across distinct writers, advance counters monotonically, and fail closed upon reaching `max_messages_per_writer`.

<details>
<summary>Executable SSpec</summary>

```simple
# @req REQ-NVFS-ENC-V2-003
step("verify duplicate writer rejection, writer partitioning, and counter exhaustion")
expect(_test_partitioned_writers_and_exhaustion()).to_equal(true)
```

</details>

#### enforces snapshot-rollback protection, key rotation on restore, and fail-closed tamper rejection

- Refuse sealing when `counter <= persisted_min_counter` or `writer_epoch < persisted_epoch`, reject tampered ciphertext/tag/AAD or mismatched `key_id` with `OpenRecordResult.Err`, and require forced key-generation rotation after `nvfs_v2_store_mark_snapshot_restore`.

<details>
<summary>Executable SSpec</summary>

```simple
# @req REQ-NVFS-ENC-V2-003
step("verify persisted_min_counter guard, tamper/wrong-key_id fail-closed, and snapshot rotation")
expect(_test_snapshot_rollback_and_tamper_guards()).to_equal(true)
```

</details>

#### executes resumable journaled migration Pending -> Copying -> Verified -> Cutover

- Retain `old_keys_readable` and `source_generation` across `Pending` and `Copying`, resume idempotently after a simulated crash mid-copy, authenticate every migrated block before entering `Verified`, and atomically switch `active_generation` while retiring old keys on `Cutover`.

<details>
<summary>Executable SSpec</summary>

```simple
# @req REQ-NVFS-ENC-V2-004
step("verify crash-safe resume, old-key retention until cutover, verification, and atomic cutover")
expect(_test_resumable_journaled_migration()).to_equal(true)
expect(nvfs_v2_production_writes_admitted()).to_equal(true)
```

</details>

</details>
