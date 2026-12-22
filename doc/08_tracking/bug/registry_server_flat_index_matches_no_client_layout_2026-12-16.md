# registry_server serves only flat /index.sdn

Status: CLOSED (P3) — 2026-12-22: Fixed in `apps/registry/registry_server.spl` at `b2a24763721e22292adf9e3069a4199b6a3f52aa`.

Added `GET /index/_listing.sdn` and validated sparse `GET /index/<p1>/<p2>/<name>.sdn` matching `app.package.registry.config.index_path_for`, rejecting traversal and prefix mismatches with HTTP 400 while preserving `GET /index.sdn`.

## Verification
- Reproducer: `test/01_unit/os/apps/registry/registry_sparse_index_repro_spec.spl` (2/2 PASS)
- Prevention: `test/01_unit/os/apps/registry/registry_sparse_index_prevention_spec.spl` (2/2 PASS)
