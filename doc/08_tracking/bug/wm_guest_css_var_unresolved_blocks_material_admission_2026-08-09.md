# WM lane rung (d): the guest renders the theme sheet with `var()` UNRESOLVED — two admission terms fail, not one

- **ID:** wm_guest_css_var_unresolved_blocks_material_admission_2026-08-09
- **Status:** fix-implemented-verification-pending (was: OPEN)
- **Severity:** high (true blocker for SimpleOS x86_64 WM lane rung (d))
- **Found by:** host-side reproduction of the 2026-08-08 lane serial log, 2026-08-09
- **Lane:** `scripts/check/check-simpleos-wm-fullscreen-evidence.shs`
- **Supersedes the root cause of:**
  `doc/08_tracking/bug/wm_window_bg_layers_reject_cpu_composited_material_2026-08-08.md`

## Summary

The 2026-08-08 writeup concluded that `mat_layers == ""` was **the single**
failing term of the `engine2d-cpu-composited-material-v1` admission predicate,
caused by the `aetheric_dark` theme giving `.wm-window` a two-layer background.

That is **wrong**, and acting on it (either "composite the gradient layer into
the material" or "drop the gradient from the theme") would not have unblocked
the lane.

All three material values in the guest serial log are the exact signature of
**CSS custom properties (`var(--…)`) not being resolved** in the sheet the guest
renders. One upstream defect produces all three.

## Proof (host reproduction, exact match on all three numbers)

Guest serial log (`build/wm_lane_evidence/runB_2327_iso_timeout420s/serial.log`):

```
[web-style-producer] entry-rejected index=4 mode=engine2d-cpu-composited-material-v1 \
    bg=352321535 gf=0 gt=0 layers_len=73 backdrop_len=21 animation=none
```

Host probe through `simple_web_layout_debug_style_by_id`, feeding the two
`aetheric_dark` declarations with **no `:root` custom-property block in scope**:

```
backdrop-filter: blur(var(--blur-surface)) saturate(170%);
background: linear-gradient(180deg, rgba(255,255,255,0.08), rgba(255,255,255,0.025)), var(--app-surface);
```

```
novar layers_len=73 backdrop_len=21 bg=352321535
novar backdrop=[blur() saturate(170%)]
novar layers=[linear-gradient(180deg, rgba(255,255,255,0.08), rgba(255,255,255,0.025)),]
```

`bg=352321535`, `layers_len=73`, `backdrop_len=21` — **all three identical to
the guest**. Feeding the *same* declarations **with** the `:root` block present
gives `layers_len=93` and a resolved `rgba(31,31,33,0.80)` base layer, i.e. a
different signature from the one the guest reported. `layers_len=73` is
`linear-gradient(...)` **plus a bare trailing comma** — the empty second layer
left behind when `var(--app-surface)` expands to nothing.

## What this refutes

1. **`mat_layers` is not the only failing term.** `backdrop_len=21` is
   `blur() saturate(170%)`, not a healthy `blur(30px) saturate(170%)` (25
   chars). Directly measured:

   ```
   BD unresolved_admitted=false resolved_admitted=true
   ```

   `simple_web_backdrop_admission` requires the blur term to end in `px)`;
   `blur()` does not, so `backdrop.admitted` is **false**. The 2026-08-08 table
   scored this term "pass" from the length alone, without evaluating it.

2. **`bg=352321535` is not the theme's surface colour.** `0x14FFFFFF` is the
   gradient's *first stop* (`rgba(255,255,255,0.08)`), picked up by
   `parse_color_alpha` scanning the malformed shorthand. The intended
   `--app-surface` is `rgba(31,31,33,0.80)` = `0xCC1F1F21`. The window is
   currently attesting a surface colour it never had.

3. **Neither proposed fix would have worked.** Compositing-and-digesting the
   gradient layer (option A) or removing it from the theme (option B) both
   leave `backdrop.admitted == false`, because `--blur-surface` is dead for the
   same reason. Option B would additionally have changed the Aetheric visual
   design for no gate benefit.

## Where the real defect is

`extract_css` (`simple_web_html_layout_renderer_core.spl`) resolves `var()` in
two steps: `_css_collect_custom_props` (line 122) harvests `--name: value` from
`:root` blocks across every `<style>` block, then `_css_resolve_vars` (line 216)
substitutes. On the host, driving the **generated snapshot's own**
`composed_css` (`src/lib/common/ui/generated/aetheric_dark_theme_snapshot.spl`,
which does define `--app-surface` and `--blur-surface` in a `:root` block)
resolves correctly. In the guest it does not.

### Mechanism, confirmed

`_css_resolve_vars` splices an **undefined** custom property (no fallback) out
to the **empty string** at top level and still returns `Resolved`. In the
`replacement_text` match, the `CssVarResolution.Invalid` arm returns early only
`if nested`; at `nested == false` it falls through with
`replacement_text = ""`. CSS requires a declaration containing an unresolvable
`var()` to be *invalid at computed-value time* (dropped), never substituted
empty. Substituting empty is what manufactures `blur() saturate(170%)` and
`linear-gradient(...),` — syntactically parseable, semantically wrong values
that then fail the material gate looking like a content mismatch.

This was pinned down by a diagnostic that **failed open first**: a post-hoc
`css.index_of("var(") >= 0` check on the resolved sheet did not fire on a
sheet whose variables provably did not resolve — because the `var(` text is
gone, replaced by nothing. The receipt was moved to the substitution site and
now reports the offending property by name:

```
[web-style-producer] css-var-undefined name=--blur-surface props=0 depth=0
```

Verified both directions: fires on the known-bad sheet, silent (0 lines) on the
same declarations with the `:root` block in scope.

### Still open: why the property is undefined in the guest

The remaining unknown is why `props=0` / the lookup misses in the guest when
the generated snapshot's `composed_css` does define both properties. Candidate
mechanisms, in the order they should be probed:

- `_css_resolve_vars` degrades **silently**: the substitution scan is capped at
  `vg < 400` per pass and simply `break`s, emitting the unscanned tail raw; a
  `state.remaining <= 0` (`CSS_VAR_SUBSTITUTION_BUDGET = 1024`) returns
  `BudgetExceeded`, and the caller (line 739) then falls back to **`css_raw`**,
  i.e. the entire sheet unresolved. Both paths are indistinguishable from
  "no custom properties" downstream.
- `_css_collect_custom_props` capacity: `:root` block scan capped at 200,
  entries at 400, and `CssVarResolutionState.new` parses at most **200**
  properties.
- Guest-only divergence in the native/freestanding lowering of the
  byte-slicing/`find_from` code in those two functions (the theme sheet reaching
  the guest is not necessarily byte-identical to the snapshot literal —
  `apply_simpleos_css_theme_override` / `theme_render_snapshot_with_wm_colors`
  append a second `:root` projection).

## Next step

The two receipts (`css-var-undefined`, `css-var-pass-bailed`) were written and
verified in the working copy but are **NOT landed**: at push time the shared
working copy's `simple_web_html_layout_renderer_core.spl` also carried an
unrelated in-flight change from another session (it removed the `#text`
no-author-candidate rule and its CSS 2.1 6.2 rationale, which `main` has), so
committing that blob would have reverted someone else's fix. Re-apply the two
receipts on top of origin's version before landing them — the exact code and
placement are described above. Then re-run the lane with
`SIMPLEOS_WM_READINESS_TIMEOUT_MS=420000`; the serial log will state, in one
line, which property is undefined and how many the guest collected — separating
"no properties collected" from "budget/depth bail" from "collected but the
lookup missed", without another guess.

Then fix the substitution semantics (drop the declaration instead of splicing
empty). Note that fixing the semantics alone will not turn the lane green: it
converts a wrong-value pass into a correctly-dropped declaration, which the
material gate still (correctly) refuses. The guest must actually resolve
`--app-surface` and `--blur-surface` for rung (d).

### Host-probe caveat

`WEB_RENDER_BUDGET_MS` is 10000 and, per the note atop
`simple_web_html_layout_renderer_foundation.spl`, an interpreted `bin/simple
run` routinely blows it on a full theme sheet — the render then degrades and
every computed style reads back as 0. Observed directly: the same full-sheet
probe returned `layers_len=93` on one run and `layers_len=0` on the next. Small
two-declaration probes are stable; **do not draw conclusions from a full-sheet
host probe without `SIMPLE_WEB_RENDER_BUDGET_MS` raised.**

## Lane invocation note (unchanged, still required)

`READINESS_TIMEOUT_MS` defaults to 60000; the lane runs QEMU **TCG** (no `accel`
passed even though `/dev/kvm` is usable), ~30x slower, so the default truncates
the boot mid-frame and reports a misleading
`dynamic-scanout-or-desktop-readiness-missing`. Use
`SIMPLEOS_WM_READINESS_TIMEOUT_MS=420000`.

## 2026-08-09 update — substitution semantics FIXED; leading root-cause hypothesis named

### Landed (build-free, unit-verified)

`_css_resolve_vars` no longer splices an unresolvable `var()` out to the empty
string. This resolver is driven over a WHOLE `<style>` sheet, not one
declaration, so "drop the declaration" cannot be expressed by returning
`Invalid` (that would drop the entire stylesheet). The fail-closed equivalent at
this granularity is to leave the **`var(...)` source text verbatim** in place:
downstream value parsers cannot parse a literal `var(`, and
`src/os/compositor/simple_web_window_renderer.spl:242-248` already states the
intent — it keeps "unresolved variables as rejection witnesses". The declaration
now fails loudly instead of attesting a colour it never had.

Counted and diagnosable, not silent. Two receipts, both silent on a healthy
sheet:

```
[web-style-producer] css-var-unresolved count=N first=--app-surface idx=-1 props=P sw_raw=B1 sw_portable=B2 css_len=L
[web-style-producer] css-var-pass-bailed block=G props_len=P css_len=L
```

`css-var-unresolved` is emitted at the substitution site (a post-hoc
`index_of("var(")` on the caller side FAILS OPEN — verified). It separates the
three candidate mechanisms in one line:

| reading | meaning |
|---------|---------|
| `props=0` | `_css_collect_custom_props` collected nothing — no `:root` reached the guest |
| `props>0, idx=-1`, `sw_raw=true` | collected, but the name lookup missed (cascade/ordering/capacity) |
| `sw_raw=false, sw_portable=true` | x86_64 freestanding boolean mis-marshalling (see below) |
| `css-var-pass-bailed` present | the whole pass bailed and the sheet is used RAW (a different failure) |

### Leading hypothesis for the guest-only divergence: `text.starts_with` at depth

**`_css_resolve_vars` was the one remaining freestanding-unsafe predicate on
this path.** Its var-name validity test was

```
val valid_var_name = (prop_name.len() > 2 and prop_name.starts_with("--"))
```

`doc/08_tracking/bug/x64_freestanding_text_char_at_starts_with.md` **residual
item 3 (still OPEN)** records that on the x86_64 freestanding native build
`text.starts_with(literal)` called from a DEEP frame returns the wrong value
(and can corrupt control flow); the identical call in a shallow frame is always
correct. That exact defect already "collapsed `_html_scan_events` to zero events
in the guest while the host produced a full DOM"
(`simple_web_html_layout_renderer_foundation.spl:449-456`), which is why
`text_matches_at` / `text_starts_with_portable` exist — they compare plain
integers so no boolean crosses a runtime text-builtin boundary.

`_css_resolve_vars` sits deep inside the style pass **and recurses**. A
mis-marshalled `false` there makes `valid_var_name` false for EVERY custom
property, which takes the `Invalid` arm and (under the old semantics) spliced
every `var()` away — reproducing `layers_len=73`, `backdrop_len=21`,
`bg=0x14FFFFFF` exactly, with `props` still non-zero.

This also explains why collection is NOT the failing half: trace
`_css_collect_custom_props` with `starts_with` stuck at `false` and it still
works — `_css_root_prefix_is_preamble("")` returns via `remaining.len() == 0`
without ever calling `starts_with`, and `between.starts_with("[")` is guarded by
`if between.len() > 0`, which is false for a bare `:root`. So the property table
is populated (45 entries from `aetheric_dark`) while every lookup is rejected
before it happens.

The call site now uses `text_starts_with_portable`, which is the documented
freestanding-safe form and correct on both engines. **If this hypothesis is
right, that one-line change alone unblocks the vars in the guest.**

### What is NOT yet proven, and exactly how to settle it

Confirming this needs the guest — it cannot be measured on the host, where
`starts_with` is correct by construction. Resume with:

```bash
SIMPLEOS_WM_READINESS_TIMEOUT_MS=420000 \
  sh scripts/check/check-simpleos-wm-fullscreen-evidence.shs
```

Read the serial log:

- **No `css-var-unresolved` line at all, windows admitted** → hypothesis
  confirmed, rung (d) reached.
- `css-var-unresolved ... sw_raw=false sw_portable=true` → hypothesis confirmed
  as the mechanism, and any remaining rejection is downstream of the vars.
- `css-var-unresolved ... props=0` → hypothesis REFUTED; the `:root` blocks are
  not reaching `_css_collect_custom_props` in the guest. Probe
  `_extract_css_vw_with_rule_limit`'s `<style>` pre-pass next.
- `css-var-unresolved ... props>0 idx=-1 sw_raw=true` → hypothesis REFUTED;
  collection works and the name lookup misses. Probe the entry text built in
  `_css_collect_custom_props` (name/value trimming) against
  `CssVarResolutionState.new`'s line parse.
- `css-var-pass-bailed` → a wholesale bail; the sheet is raw and the budget
  caps are the lead.

Alternatives NOT ruled out by host measurement (they are guest-only by nature
and the receipt above is what distinguishes them): sheet truncation by a
guest-side size cap, cascade-order divergence, and a native lowering difference
in the byte-slicing of either function. What IS ruled out on the host: the
theme file is present and its `composed_css` defines both `--app-surface`
(`rgba(31,31,33,0.80)`) and `--blur-surface` (`30px)`) in base `:root` blocks,
and the guest window sheet is that same `composed_css`
(`simple_web_window_renderer.spl:114,131-132`), so "the theme isn't in the
image" and "custom-property registration is host-only" are both false.

Also ruled out for the recorded run: render-budget exhaustion. The
2026-08-08 serial log contains **no** `[web-style-producer] budget-break` line,
so the style pass ran to completion.

### Regression guard

`test/01_unit/lib/gc_async_mut/gpu/browser_engine/css_var_unresolved_fail_closed_spec.spl`
(8 examples). Sabotage-verified by restoring the empty splice: 8 total / 8
passed / 0 failed → 8 / 4 / 4 → 8 / 8 / 0.
`core_coverage_closure_spec.spl` had two assertions that pinned the old
splice-to-empty behaviour; both were updated to the fail-closed expectation with
the rationale inline (60 / 60 / 0).

## Do NOT

- Do **not** relax `mat_layers == ""` or the backdrop admission. Both are
  correctly rejecting a sheet whose variables did not resolve — that is the
  fail-closed behaviour working as designed, and
  `src/os/compositor/simple_web_window_renderer.spl:242-248` states the intent
  explicitly ("keeps arbitrary image stacks or **unresolved variables as
  rejection witnesses**").
- Do **not** change the `aetheric_dark` theme. The theme is fine; the sheet is
  being rendered with dead variables.

## Related

- `doc/08_tracking/bug/wm_window_bg_layers_reject_cpu_composited_material_2026-08-08.md`
  (root cause superseded by this record)
- `doc/08_tracking/bug/2026-08-05_wm_content_frame_web_provenance_unreachable_via_widget_panel.md`

## 2026-08-09 SETTLED BY THE GUEST — hypothesis REFUTED, candidate `props=0` is live

Lane re-run on the fix-carrying kernel
(`kernel_sha256=655ffbddc363fdda581f03a0477b3e0ddfa66bba0a1a6773117e843d20d53d58`,
`kernel_build_status=current-source-built`, `SIMPLEOS_WM_READINESS_TIMEOUT_MS=420000`).
Exactly **one** distinct `css-var-unresolved` line in the whole serial log,
verbatim:

```
[web-style-producer] css-var-unresolved count=49 first=--border-width-hairline idx=-1 props=0 sw_raw=1 sw_portable=1 css_len=4748
```

Reading against the decision table:

- **`props=0` → row 1 is live.** `_css_collect_custom_props` collected
  **nothing**. All 49 `var()` references are unresolved for one reason: the
  property table is empty.
- **`sw_raw=1 sw_portable=1` → the `starts_with` hypothesis is REFUTED.** The
  raw `starts_with` and `text_starts_with_portable` agree, and both are
  **true**, in the guest, at that depth. Residual item 3 of
  `x64_freestanding_text_char_at_starts_with.md` is not what is breaking this
  path. The `text_starts_with_portable` swap was correct hygiene but is not the
  fix; `valid_var_name` was never the failing term.
- **`css-var-pass-bailed`: 0 occurrences.** No wholesale bail — the sheet is not
  being used raw. Also `budget-break`: 0 occurrences, so the style pass ran to
  completion (unchanged from 2026-08-08).

### Truncation is ruled out too

`css_len=4748` is essentially the whole theme sheet:
`src/lib/common/ui/generated/aetheric_dark_theme_snapshot.spl` is 6,708 bytes
*including* all `.spl` scaffolding, and contains exactly one `:root` block plus
`--app-surface`, `--blur-surface` and `--border-width-hairline`. A 4,748-char
`composed_css` is the full sheet, not a truncated prefix. So the `:root` block
**does** reach the guest inside the sheet that `_css_resolve_vars` is handed,
and `_css_collect_custom_props` still returns zero entries from it.

**That narrows the defect to `_css_collect_custom_props` itself operating on an
intact sheet in the guest** — not delivery, not truncation, not budget, not
`starts_with`, not the substitution half. The bug doc's proposed next probe
(`_extract_css_vw_with_rule_limit`'s `<style>` pre-pass) is now the *only*
remaining lead on the collection side, alongside a native-lowering divergence in
that function's byte-slicing/`find_from` code.

### Downstream state (unchanged, and correctly fail-closed)

```
[web-style-producer] entry-rejected index=4 mode=engine2d-cpu-composited-material-v1 bg=352321535 gf=0 gt=0 layers_len=92 backdrop_len=40 animation=none
[wm-frame] content-provenance-rejected window_id=1 status=engine2d_rendered backend=software fallback=none material= theme=aetheric_dark
```

`layers_len` moved 73 → 92 and `backdrop_len` 21 → 40 because the landed
fail-closed semantics now preserve the `var(...)` source text verbatim instead
of splicing it to empty. That is the intended behaviour: the declaration now
fails loudly as a rejection witness rather than attesting `bg=0x14FFFFFF`, a
colour it never had. `bg=352321535` persists only because `parse_color_alpha`
still scans the gradient's first stop out of the shorthand.

Gate verdict: `status=fail reason=guest-render-fault`; all four PPM captures
`missing`. **Rung (d) is NOT reached — the lane remains at rung (c).**

### Environment regression found while running this (fixed, not a code defect)

The lane aborted three times before reaching the guest, for two reasons worth
recording:

1. `wm-simple-web-build-source-changed` ×3. The gate hashes every
   `src/os` + `src/lib` + `build/os/generated` + arch source before and after
   the kernel build and refuses if any changed. A concurrent session was writing
   `src/lib/{common,nogc_sync_mut}/spec/evidence/counterpart/*.spl` — files with
   nothing to do with this lane — inside the 151 s build window. The check is
   correct, but it makes the lane hostage to any unrelated `src/lib` edit; a
   scoped manifest would make it usable under parallel sessions.
2. `browser-demo-real-elf-not-staged` with `browser_demo_disk_status=mcopy-unavailable`.
   `~/.local/bin/mcopy` is a symlink into `/tmp/simple-mtools/`, which a disk
   cleanup had wiped, leaving a dangling symlink. Restored by re-extracting the
   `mtools` package to that path. **`/tmp` is not a durable location for a lane
   prerequisite** — this will recur on the next `/tmp` clear.

Retained evidence: `build/wm_lane_evidence/run_2026-08-09_0324_cssvar_receipt/`
(`serial.log`, `gate-stdout.log`, `native-build.out`).

## Triage 2026-09-13 (BUGFIX-7 lane)

Out of lane: needs a live SimpleOS x86_64 WM guest render + QEMU evidence to verify CSS var() resolution. No change made.

**Revalidated 2026-11-02: still plausible because the report title (Guest renders theme sheet with var() UNRESOLVED) has no merged fix or passing regression cited in its tracking doc; no merged fix commit with a passing regression is cited in this doc.**

## 2026-11-03 — host pin on the full current sheet; still guest-only

`test/01_unit/lib/gc_async_mut/gpu/browser_engine/css_var_aetheric_theme_sheet_host_spec.spl`
feeds the full current `aetheric_dark_theme_render_snapshot().composed_css` (the
sheet the guest window renderer uses) to the pure-Simple resolver on the host,
on a `.wm-window` node. It passes 2/2: `background_color` = `0xCC1F1F21`
(`--app-surface`, not the guest's `0x14FFFFFF`), and the backdrop has
`blur(30px)` with no `var(` left. So the sheet and the resolver logic are
correct on identical input. The defect is still the guest-only `props=0`
divergence inside `_css_collect_custom_props`
(`simple_web_html_layout_renderer_core_css_rules.spl:32`). Next step is still a
guest lane re-run with the receipts. Stays OPEN until the guest admits the
window material.

## Premise re-check 2026-11-05

- The `props=0` cause was measured on 2026-08-09 (guest-side
  `_css_collect_custom_props` harvesting zero custom properties).
- The substitution fix is landed, but the guest lane is still not green.
- `_css_collect_custom_props` has since been rewritten. It now lives in
  `src/lib/gc_async_mut/gpu/browser_engine/simple_web_html_layout_renderer_core_css_rules.spl`
  (`fn _css_collect_custom_props(css: text, root_attrs: text) -> text`, line 32)
  and takes `root_attrs`, so the 2026-08-09 measurement describes older code.
- Current behaviour is unverified, and the bug is guest-only (the host pin spec
  from 2026-11-03 passes on the same sheet).
- Next step: re-run `scripts/check/check-simpleos-wm-fullscreen-evidence.shs`
  with `SIMPLEOS_WM_READINESS_TIMEOUT_MS=420000` on a Linux host against current
  release, and read the `css-var-unresolved` / `css-var-pass-bailed` serial
  lines. If `props=0` persists, bisect `find_from` / `substring` in the guest.

## BF-10 Fix & Verification Status (2026-11-26)

- **Disposition:** `fix-implemented-verification-pending` (verify waiting — host unit specs pass; live diskless SimpleOS QEMU desktop boot verification pending).
- **Root Fix (`src/os/compositor/simple_web_window_renderer.spl`):**
  - Added `_canonical_theme_id`, `_embedded_theme_snapshot`, `_resolved_snapshot_from_package` (detecting missing `--app-surface` / `--ui-fg` tokens and empty `family_id` so icon-only CSS / empty SHA-256 digests / dark defaults never short-circuit embedded fallback), `_resolved_theme_package_css`, `_resolved_theme_source_fingerprint`, `_theme_solid_fallback_rgba`, `_theme_text_rgba`, and `_simple_web_theme_cache_fingerprint`.
  - Updated `_wm_root_data_attrs`, `simple_web_external_content_frame`, and `_simple_web_content_frame_cached_impl` (canonicalizing `""`, `"light"`, and `"dark"` while falling back to the embedded `ThemeRenderSnapshot` CSS/material/SHA-256 package on diskless SimpleOS guests).
- **Host Verification:**
  - `SIMPLE_LIB=.../src simple.exe test test/01_unit/os/compositor/simple_web_window_renderer_spec.spl --mode=interpreter` (`28 passed, 0 failed`)
  - `SIMPLE_LIB=.../src simple.exe test test/01_unit/os/wm_bf10/bf10_theme_css_provenance_spec.spl --mode=interpreter` (`5 passed, 0 failed`)
- **QEMU Verification Needed:**
  - Boot the built SimpleOS WM diskless desktop image under QEMU and verify window material admission and rendered DOM CSS variables resolve with zero missing-theme rejections.

## 2026-12-07 Verification Addendum (`goal-a3-a1-5`)

- **Disposition:** remains `fix-implemented-verification-pending` (`wait-verify`).
- **Remaining guest gate:** `scripts/check/check-simpleos-wm-fullscreen-evidence.shs` rung (d) requires `mcopy` (`mtools`, absent on host) and a Stage-3/LLVM x86_64 freestanding build of `gui_entry_desktop.spl` (blocked on `simpleos_native_linkers.spl` Stage-3 redeploy; seed Cranelift rejects `baremetal/x86/io.spl` inline asm). Standalone `css_var_transport_probe_entry.spl` linked without `--source src/os` hit `[PANIC] 0x8395090` before `spl_start` with 403 fabricated stubs.


## 2026-12-09 Verification Addendum (`W7-9`)

- **Disposition:** remains `fix-implemented-verification-pending` (`wait-verify`).
- **Host specs verified (`--mode=interpreter --no-session-daemon --sequential`):**
  - `test/01_unit/lib/gc_async_mut/gpu/browser_engine/css_var_aetheric_theme_sheet_host_spec.spl`: `2 passed, 0 failed` (`outcome=OK`)
  - `test/01_unit/lib/gc_async_mut/gpu/browser_engine/css_var_unresolved_fail_closed_spec.spl`: updated resolved-color assertions for GAP-3 projection (`background_color` = `3424591649` / `2147549699`, `background_layers_raw` = `""`), `8 passed, 0 failed` (`outcome=OK`)
  - `test/01_unit/os/wm_bf10/bf10_theme_css_provenance_spec.spl`: timed out at 55s (`rc=124`) in Rust seed interpreter.
- **Remaining guest gate:** `scripts/check/check-simpleos-wm-fullscreen-evidence.shs` rung (d) requires `mcopy` (`mtools`) and a Stage-3/LLVM x86_64 QEMU desktop run.
