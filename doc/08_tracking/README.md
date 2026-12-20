# Tracking — `simple-os`

Use this repository's SDN files as the record of product work. Run the Simple tracking commands from this checkout.

- Bugs use the [base snapshot](bug/bug_db.sdn) and [per-bug SDN shards](bug/db/). Keep both paths when using the Simple tracking commands.
- Todos use [the todo database](todo/todo_db.sdn).
- Feature requests use [the feature database](feature/feature_db.sdn).

Use [GitHub Issues](https://github.com/ormastes/simple-os/issues) for external reports and link them from the local records.

## Provenance from `ormastes/simple`
- Donor paths on `release/1.0.0` (`e4b3a8fa0fbc2dae61c081ce1db44860a0d17571`): `src/os/` (2,656 files -> root) and `examples/09_embedded/simple_os/` (324 files -> `examples/simple_os/`).
- Compiler target support, runtime ABI contracts, and `ormastes/simple` P5-S5 QEMU gates remain tracked in `ormastes/simple` until cross-repo QEMU qualification is wired in Phase 2.
