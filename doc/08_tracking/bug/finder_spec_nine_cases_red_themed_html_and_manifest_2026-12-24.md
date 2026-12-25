# finder_spec: 9 of 56 cases are red on main (themed HTML and the "Finder" manifest)

Status: OPEN. Found 2026-12-24; red before and after the Explorer wiring, with
the same nine names (seed, main a47abaf6 + explorer lane f3a9fb25).

`test/01_unit/os/apps/file_explorer/finder_spec.spl`, 47/56:

- 7 cases of "Finder HTML renderer" call
  `simple_web_app_html_with_theme("simpleos_dark", "Finder", state_text)` and
  expect `finder-sidebar`, `finder-columns`, `finder-preview` and the
  `--glass-`, `--glass-accent`, `--glass-text-secondary` variables. The page
  comes back themed but without the Finder's body: the app name "Finder" is
  not routed to `finder_state_to_html`.
- 2 cases expect an entry named "Finder" in `default_manifests` whose binary
  points to `file_explorer`. The list has "File Explorer", no "Finder".

Not repaired with the wiring: either the names in the spec or the routing and
the manifest are wrong, and that is a decision about the app's name.
