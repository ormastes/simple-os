# Tracking — `simple-os`

Use this repository's SDN files as the record of product work. Run the Simple tracking commands from this checkout.

- Bugs use the [base snapshot](bug/bug_db.sdn) and [per-bug SDN shards](bug/db/). Keep both paths when using the Simple tracking commands.
- Todos use [the todo database](todo/todo_db.sdn).
- Feature requests use [the feature database](feature/feature_db.sdn).

Use [GitHub Issues](https://github.com/ormastes/simple-os/issues) for external reports and link them from the local records.

## Provenance from `ormastes/simple`
- Donor paths on `release/1.0.0` (`e4b3a8fa0fbc2dae61c081ce1db44860a0d17571`): `src/os/` (2,656 files -> root) and `examples/09_embedded/simple_os/` (324 files -> `examples/simple_os/`).
- Tracking DB export (`2026-12-22`, `ormastes/simple` `release/1.0.0` @ `a7bb701a511bfa6c9ddd6ee4420df80fff72f54e` via `simple tracking migrate-repo --mode=export`): exported **0** bugs, **2** TODOs (`1581,1582`), and **32** features (`FR-SOS-017..022,024,025`, `FR-SPM-0001..0003`, `FR-SIMPLEOS-ACPI-001`, `FR-SIMPLEOS-M5-001`, `FR-N3-001`, `FR-NVFS-N4a-001`, `FR-NVFS-N4b-001`, `FR-NVFS-N5b-001`, `FR-NVFS-N6a-001..003`, `FR-NVFS-N6b-001`, `FR-NVFS-N7a-001`, `FR-NVFS-N7b-001`, `FR-DRIVER-0009,0011`, `FR-NET-0001,0002,0008`, `FR-BENCH-CLOCK-002`, `FR-STORAGE-0001,0002`, `FR-RISCV-HAL-PROD-WIRING-2026-05-02`) alongside prior migrated records (79 bugs, 66 TODOs).
- Compiler target support, runtime ABI contracts, shared `core_lib.crypto` / `src/lib/` primitives, and `ormastes/simple` P5-S5 QEMU gates remain tracked in `ormastes/simple` until cross-repo QEMU qualification is wired in Phase 2.
