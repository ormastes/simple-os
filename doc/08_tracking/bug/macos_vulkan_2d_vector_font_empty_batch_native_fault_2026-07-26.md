# macOS Vulkan 2D vector-font empty-batch native fault

Status: wait-verify (2026-12-08 ARM64: host_compositor_empty_batch_guard_spec 5/5 PASS, font_empty_batch_fail_closed_spec 5/5 PASS; macOS Vulkan/Metal hardware verification pending)

## 2026-09-22 delegated continuation: truncated producer receipt

Reconstructed the isolated Vulkan worktree from preserved commit
`7386266f49f`; the Bungee asset is present at its expected 118996-byte size.
The selected-outline producer already uses caller-owned coverage, so the
historical aggregate-return workaround must not be reapplied.

Source inspection found a separate real refusal-contract defect in
`sfnt_render_glyph_into`: its combined `meta.len() >= 10` cookie reset left
an existing completion cookie in slot 8 untouched for a nine-element metadata
array. The function then rejected the undersized metadata. A caller observing
the completion slot could therefore mistake a refused render for a successful
one. Clear each present render receipt independently before validating the
array, matching the existing measurement boundary.

The native SFNT probe now tests metadata lengths 8, 9, 10 and 19 with stale
receipts and sentinel destination bytes. Every refusal must clear available
render/alpha receipts and preserve all destination bytes. Its specific failure
is exit 28, `fail-undersized-stale-render`. Reverting only the two independent
reset guards to the previous combined guard is the negative control: the
nine-element case must fail. This is additional producer regression coverage,
not evidence of Vulkan execution or resolution of the original empty batch.

The production change adds one constant-time length comparison, allocates no
new memory, and leaves parsing, rasterization and cache paths unchanged.
`git diff --check` passed. Native positive/negative execution and latency/RSS
measurements remain pending the P0 owner's admitted compiler and serialized
host build slot. Do not run the installed bootstrap seed as test evidence.
Use the enforced process-tree threshold of 5,859,375 KiB for both build and
probe execution. No producer native cycle has been consumed by this source
inspection and fixture update.

## 2026-09-22 main and PR audit: native validation still blocked

Audited `origin/main` at `e0dd873da1b` in an isolated worktree. Merged
[PR #655](https://github.com/ormastes/simple/pull/655) (`c3f701adc18`) already
rejects empty and zero-area batches before backend dispatch. Its regression
is `test/01_unit/lib/gpu/engine2d/font_empty_batch_fail_closed_spec.spl`.
This fixes one acceptance seam; the PR explicitly leaves native verification
pending. Do not implement that guard again or interpret it as producer proof.

The selected-outline branch of `FontRenderer.get_glyph` now calls
`sfnt_measure_glyph_into` and `sfnt_render_glyph_into` with caller-owned
metadata and coverage arrays, then constructs `CachedGlyph` locally. Thus the
historical pixel-bearing aggregate-return chain below is not the current
selected-outline implementation. Its old failure receipts remain historical
evidence, not a reproduction against current main.

A single invocation of the installed canonical-path executable
`bin/release/aarch64-apple-darwin/simple` against the existing
`test/02_integration/rendering/sfnt_glyf_bungee_native_probe.spl` stopped before
probe execution: `sfnt.spl` reported `expected LParen, found LBracket`.
The executable also identified itself as a Rust-built bootstrap seed despite
its release path. No further seed execution, bootstrap, or native build was
performed. The failed invocation consumed 0.10 seconds wall time and
20,709,376 bytes maximum RSS; these measure parser failure, not renderer
performance. macOS rejected the attempted `ulimit -v` memory cap, so this
invocation was not protected by that limit.

No new producer defect has been isolated. Resume with an admitted self-hosted
executable that supports current source syntax, then run the focused existing
SFNT/Bungee native probe before the Engine2D and Vulkan acceptance gates. The
SoSIX/host provider interface was not changed or exercised: parsing failed
before font production or backend dispatch. Keep this bug open until the
native producer, cache, and device-readback requirements pass.

### Prepared caller-coverage regression (not executed)

The existing SFNT native probe compared codepoint and glyph-index buffers but
trusted the producer's positive-alpha receipt. Identically empty caller
buffers could therefore pass that comparison. The probe now independently
counts actual nonzero caller bytes and requires equality with `meta[9]`.
A three-byte destination additionally checks refusal clears completion/alpha
receipts and leaves every sentinel byte intact. Both checks exercise the
existing host-independent SFNT boundary; they introduce no SoSIX calls.

Native verification remains pending an admitted compiler. For a meaningful
negative control, suppress only the coverage-buffer assignment in an isolated
source copy while keeping producer alpha accounting: the new oracle must
exit 25 (`fail-caller-coverage`); restoring the assignment must pass. Neither
outcome is claimed here. Profile the same native fixture under an externally
monitored 6 GiB RSS limit, recording wall time and peak RSS.

The matching historical TODO audit
`doc/08_tracking/todo/blocked_p1_audit_2026-07-28.md` item 11 identifies the
producer transport failure as reproducible on Linux too. Mac-only ownership
of the DB row describes the final Vulkan attestation gate, not evidence that
the generic SFNT producer defect is exclusive to macOS. No exact fixture entry
was found in the test database during this audit; no passing DB receipt was
added.

## Scope

The manifest-attested macOS Vulkan 2D binary built successfully at pushed
revision `24345dfc8c83` (207/207 modules, zero compile failures). The live
wrapper re-admitted the trusted manifest after the report-order fix, launched
the exact binary, and then failed closed because the process exited before
publishing its ready or runtime receipt.

## Reproduced evidence

- Live result: `launched-process-missing`.
- Exact process stderr: `runtime error: field access on nil receiver`.
- A direct run of the same trusted binary also printed the nil-receiver error
  before producing a receipt. The retained diagnostic does not bind a signal
  exit code.
- A minimal native Vulkan diagnostic reached backend creation, font loading,
  selected Bungee identity, two `draw_text` calls, and renderer installation;
  those calls recorded zero rasterizations.
- `Engine2D.font_execution_attempts()` and
  `Engine2D.font_execution_target()` are declared with `fn` while reading
  `self`; changing them to receiver methods (`me`) removes that nil-receiver
  trap.
- One native diagnostic recorded `engine.font_owner.active.len() == 1` and
  then trapped while accessing the element receiver. In a separate run,
  `engine.fonts()` returned a renderer with the selected TTF identity.
- Routing the selected Vulkan backend as the concrete default font execution
  target entered canonical vector staging, but emitted:

  ```text
  [font-batch] degenerate source=text content=6 quads=0 atlas_pixels=1048576 \
  identity=sha256=c4f5361ce120af3e6b9156d0bf379fa19cda2ea0cd18ac01fd99596c6bf66e3f;axes=static \
  generation=1
  ```

  The retained output did not reach the post-cold-draw marker.

### 2026-07-27 bounded no-bootstrap diagnostics

Three focused current-source native-build cycles were run without bootstrapping:

- Cycle 1 compiled 185 modules with zero compile failures in approximately
  9.9 seconds, but the diagnostic process produced empty standard output.
- Cycle 2 compiled 184 modules in 10.2 seconds. Its entry and receipt sentinels
  succeeded and it selected the exact Bungee face at a computed 100 px size.
  However, the layout, raster, local, inbound, staged, stage-return, and alpha
  scalar checkpoints all serialized as empty values.
- In the same cycle, `post_engine_fonts` and `post_install_retrieve` serialized
  as the nil sentinel `2305843009213693951` (`0x1fffffffffffffff`).
- The third and final bounded cycle started from
  `bb9a9b60edcc572e86555e8c929bfabc20b74a62`. Its scalar-only diagnostic
  explicitly initialized every checkpoint and exposed individual `i64`
  getters directly from the live `Engine2D` font owner. The no-bootstrap
  native build compiled 184 modules with zero failures and linked a 654 KB
  binary with SHA-256
  `8460a54790068788b5c4997b59ad0d04ed73e863f5d281a48f7d34a7f3f1164a`.
  The run exited 132 with `runtime error: field access on nil receiver` before
  producing any checkpoint output.
- All third-cycle diagnostic source and probe edits were reverted after that
  failure. The three-cycle cap is exhausted: no retry, bootstrap, renderer
  change, or Vulkan live gate is permitted in this session.

These facts are summarized here because the diagnostic directory
`/private/tmp/simple-font-zero-quads-evidence-448d2a5` is ephemeral. It is not
a retained, manifest-bound evidence artifact and must not be cited as live
acceptance provenance.

The third-cycle binary is an ephemeral diagnostic product. Its hash identifies
the exact failed executable, but it has no trusted manifest binding and is not
Vulkan live evidence.

## Interpretation

The diagnostic selected backend name `vulkan`, but it does not independently
prove MoltenVK/provider health, backend font dispatch, or device readback. The
receipt occurs after `fonts.stage_text_configured()` and before batch
consumption, so it proves that an empty staged quad list is observed
pre-dispatch despite a non-empty atlas-pixel array. The precise producer fault remains to
be isolated. The path is not fail-closed, preventing valid cold/warm cache,
Vulkan font execution, device-readback, 300-DPI capture, and event evidence.

The isolated changes used to diagnose the receiver and target routing are not
accepted implementation evidence because the final native probe still faults
and does not reach the post-cold-draw marker. They must not be merged as a
completed fix.

The 2026-07-27 diagnostics also do not prove where the zero-quad state is
introduced. The leading seam remains the transfer from locally produced quads
through `FontRenderBatch.quads` into `_stage_batch`, but a layout or raster
producer failure is still a viable alternative. Empty scalar serialization and
nil-sentinel renderer retrieval make the diagnostic transport itself
untrustworthy. No renderer fix, live PASS, or bootstrap resulted from these
cycles.

The third cycle confirms that adding more scalar fields/getters on the current
owner path is not a trustworthy next diagnostic step: the process still
reaches a native nil-receiver fault before an observable checkpoint. It does
not localize layout, rasterization, quad construction, or staging. In a fresh
session, first localize and fix the aggregate/owner nil-receiver channel using
the existing tracked aggregate-return bug evidence. Only then retry the
focused font producer checkpoint.

### 2026-07-27 direct-slot receiver-lowering checkpoint

A fresh session used three bounded, no-bootstrap native cycles against the
current direct-slot font-owner experiment. Every build compiled 184 modules
with zero compile failures. None is Vulkan live evidence, and none of the
associated source changes is accepted or committed.

- Cycle 1 linked and ran binary SHA-256
  `3a4ac24823af1df930add1614d94db3affb66cea32409e6ab6d4f8da593d87bd`.
  It exited 2 with `engine2d_font_state_native_status=fail-live-face`.
  Disassembly and scalar inspection showed that the owner slot and its
  renderer mutation were present, but `font_owner_count()` projected the raw
  list length `1` across the method boundary while the caller compared it with
  tagged literal `8`. The false comparison short-circuited the TTF check.
- Cycle 2 replaced the count receipt with an internal boolean owner predicate.
  Binary SHA-256
  `da4b24f203e7c626ea1b80db6b60d11914b241cde041520c568da22f4642869e`
  exited 3. `font_owner_ready()` passed and `load_font()` returned true, but
  `font_has_selected_ttf()` returned false. Static inspection showed the
  renderer payload decoded into `x12`; the generated call branched through
  `FontRenderer.has_sffi_ttf` without moving `x12` into receiver register
  `x0`, so `x0` still held the enclosing `Engine2D`.
- Cycle 3 bound the array element to an explicitly typed local before every
  critical `FontRenderer` method call. Binary SHA-256
  `6c0a0c8463428f9ba01ae1f0068db9c87ac8705f078e11b2e5010ae4bf686c29`
  still exited 3 at the same named TTF predicate. Final static addresses show
  the renderer payload in `x12` at `0x1003cc890`/`0x1003cc898` and the
  indirect call at `0x1003cc8a4`, still without an `x0 <- x12` receiver
  reload. The control comparison is `load_font`: it correctly establishes
  `x0` at `0x1003d56f8`/`0x1003d5700` before its call at `0x1003d5710`.

The three-cycle cap is exhausted. This evidence moves the essential next fix
to compiler/backend receiver lowering, with an exact native regression that
must prove array-element-to-typed-local method receivers populate `x0`.
Product-source receiver workarounds and another font probe are not accepted
substitutes. After that compiler source fix passes focused proof, rebuilding
or bootstrapping may be essential to deploy it into the canonical
self-hosted toolchain; no bootstrap was run or authorized by these cycles.
Only then may the Bungee 24 pt / 300 DPI producer check resume.

## Required acceptance gate

1. In a fresh session, localize and fix the aggregate/owner nil-receiver
   channel using the tracked native aggregate-return evidence; do not add
   another scalar checkpoint on the same untrusted owner path.
2. Establish at least one typed scalar checkpoint through the repaired channel
   that cannot serialize a present value as empty or confuse it with the nil
   sentinel. Use it to distinguish layout/raster production from the
   `local quads -> FontRenderBatch.quads -> _stage_batch` transfer seam.
3. A focused native producer probe must use an exact non-empty Bungee string
   at 24 pt / 300 DPI and prove computed font size 100 px, `valid=true`,
   positive quad count, consistent atlas dimensions/pixel count, in-bounds
   nontransparent quad coverage, and matching renderer identity/generation.
4. An empty or inconsistent `FontRenderBatch` must return a named failure
   propagated to the caller, without dereferencing a nil aggregate, with
   evidence that no backend batch method was entered.
5. `Engine2D.draw_text` must retain the selected renderer and record ordered
   Vulkan execution attempts plus target, prove Vulkan success with no CPU
   fallback, and avoid a native receiver fault while retrieving the selected
   renderer.
6. Cold draw must increment rasterizations; warm draw must keep
   rasterizations stable and increment warm hits.
7. Vulkan device readback after text must prove source `device_readback`, a
   positive backend handle, exact framebuffer pixel count, and a text-only
   region-of-interest pre/post delta.
8. Only after those focused native checks pass may the immutable trusted
   harness be rebuilt and the full live capture/event gate retried.

Bootstrap is permitted only if it is essential after the focused producer
passes and a new immutable trusted binary is required.

## 2026-07-27 compiler receiver channel repaired

The exact compiler defect is now fixed and behaviorally proven. MIR already
carried the receiver first, but the direct and indirect Cranelift call
translation loops used bare `arg_vals.push(...)` expressions and discarded
the returned argument vector. Rebinding the returned vector at both sites
preserves the computed receiver for the native call ABI.

The regression uses a distinct target receiver behind `Owner.active[0]`,
binds it to a typed local inside an owner method, and calls a zero-argument
marker method. The target returns `73`; a stale enclosing owner has the same
leading field layout but returns poison marker `11`. The old deployed
compiler faults with exit 132. The patched pure-Simple Stage 3 compiler
(SHA-256
`d030566ddab91c85606d9e209524d402cd30df5b4c1a92971732690cbadfa5d1`)
returns the exact PASS receipt
`native_consecutive_zero_arg_receiver_status=pass`.

This closes acceptance item 1's receiver channel prerequisite but does not
prove the font producer or any Vulkan gate. Stage 4 deployment is separately
blocked by the stale `examples.browser.entity.dom.css_types` import in
`custom_properties.spl`; the shared deployed compiler was left untouched.
Resume at acceptance item 2 using the proven Stage 3 compiler, then continue
through the remaining items in order.

The first post-fix producer run advances beyond the former fault. With the
canonical specialized runtime providers it compiles 184 modules with zero
failures, links, loads the Bungee face, proves the live TTF predicate and exact
identity, then exits 4 with
`engine2d_font_state_native_status=fail-cold-cache`. No receiver fault occurs.
The first draw therefore fails to expose a rasterization increment; whether
the cause is draw/staging production or cache-state write-back remains
unproven. This probe used 24 px and is not the required 100 px receipt.

The session's three producer cycles are exhausted (two link-configuration
failures followed by the runtime result). The next fresh session must inspect
the cold-draw seam without repeating this command, add trustworthy scalar
batch/cache evidence, and only then require exact Bungee 100 px positive
quads/atlas alpha. Vulkan device execution and readback remain unproven.

The Stage 4 full-CLI import blocker is repaired in source by routing custom
properties to the compatible browser-style CSS types in `style.animation`.
The incompatible common render-scene CSS types are not used. A new source
contract pins the required `Initial` variant and `important` declaration
field. Bootstrap/deploy has not been rerun after this repair.

## 2026-07-27 atomic receipt checkpoint after three producer cycles

The earlier receiver-vector fix is necessary but not sufficient for this new
source shape. Two fresh producer binaries fault identically before the cold
draw. Apple crash reports place the top frames at
`FontRenderer.receipt_cache_rasterizations_zero`,
`Engine2D.font_receipt_reset_cache_stats`, and `spl_main`.

Cycle-3 disassembly is decisive: the typed renderer is held in `x24`; native
code moves `x24` to `x0` before `reset_cache_stats`, then calls
`receipt_cache_rasterizations_zero` without a new `mov x0, x24`. Because the
unit-returning call may leave nil in `x0`, the receipt faults. This is not the
older lost-argument-vector bug and remains an open compiler regression.

The bounded source checkpoint now:

- resets and verifies cache counters inside one mutating
  `FontRenderer.reset_cache_stats_receipt()` call;
- constructs the 24-point/300-DPI `FontRenderConfig` directly in Engine2D;
- stores only a boolean `size == 100` receipt across the class boundary;
- admits a caller-owned plan using independent nonempty gates, without exact
  cross-boundary numeric equality; and
- binds every renderer receipt to an explicitly typed local before calling it.

No fourth native producer run or bootstrap is permitted in this session.
Therefore exact Bungee 100-pixel quads, ROI alpha, cold/warm cache behavior,
Vulkan execution, and device readback all remain unproven.

## 2026-07-27 bounded producer cycles 4–6

Three fresh no-bootstrap producer builds each compiled 184 modules with zero
failures using the admitted pure-Simple Stage3 compiler and the canonical
Winit/WM/C runtime providers.

Cycle 4 proved the atomic reset receipt reaches configured staging. It then
faulted in `Engine2D.font_receipt_size_100px`; the crash report records
`x0=0` at the immutable zero-argument method. Converting the diagnostic
receipts to the proven mutable-receiver ABI removes that fault.

Cycle 5 exits normally at the exact receipt
`engine2d_font_state_native_status=fail-positive-quads`. Typed renderer
staging/write-back is now explicit. Cycle 6 repeats that exact result after
rebinding every returned array used by fallback layout, atlas metadata,
quad/dirty construction, and `GlyphCache.insert`. The Cycle-6 binary SHA-256
is `746a2a08148b9b12ca41aa62ca932341418ac00c92cdebd40ff31fea89ccd283`.

The strongest current evidence is therefore:

- exact Bungee load and identity: PASS;
- function-local 24 pt at 300 DPI equals the 100-pixel receipt: PASS;
- cold reset, draw admission, plan admission, and staged-valid state: PASS;
- staged quads: FAIL (zero);
- atlas ROI alpha, cold rasterization count, warm cache hit, Vulkan execution,
  and device readback: not reached.

The three-cycle cap is exhausted. Preserve Cycle 6 and inspect the glyph
aggregate/raster material in a fresh session; do not convert the allocated but
empty 1024² atlas into positive evidence.

The next bounded diagnostic should use three boolean-only phase receipts:
local `quads` nonempty immediately before constructing `FontRenderBatch`,
inbound `batch.quads` nonempty on entry to `_stage_batch`, and stored
`self.staged_quads` nonempty after assignment. This distinguishes local append,
array-bearing aggregate transport, and staged-field assignment without relying
on untrusted numeric or aggregate returns. The allocated atlas length alone
does **not** prove glyph insertion or alpha coverage.

## 2026-07-27 bounded producer cycles 7–9

Cycle 7 establishes `local quads = false`; therefore the array-bearing
`FontRenderBatch` boundary is not the active first failure. Cycle 8 refines
this to `layout = true` and `positive glyph dimensions = false`. Atlas index,
quad append, inbound batch, stored quads, ROI alpha, and cache evidence are not
reached.

All three cycles compiled 184 modules with zero failures. The canonical font
modules now rebind value-returning pushes for rasterizer pixels, WFFI argument
arrays, SFFI layout/pixel arrays, cache entries, fallback/quads/atlas metadata,
shaped identities, and advance-layout arrays. Cycle 9 nevertheless repeats
the exact `engine2d_font_state_native_status=fail-text-glyph` receipt. Cycles
8 and 9 also have an identical binary SHA-256,
`7db8cc35eeab4fd6e406711c043cfa64f16a437ae3ecf858e0d1926990c284dc`,
showing those source corrections did not alter this compiled closure.

The next fresh-session diagnostic belongs inside `FontRenderer.get_glyph`.
Use boolean-only fields reset for each configured stage and set at these
causal boundaries: selected rasterizer maps the codepoint; `rasterize` returns
non-nil; raw glyph width/height are positive; raw pixel length matches their
product; same-module reconstructed `CachedGlyph` is positive; caller receives
positive dimensions. This will distinguish SFFI call/bitmap transport,
cross-module adapter construction, and `CachedGlyph` return transport without
printing or returning the suspect aggregate.

## 2026-07-27 bounded producer cycles 10–12

Cycle 10 localizes the first invalid material to the selected-outline bitmap
boundary. Exact receipts pass for face mapping, non-nil bitmap, and positive
bitmap dimensions, then fail at
`engine2d_font_state_native_status=fail-glyph-bitmap-pixels`. The adapter,
cache, and second `get_glyph` call are downstream and are not the current first
failure.

A read-only path audit establishes that no `libspl_fonts.so` candidate is
active on this macOS lane. The path is
`load_selected -> _rasterize_selected_outline ->
sfnt_rasterize_codepoint_parts -> GlyphBitmap?`. Cycle 11 rebinding of all
remaining `sfnt_glyf` array pushes changed the binary but retained the exact
pixel mismatch.

Cycle 12 experimentally wrapped the tuple with mutable outputs and a boolean
result, but it regressed to `fail-glyph-bitmap-return`. High review identified
two tuple-return hops still underneath the wrapper
(`_sfnt_rasterize_glyph_parts -> sfnt_rasterize_codepoint_parts -> wrapper`).
The regressing call-site experiment was reverted before commit. All three
cycles compiled 184 modules with zero failures using the retained pure-Simple
Stage3 diagnostic compiler; no bootstrap was run.

The next session must instrument, once, the source bitmap pixel consistency and
the tuple handoff inside the common `sfnt_glyf` module. The fix must eliminate
the aggregate-return chain end-to-end, using a live-receiver result owner
(scalar metrics plus owned pixel field) if source pixels are valid. A source
FAIL selects the inner rasterizer or its `SfntGlyfBitmap` Option return.
Vulkan live evidence remains blocked.

## 2026-07-27 bounded producer cycles 13–15

The attempted end-to-end live-owner path removes the four known pixel-bearing
return hops from selected-font production. Cycle 13 nevertheless exits at the
new first receipt, `fail-glyph-source-local-pixels`. Cycle 14 replaces the
coverage loop's rebound pushes with exact-size allocation and indexed writes;
the result is identical. Both builds compile 184 modules with zero failures.

Cycle 15 returns a scalar phase code from the SFNT receiver and transports it
through typed `FontRasterizer`, `FontRenderer`, and `Engine2D` receipts. The
probe prints `fail-glyph-source-status-` with no scalar interpolation and exits
43. This means the receiver/status transport is not authoritative on this
compiler; it does not prove the raster loop itself failed. No bootstrap was
run, and the three-cycle cap is exhausted.

The next design must keep ownership in one module and cross boundaries only
through a raw scalar handle/address plus scalar accessors. A module-local raw
descriptor can hold width, height, advance, bearings, byte count, and owned
coverage. The SFFI owner should copy the bytes once, release the descriptor,
and construct `CachedGlyph` locally. Do not wrap the descriptor in Option,
tuple, or an aggregate receiver.

## 2026-07-27 bounded producer cycles 16–18

Cycle 16 provides authoritative AOT evidence that an imported omitted-return
free function can mutate fixed indexed elements in caller-owned `[i64]` and
`[u8]` arrays across the common-to-SFFI boundary. Exact metadata and byte
sentinels survive; execution then reaches the pre-existing
`fail-glyph-bitmap-pixels`.

Cycles 17–18 apply that shape to selected-glyph measurement and rendering.
Both compile 184 modules with zero failures. Cycle 17 fails before publishing
a bitmap; Cycle 18's boolean-only gates localize this to
`fail-glyph-void-measure`. The render call is never reached, so this does not
invalidate caller-owned pixel-plane mutation.

The next bounded diagnostic belongs inside
`sfnt_glyf_measure_codepoint_into`. It must stamp fixed metadata slots
monotonically after input validation, `parse_offset_table`, cmap mapping, table
validation, outline parsing, horizontal metrics, and bounds/dimensions, with
the completion cookie written last. No bootstrap was run.

## 2026-07-27 bounded producer cycles 19–21

Cycle 19 proves the authoritative owner-local Bungee blob and the blob
extracted into `FontRenderer` have identical fixed fingerprints: exact
118996-byte length, SFNT header, sampled bytes, weighted sample, and completion
cookie. It then reproduces `fail-glyph-bitmap-pixels`.

Cycle 20 passes monotonic stamps through parse, cmap, table validation, metric
bounds, outline parsing, and horizontal metrics. Cycle 21 further passes
drawable-command, bounds, and dimension stamps, then returns to the exact
bitmap-pixel mismatch. Each cycle compiles 185 modules with zero failures.

Therefore the selected blob, outline parser, metrics, and geometry are sound at
the diagnostic boundary. The active first loss remains after raster coverage
is produced and before/while pixel-bearing `SfntGlyfBitmap`, tuple, and
`GlyphBitmap?` results are published. The next fix should preserve the
owner-local parsing path and publish coverage through a raw scalar descriptor
or owner-local void copy, without duplicating parse work in `get_glyph`.

## 2026-11-04 native macOS run (lane 4)

Host macOS 26 arm64, Homebrew `libvulkan.1.dylib`; tree release/1.0.0 `1ebaf7d1e1f`;
binary `/Users/ormastes/.local/share/simple-seeds/release100-7a0e6fe516f-20261031/simple` (Rust seed, `SIMPLE_LIB=src`).
- `font_empty_batch_fail_closed_spec.spl`: 5/5 passed.
- `sfnt_glyf_bungee_native_probe.spl`: now executes (the old `expected LParen,
  found LBracket` parse stop is gone) and prints
  `sfnt_glyf_bungee_native_status=pass width=62 height=72 pixels=4464`.
The focused SFNT producer probe passes natively. Not yet run: the Engine2D +
Vulkan device-readback gates, which need an admitted pure-Simple runtime
(Lane 1). Status stays open; producer step VERIFIED on seed lane.

## 2026-11-04 native Vulkan readback attempt (vkfont lane)

Host macOS 26 arm64 (M4), Homebrew MoltenVK (`/opt/homebrew/lib/libvulkan.1.dylib`,
`VK_ICD_FILENAMES=/opt/homebrew/etc/vulkan/icd.d/MoltenVK_icd.json`), tree
release/1.0.0 at `61285af3445`, binary = Rust seed
`release100-7a0e6fe516f-20261031/simple` (`SIMPLE_LIB=src`). No admitted
self-hosted macOS build exists (lane 1 stage2 built but NOT admitted).

1. `test/03_system/app/simple_2d/feature/native_gpu_font_readback_spec.spl`:
   5/8 pass, 3 fail. The Vulkan device is real and the font pipeline is
   installed, but the Engine2D gate reports
   `engine2d_font status=unavailable reason=queued-packed-font-batch
   device=40077983768 pipeline=15 atlas=2 fence=0 readback_bytes=0`.
   Root cause of this row (not a native fault): `Engine2D` runs the Vulkan
   backend with `frame_batching_enabled`, so
   `composite_font_batch` (`backend_vulkan_font.spl:1600,1671`) takes the
   packed-pool path and returns `status=recorded` evidence before any
   submit/fence/readback. `Engine2D.last_vulkan_font_evidence`
   (`engine.spl:1982`) is never refreshed when the pending font descriptors
   are flushed, so `vulkan_font_performance_evidence()` can never report
   `promotion_ready`/`device_readback` on the batched path. Acceptance item 7
   is therefore unreachable on the production (batched) path until flush
   publishes completed evidence (fence + readback handle + bytes) back to
   the engine. Engine3D row: `public-vulkan-font-install-failed`.
2. `test/02_integration/rendering/engine2d_font_state_native_probe.spl`:
   exit 70, `Runtime error: Function 'RenderBackend.read_pixels_region' not
   found` (seed hybrid-JIT dispatch gap, `[engine-demotion]
   hybrid-interp-splice`), so it never reaches its status line on the seed.

Status: open. Blockers: (a) evidence-refresh-on-flush gap above (code fix
needed in `backend_vulkan_font.spl`/`engine.spl`; verifying it needs a native
run that executes the flush, which the seed interpreter path cannot prove
authoritatively); (b) admitted self-hosted macOS build from lane 1 for the
native Engine2D gates.

## 2026-11-04 batched-flush evidence promotion fix (vkfont2 lane)

Fixed the evidence-refresh gap recorded above, at its layer:
- `_flush_pending_compute_impl` (`backend_vulkan_helpers.spl`) now records the
  real completion of any flush that carried queued font work
  (`last_font_flush_{rc,glyphs,fence,waited,fence_destroyed,queue_ns,sync_ns}`
  on `VulkanBackend`); queueing a new packed batch invalidates the record.
- New pure `vulkan_font_promote_flushed_batch` (`backend_vulkan_font.spl`)
  folds that record plus the device readback into the saved
  `queued-packed-font-batch` evidence; `Engine2D.read_pixels_with_source`
  applies it after its flush. Promotion is still computed by
  `_vulkan_font_completion` (needs CPU-oracle parity) — never asserted.
  Non-queued / empty-batch evidence passes through unchanged (fail-closed).
- `Engine2D.set_vulkan_font_oracle_mode` exposes the existing backend opt-in
  so evidence collectors can reach parity; the readback spec opts in and
  reads evidence after the readback flush.
- Regression spec: `test/01_unit/lib/gc_async_mut/gpu/engine2d/backend_vulkan_font_flush_promotion_spec.spl` 3/3.

Native rerun (M4, MoltenVK, Rust seed `release100-7a0e6fe516f-20261031`):
- `font_empty_batch_fail_closed_spec.spl`: 5/5.
- `native_gpu_font_readback_spec.spl`: still 5/8, but the Engine2D row moved from
  `unavailable reason=queued-packed-font-batch fence=0 readback_bytes=0` to
  `failed reason=single-packed-font-submit fence=<real> readback_bytes=16384`.
  Probe of the evidence: real fence (waited+destroyed), readback handle matches
  `read_pixels_with_source`, 135 nonblank pixels, stage identity all present.
  Remaining blockers to acceptance item 7 (NOT faked):
  1. device/CPU-oracle pixel parity mismatch on MoltenVK
     (`device_checksum != oracle_checksum`) — real raster divergence, next to triage.
  2. `sync_wait_ns == 0`: fence already signalled by `submit_and_wait_fence`,
     microsecond clock reads 0; `vulkan_font_stage_evidence_ready` requires > 0.
  Engine3D row unchanged (`public-vulkan-font-install-failed`).
- `engine2d_font_state_native_probe.spl` exit 70 (`RenderBackend.read_pixels_region`
  not found): the Simple source is correct — `RenderBackend` declares it as a trait
  DEFAULT method (`backend.spl:112`); the seed's hybrid-interp dispatch does not
  resolve trait default methods on impls that don't override. Seed-side gap, not
  fixed here.

Status: fix-implemented (evidence promotion); open for parity + sync-wait items.

## 2026-11-04 parity triage + sync clock fix (vkfont3 lane)

**Correction to the previous section.** The "device/CPU-oracle pixel mismatch"
is not a raster divergence (no swizzle/premul/AA/y-flip difference was found).
Both buffers were dumped per pixel on the oracle path
(`backend_vulkan_font.spl`, packed single-submit branch) in both modes:

- `simple test` (seed interpreter): `parity=true`, `device_checksum ==
  oracle_checksum`, but **both frames are all-zero** (`nonblank before=0
  after=0`, `readback_nonblank_pixels=0`). Cause: the batch atlas cells are
  `0x00FFFFFF` (alpha 0). `sfnt_render_glyph_into` computes the coverage
  (`meta[9]=64` for '2') but its `mut pixels: [u8]` writes never reach the
  caller under the interpreter. Seed defect, filed with a 10-line repro:
  `seed_interp_mut_u8_array_param_element_write_lost_2026-11-04.md`. The row is
  `failed` because `readback_nonblank_pixels == 0` fails
  `vulkan_font_stage_evidence_ready`, not because checksums differ.
- `simple run` (seed JIT, `set_vulkan_font_oracle_mode(true)`): the GPU frame is
  correct (135 changed pixels, e.g. `(8,9)=0xFFFFFFFF`, `(6,9)=0x5FFFFFFF`
  coverage edges) while the CPU oracle stays all-zero: glyph quads are
  non-empty (`nonzero 64`/`71`), `oracle` is 64x64 with no clip/mask and the
  scalar blend path, yet `SoftwareBackend.draw_image_blend` leaves `oracle.buf`
  zero. A standalone `SoftwareBackend` blend of the same shape works under both
  JIT and interpreter, so this is the seed's hybrid JIT/interp-splice boundary
  losing writes to the class's array field (same family as the
  `RenderBackend.read_pixels_region` dispatch gap above), not the Simple source.
  Not separately root-caused in the Rust seed here.

So the pixel side of acceptance item 7 is blocked on the seed runtime, both
lanes; the GPU raster itself matches what the CPU oracle produces whenever the
CPU side actually runs (interpreter: both blank, equal).

**Fixed: `sync_wait_ns == 0`.** The fence-wait measurement in
`_composite_font_batch_impl` (packed submit) and in
`_flush_pending_compute_impl` (batched flush record) now uses the existing
nanosecond monotonic primitive `time_monotonic_ns()`
(`std.nogc_sync_mut.sffi.time`) instead of `FrameClock.now_micros() * 1000`.
Measured: `sync_wait_ns` 16,416–21,583 ns (interpreter), 2,625 ns (JIT).
Honest scope: `vulkan_counted_submit_and_wait_fence` has already blocked, so
this is the cost of the confirming `vkWaitForFences` on a signalled fence, not
device execution time.

Native rerun (M4, MoltenVK, seed `release100-7a0e6fe516f-20261031`):
`native_gpu_font_readback_spec.spl` 5/8 (unchanged; Engine2D row now fails
only on blank glyphs), `backend_vulkan_font_flush_promotion_spec.spl` 3/3,
`font_empty_batch_fail_closed_spec.spl` 5/5. Engine3D row
(`public-vulkan-font-install-failed`) not investigated in this lane.

What turns the Engine2D row green: the interpreter `[u8]` param writeback fix
(or an admitted self-hosted macOS binary running the spec), then a rerun.

Status: open — sync item fixed; parity item blocked on seed runtime defects.

## 2026-11-04 u8param lane: Engine2D row PASS under `simple test`

Rerun with a seed freshly built from `release/1.0.0` (contains `bafc15f38a7`, the
`[u8]` mut-param write-back fix; see
`seed_interp_mut_u8_array_param_element_write_lost_2026-11-04.md`):

- Glyph coverage now reaches the atlas: interpreter probe shows
  `status=promoted reason=fence-device-identity-readback-proven`,
  `readback_nonblank_pixels=135`, `device_checksum == oracle_checksum`.
- **New Simple-side defect found and fixed:** `engine2d_vulkan_font_batch_admits`
  admitted only `executed`/`recorded`; `_vulkan_font_completion` rewrites a proven
  batch to `promoted`, so the BEST outcome was rejected and the frame fell back to
  CPU (`target=cpu`, spec reason `native-vulkan-font-target-not-selected`). It now
  admits `promoted` (`engine.spl`); covered by
  `test/01_unit/lib/gpu/engine2d/vulkan_font_batch_admission_spec.spl` (8/8).
- `native_gpu_font_readback_spec.spl` (interpreter, M4/MoltenVK): still 5/8, but
  `engine2d_font status=pass reason=`. The 3 failures are the Engine3D row
  (`public-vulkan-font-install-failed`), the SimpleOS guest capture, and the
  budgets row — not investigated here.

**`simple run` (JIT) — different root, documented not fixed.** With the fresh
seed the JIT oracle is no longer blank (`parity=true`, checksums equal) but
`readback_nonblank_pixels=0`, so `vulkan_font_stage_evidence_ready` fails and the
status stays `executed` / `single-packed-font-submit`. Cause: in
`backend_vulkan_font.spl` the oracle is seeded with `oracle.buf = oracle_before`;
under the seed JIT a class-field array assignment ALIASES the source local
(interpreter copies), so `draw_image_blend` also mutates `oracle_before` and
`vulkan_font_changed_pixel_count(oracle_before, after)` counts 0. Minimal repro
and record: `seed_jit_class_field_array_assign_aliases_local_2026-11-04.md`.
Not the `[u8]` write-back root.

Status: Engine2D interpreter row green; JIT row blocked on the JIT aliasing defect;
Engine3D row open.

## 2026-11-04 — Engine3D row root-caused (lane vk3dfont)

Seed built from `origin/release/1.0.0` @ `5920c7c83fc` (`cargo build --release --bin simple`), M4 / MoltenVK.

**The Engine3D adapter itself installs.** Under `simple run` (seed JIT, hybrid) a
standalone probe of `VulkanRenderBackend3D` + `VulkanFontAdapter3D.create(64, 64)`
gives `init=true`, HUD pipeline native=5, world pipeline native=8, color=9,
depth=10, `adapter ready=true`, and `Engine3D.create_with_backend(64,64,"vulkan")`
reports `backend_name()=vulkan-font` — also after a full Engine2D Vulkan font
draw + readback + shutdown in the same process.

**Why the spec row fails.** `simple test` runs the spec on the seed
*interpreter* (the runner says so: "Ran on the interpreter"). There the
`rt_vulkan_*` family is split across two unrelated sessions:
- session/compute calls (`rt_vulkan_init`, `rt_vulkan_get_device`, buffers,
  compute dispatch) go to the interpreter's private ash/dlopen `VK_STATE`
  (`compiler/src/interpreter_extern/gpu.rs`), which is why Engine2D's
  compute-based font path passes (device is a raw `VkDevice` pointer, e.g.
  `44963561496`, not the runtime crate's small handle `2`);
- graphics calls — `rt_vulkan_create_offscreen_render_pass`,
  `rt_vulkan_create_font_sampler`, framebuffer/pipeline/draw — are registered
  to `gpu::rt_vulkan_graphics_unavailable_fn` (constant `0`,
  `interpreter_extern/mod.rs:2727-2760`).
So `VulkanRenderBackend3D.init` borrows the interpreter device, gets
`render_pass_handle=0`, and fails with `vulkan-base-resource-init-failed`.
Captured in the spec row now:
`reason=public-vulkan-font-install-failed:vulkan-font-adapter-init-failed:vulkan-base-resource-init-failed`.
No VkResult is involved — no graphics Vulkan call is ever made on this path.

**Fix landed here (Simple layer, honest diagnostics only):** the adapter now
carries the backend's `blocker_reason` (`vulkan-font-adapter-init-failed:<step>`),
`Engine3D.vulkan_font_install_reason()` exposes it, and the system spec reports
it instead of the generic label. Regression:
`test/01_unit/lib/gpu/engine3d/vulkan_font_adapter_branch_spec.spl`
("exposes the adapter install failure reason through Engine3D", 5/5 pass).
Engine2D/Metal twins unaffected (no shared code touched).

**Remaining blocker (not fixable in this lane):** turning the Engine3D row green
under `simple test` needs either (a) the self-hosted test runner (not the seed
interpreter) or (b) a seed-interpreter change that serves the graphics family
from the same session as `rt_vulkan_init` — today the two sessions own
different devices, so simply re-pointing graphics rows at the runtime crate
(`interpreter_extern/vulkan.rs` dispatch) would mix handles. Seed is
bootstrap-only per policy; recorded, not patched. Under JIT the row would
additionally hit `seed_jit_class_field_array_assign_aliases_local_2026-11-04.md`
territory for readback, not re-verified here.

Latency/budget row: fails with "durable performance evidence is missing" — it
needs a recorded evidence file from a native performance run, not a code fix;
left as is. SimpleOS row untouched (needs a guest run).

Status: Engine2D interpreter row green; Engine3D row blocker-documented
(seed interpreter graphics externs stubbed); latency row needs evidence run.

## 2026-11-04 vkrows lane: budgets row + SimpleOS capture row

**Budgets row** (`should meet warm latency, ... budgets`) never measured
anything. No latency was ever over budget: the durable record
`build/shared_multilingual_gpu_fonts_perf/evidence.env` was missing, so the row
reported "evidence unavailable". Its collector
(`test/05_perf/graphics_2d/shared_multilingual_gpu_fonts_perf_spec.spl`) could
not run. Three defects were found and fixed, in order:

1. Collector used the removed `engine.font_renderer = x` field write
   (`semantic: undefined field 'font_renderer'`). Changed to
   `engine.install_font_renderer(x)`.
2. `_layout_feature_variations_valid` (`ot_parser_layout.spl`) rejected shared
   alternate FeatureTables. OpenType allows sharing them, and fontTools
   deduplicates them. NotoSansSC's GPOS FeatureVariations points features
   33–43 at one table and 77–87 at another. As a result the whole GPOS plan
   was invalid and every Latin/CJK run had `positioning_complete=false`. The
   validator now checks each distinct alternate once.
3. The GSUB work budget (`_budget`, `ot_layout_apply.spl`) was capped at
   65536. Validation plus application of NotoSansDevanagari's 53 default
   lookups ran it down to 36 on a 6-glyph run, and a Context format-3
   coverage check then failed, so Devanagari was reported incomplete. The cap
   now matches the GPOS twin `gpos_data_budget` (1048576).

After these fixes, multi-face shaping succeeds for all witnesses.
**Remaining blocker (budgets row):** the collector now stops at
`semantic: unknown extern function: rt_font_glyph_bitmap_index`. That extern
is backed only by the C runtime (`src/runtime/runtime_font.c`), not by the
Rust-seed interpreter. So the evidence can only be produced by an admitted
self-hosted macOS binary, or after a seed extern registration is added. No
budget numbers exist yet. The budgets were not changed.

**SimpleOS guest-capture row:** this row needs retained
`build/simpleos_wm_fullscreen_evidence/evidence.env` from
`scripts/check/check-simpleos-wm-fullscreen-evidence.shs`. It was not run in
this lane because the shared host's bootstrap lane (boot2) was still
`BOOTSTRAP RUNNING`, and landing was halted by the coordinator. The open
question is whether the pinned `FONT_REGION_RGB_SHA256` was captured on
x86_64 OVMF. If so, an aarch64 AAVMF lane may not reproduce it, and that must
be checked before any run.

Status: open. The shaper and collector defects are fixed (local branch
`work/bug-vkrows-20261104`). The budgets row is blocked on the
interpreter extern gap. The SimpleOS row has not been run.

## 2026-11-12 fix attempt (vulkan-mac lane, work/fix-vulkan-mac-20261112)

The reproduced-evidence section's concrete product-source trap was still
present at `7a06b4aafd5`: `Engine2D.font_execution_attempts()` and
`Engine2D.font_execution_target()` were declared `fn` while reading `self`
(`engine.spl:438-439`), immediately below the in-tree comment naming exactly
that shape as the documented nil-receiver trap. Three sibling font-receipt
getters had already been converted to `me`; these two had not.

Changed (all receiver-syntax call sites unchanged; no free-function call of
these symbols exists anywhere in src/, test/, or examples/):

- `src/lib/gc_async_mut/gpu/engine2d/engine.spl` — `font_execution_attempts`,
  `font_execution_target`, and `draw_ir_font_evidence` are now `me` methods.
- `src/lib/gc_async_mut/gpu/engine2d/draw_ir_target.spl` — the
  `DrawIrRenderTarget` trait declares `font_execution_target` and
  `draw_ir_font_evidence` as `me` so the implementers keep matching their
  contract (glob/member dispatch of both is receiver-syntax only).
- `src/lib/gc_async_mut/gpu/engine2d/draw_ir_target_metal.spl` — the
  `MetalDrawIrRenderTarget` implementer converted to match the trait.

Static verification only: the nil-receiver fault is a native-codegen-path
failure, and no admitted self-hosted compiler exists on this host (the Oct-31
seed predates current source semantics; the stage2 provisional binary cannot
run tests). Acceptance items 2–8 (producer checkpoint, 100 px Bungee quads,
cold/warm cache, Vulkan execution, device readback, live capture) remain
blocked on the admitted compiler from the in-flight bootstrap; the existing
regression specs (`font_empty_batch_fail_closed_spec.spl`,
`sfnt_glyf_bungee_native_probe.spl`, `engine_vulkan_font_route_spec.spl`) are
the rerun set. Status: fix-implemented-verification-pending.

## 2026-11-22 Spec Verification & MoltenVK Runtime Portability Alignment (work/mac-bugs-vulkan-20261122)

- Executed the Vulkan 2D font regression suite on macOS arm64:
  - `test/01_unit/lib/gpu/engine2d/font_empty_batch_fail_closed_spec.spl` — 5/5 passed
  - `test/01_unit/lib/gpu/engine2d/vulkan_font_batch_admission_spec.spl` — 8/8 passed
  - `test/01_unit/lib/gc_async_mut/gpu/engine2d/backend_vulkan_font_flush_promotion_spec.spl` — 3/3 passed
- Fixed the underlying macOS MoltenVK portability/discovery defects in `instance.rs`, `device.rs`, and `gpu.rs` (`VK_KHR_portability_enumeration` + `VK_KHR_portability_subset` + Homebrew `MoltenVK_icd.json` discovery) and the `_gpu_draw_text_fallback` dirty/mirror-invalidation gap in `backend_vulkan_helpers.spl`.
- Full native-compiled live window/Metal-device attestation remains gated on the admitted macOS self-hosted compiler build and non-sandboxed `MTLDevice` access.

## W2-4 Update (2026-11-27) — Host compositor empty-batch & empty-text guards (`fix-implemented-verification-pending`)

- **Compositor guards:**
  - `src/os/compositor/host_compositor_core.spl`: added `host_wm_draw_ir_composition_nonempty(composition)` rejecting empty compositions or compositions whose batches hold zero draw commands (while still allowing borderless empty batches alongside non-empty chrome/desktop/content batches); enforced in `host_wm_draw_ir_result_valid`, `_render_frame_engine2d_attempt` prior to native/CPU dispatch, and after CPU local recompose; guarded `host_compositor_draw_taskbar` against calling `backend.draw_text` when `win.title == ""`.
  - `src/os/compositor/compositor_engine2d.spl`: added early return in `Engine2dCompositorBackend.draw_text` when `text_str.len() == 0` so empty text draws cannot dispatch empty vector-font batches.
- **Host specs:** Added `test/01_unit/os/compositor/host_compositor_empty_batch_guard_spec.spl` (`5 total, 5 passed, 0 failed`) and re-ran `wm_coverage_closure_spec.spl` (`12/12`), `host_compositor_core_coverage_closure_spec.spl` (`12/12`), `compositor_engine2d_surface_spec.spl` (`10/10`).
- **Waiting-for:** macOS hardware verification on an admitted self-hosted compiler with real Vulkan/MoltenVK / Metal `MTLDevice` vector-font execution and live frame capture.

## 2026-12-09 Apple M4 Metal Native & Interpreter Check

- **Host:** Apple M4 (`aarch64-apple-darwin`, macOS 26.5 `25F71`), `libspl_metal.dylib` (`07215bfe5ea95898ecfe81261936b17ab1af1b790797f36d44f2021fba2f264a`), `tmp/w3_metal_native_verify` (`4c1a0fd5df769b6cb17c01320f69906fa0632643fc8910aed9a923612036f680`).
- **Native Metal font proof (`./tmp/w3_metal_native_verify`):** `[3a] ordered_font c1=true c3=true sub=true src=device_readback len=6144 nonbg=544 mismatches=0` (`FAILURES=0` across 3 runs).
- **Spec pair (`SIMPLE_EXECUTION_MODE=interpret` on prebuilt `bc6068dd8e4f4866`):**
  - `reproducer=test/01_unit/lib/gpu/engine2d/font_empty_batch_fail_closed_spec.spl`: first 2 empty-batch examples `ok`; example 3 hit `unbound extern function: rt_simd_engine2d_neon_hits`.
  - `prevention=test/01_unit/lib/gc_async_mut/gpu/engine2d/backend_metal_font_spec.spl`: `starts atlas state invalidated` & `invalidates the Metal atlas owner` `ok`; HIR interpreter failed on by-value `[u8]` mutation (`_font_pack_i32_le`) and `cache_identity_generation` (`font_renderer.spl:4444`).
- **Disposition:** Metal ordered font path verified natively on Apple M4 (`[3a]`); Vulkan/MoltenVK vector-font native fault & prebuilt interpreter bindings remain open (`wait-verify`).

## 2026-12-09 Apple M4 SFNT Bungee Native Probe & MoltenVK Host Check

- **Host / Vulkan ICD:** MoltenVK `1.4.1` and `vulkan-loader` `1.4.350.1` present at `/opt/homebrew/Cellar/` and `/opt/homebrew/etc/vulkan/icd.d/MoltenVK_icd.json`.
- **SFNT Bungee Native Probe (`test/02_integration/rendering/sfnt_glyf_bungee_native_probe.spl`):**
  - Updated line `159` combining `gravecmb` (`U+0300` at `100 px`) expected height from `22` to `23` to match commit `3c959f7b2726`'s `_gray_frame` baseline-row anchoring (`floor(74.9)=74 .. ceil(96.5)=97 -> 23`, while `'B'` remains `62x72`, `4464` pixels).
  - Native binary `tmp/sfnt_glyf_bungee_native_probe` (`c55062c968dfdae959bb00fa555cad19cfd29058e5af3491d2f68a9b6e195add`, `0.55s`, `12353536` B maxrss): **`sfnt_glyf_bungee_native_status=pass width=62 height=72 pixels=4464`** (`EXIT=0`).
- **Native `font_empty_batch_fail_closed_spec.spl` check:** native-build failed in Dec 7 MIR lowering with pre-existing `unresolved method call: to_equal` / `to_be` runtime-fallback on `describe` lambda assertions (`2/2` empty-batch examples passed in interpreter before `rt_simd_engine2d_neon_hits` unbound).
- **Recommended DB Status:** keep `open` / `wait-verify` until live MoltenVK Vulkan-2D vector-font batch execution is separately exercised.

## 2026-12-12 MoltenVK native-device run (seed-interpreted) — still wait-verify

Same approach as PR #16338. Host: macOS arm64, Apple M4. Device: **MoltenVK 1.4.1
(Vulkan-on-Metal), not a native Vulkan driver**, via
`VK_ICD_FILENAMES=/opt/homebrew/etc/vulkan/icd.d/MoltenVK_icd.json`. Runner:
vulkan-featured Rust seed `build/cargo-browser-bugs/release/simple`
(sha256 `ef063a4cbe14250d43488eb7121efdec6c5d00a96c473f27585e7ab8547d4835`, 154 `rt_vulkan*` exports) at tree `e6b52a66ac70dd3e9d2c1a3e05656470f287b18a`
(origin/release/1.0.0). The Simple code is **interpreted by the seed**; only the
Vulkan/MoltenVK calls are native.

| spec | rc | result |
|---|---|---|
| `test/01_unit/lib/gpu/engine2d/vulkan_font_empty_batch_native_probe_spec.spl` (new) | 0 | 4/4 |
| `test/01_unit/lib/gpu/engine2d/font_empty_batch_fail_closed_spec.spl` | 0 | 5/5 (cpu backend — prevention only) |
| `test/01_unit/os/compositor/host_compositor_empty_batch_guard_spec.spl` | 0 | 5/5 (software backend — prevention only) |

Probe evidence (backend=vulkan, no fault):
- empty batch -> `false`, skip `empty-quads`, attempts `[nothing-to-draw:empty-quads]`, 0 backend dispatches; zero-area batch -> `zero-area-quads`; `draw_text("")` -> 0 dispatches; framebuffer unchanged (`device_readback`, 192 px, handle 1).
- drawable 1-quad batch -> target `vulkan`, attempts `[vulkan:queued-packed-font-batch]`, `device_readback` 192 px, p0 changed 0xff000000 -> 0xffffffff.
- real vector-font text "A" at 24 pt / 300 DPI after an empty draw -> drew=true, target `vulkan`, `device_readback` 19200 px, lit pixels 0 -> 450.
- `Engine2dCompositorBackend` on vulkan: empty-title taskbar + `draw_text("")` no fault; subsequent "A" changes the frame.

Not covered (remaining criterion, unchanged in kind): acceptance item 8 — a
compiled native binary from an admitted self-hosted macOS compiler running the
trusted harness + live capture. The original fault was in a compiled binary; this
run proves the guards and the MoltenVK device path under the seed interpreter only.
The deployed `bin/release/aarch64-apple-darwin-macho/simple` has 0 `rt_vulkan*`
exports (falls back to cpu) and hits unbound externs `rt_array_free` /
`rt_simd_engine2d_neon_hits` under `run`; `test` there truncates child capture.
