# compositor_backend_single_trait_owner_spec: one case fails on main, the expected line is stale

Status: OPEN. Seen 2026-12-24 on the seed, on main ce8afd2e plus an unrelated deletion (1 of 2 cases failed).

`test/01_unit/os/compositor/compositor_backend_single_trait_owner_spec.spl`,
case "is declared only in common.ui.compositor_backend_core", expects the text
`export use common.ui.compositor_backend_core.{CompositorGlassCapable, CompositorBackend}`
in `compositor/display_backend.spl`. Line 8 of that file exports three names:
`{CompositorGlassCapable, CompositorPixelBuffer, CompositorBackend}`. The two
`contains("trait ...")` checks of the case hold; only the exact line is stale.

Wanted: the case checks that the export comes from `compositor_backend_core`
and names both traits, not the whole line.
