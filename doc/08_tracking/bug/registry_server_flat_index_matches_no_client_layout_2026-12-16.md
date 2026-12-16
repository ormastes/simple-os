# registry_server serves a flat `/index.sdn`; the registry client uses a sparse layout

- **Id:** registry_server_flat_index_matches_no_client_layout_2026-12-16
- **Severity:** P3
- **Status:** open (filed, not fixed)
- **Found while:** merging the duplicated `app.package.registry` trees
  (`native_module_name_collision_app_package_registry_auth_2026-12-16.md`)

## Symptom

`src/os/apps/registry/registry_server.spl` serves exactly one index route,
`GET /index.sdn` (handler at line 285, file `{data_dir}/index.sdn`).

The surviving client, `src/app/package.registry/config.spl`, requests:
- `{index_url}/index/<aa>/<bb>/<name>.sdn` per package (`index_entry_url`, sparse layout);
- `{index_url}/index/_listing.sdn` for search (`listing_url`).

Neither path exists on the server. The removed nested copy used a third
layout (`<aa>/<name>.sdn`, `packages.sdn`), which did not match either.
A client pointed at a `registry_server` instance therefore gets nothing for
`info`, `search`, or `yank`.

## Fix direction

Make the server serve the sparse layout and `_listing.sdn` (or add a client
mode for the flat index). Owner decision. Add a round-trip spec that runs the
client URL builders against the server router.
