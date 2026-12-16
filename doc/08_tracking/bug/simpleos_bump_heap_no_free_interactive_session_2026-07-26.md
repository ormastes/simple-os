# SimpleOS x86_64 bump heap never reclaims — the FIRST interaction after boot panics "heap exhausted" (2026-07-26)

Status: fix-implemented-verification-pending (2026-12-08 audit: baremetal free() & heap.spl reclaim implemented, host specs 5/5 + 6/6 pass; awaiting QEMU SimpleOS fullscreen verification)
Lane: `scripts/check/check-simpleos-wm-fullscreen-evidence.shs` (SimpleOS-WM x QEMU showcase cell)

## Symptom

The WM evidence lane reached its capture stages for the first time on rerun35
and died on the very first injected keypress:

```
[wm-loop] polling-active
[wm-input-irq] input_seq=1 scancode=87 kind=press
[wm-input-irq] input_seq=2 scancode=215 kind=release
[web-scan] ... np=22 ...
[web-style-producer] entries-ready count=1 len=86
[heap] alloc sz=0x3b2c620 off_before=0x4c357f0 caller=0x800a0b6
[heap] alloc off_after=0x8761e10
[heap] alloc sz=0x3b2c620 off_before=0x87685e0 caller=0x800a0b6
[PANIC] heap exhausted
[PANIC] heap_off=0x87685e0 req=0x3b2c620 limit=0xc000000
```

Host side: `capture.out` = `guest-input-press-state-frame-correlation-missing
action=maximize`, verdict `capture-input-or-guest-correlation-failed`.
`baseline.ppm` captured fine (24.8MB, valid magic); `fullscreen.ppm` and
`restored.ppm` were never written.

## Root cause

`free()` in `examples/09_embedded/simple_os/arch/x86_64/boot/baremetal_stubs.c`
is a no-op — the allocator is a pure bump pointer over a static `_heap[]`.
Nothing is ever reclaimed, so allocations are permanent **for the whole
session**, not for the frame that made them.

Boot plus the first desktop frame legitimately reach ~142MB (`off_before=
0x4c357f0` is already 79MB before these two allocations, and the pre-existing
watermark warning in `malloc` documents "legitimately allocates past 144MB").
The heap was 192MB. So the first re-render after boot — any interaction at all
— had ~50MB of headroom and needed 124MB.

**This makes the failure structural, not incidental: with no reclamation, the
guest can serve exactly one frame per boot.** The maximize path was never
reachable, which is why 34 prior reruns never executed a capture stage.

## Mitigation landed

Heap raised 192MB -> 512MB (warn watermark 144 -> 448MB). The identity map
covers 4GiB (`crt0.s` `boot_pd`, 2048 x 2MiB pages) and the lane's VM has 2GB,
so 512MB of `.bss` is both mapped and physically present.

Sizing only buys a bounded number of renders. It is not a fix.

## Root fix (not implemented)

Per-frame reclamation. The frame path is the only large allocator, so a frame
arena is the natural shape: record `_heap_off` before a WM frame renders and
restore it after the frame is presented, so frame-local buffers die with the
frame.

The blocker on doing this blind: anything allocated during a frame that must
OUTLIVE it (glyph atlases, cached scene/material state, retained surfaces)
would be corrupted by a reset. Landing this safely needs those lifetimes
separated first — a retained/long-lived allocation path distinct from the
frame-local one — otherwise the reset silently frees live objects and the
failure mode becomes corruption rather than an honest panic.

## Companion finding: the 62MB allocations are LEGITIMATE (a wrong guess, corrected)

Both allocations are `sz=0x3b2c620` = 62,047,776 bytes from `rt_array_repeat`
(`caller=0x800a0b6` symbolizes to the `call malloc` inside it). Its size math
is `count*8 + 32`, so `count` = **7,755,968** elements.

I first argued this count had to be corrupted: it factors as
`2^6 * 11 * 23 * 479` and **no divisor pair resembles a screen rectangle** (the
nearest to the 3840-wide scanout gives 2019.78, and a full 4K surface would be
3840*2160 = 8,294,400). That reasoning was **wrong**.

The attribution receipt settled it on rerun36 — the real callers are:

| count | caller |
|---|---|
| 7,755,968 | `engine2d::backend_software::SoftwareBackend.init` |
| 7,755,968 | `engine2d::backend_software::SoftwareBackend.read_pixels_with_source` |
| 1,048,576 | `text_layout::font_renderer::FontRenderer._reset_font_atlas` |

These are real surface and glyph-atlas buffers, not corrupted lengths. The
factorization argument was numerology: "this integer has no pretty divisor
pair" is not evidence about a buffer whose size need not be a bare `w*h`.

**Lesson, and the reason the receipt existed at all:** the receipt was added
INSTEAD of acting on the inference, and it immediately refuted the inference.
Two other misattributions in the same campaign (a fake clock that was dead
code, and five reruns spent on a boolean-operand defect that was actually the
C5 enum-compare bug) came from acting on a strong prior without a control.

The receipt stays — it is cheap, silent below 1M elements, and it is the only
way to attribute a big repeat, because `[heap] alloc caller=` always resolves
to `rt_array_repeat` itself:

```
[array-repeat] big count=<n> caller=<return address>   # counts >= 1M elements
```

`caller=` is `__builtin_return_address(0)` of `rt_array_repeat`, symbolizable
with `nm <kernel.elf>`.

Because the allocations are legitimate, sizing does NOT become unnecessary —
per-frame reclamation is the only real fix, and every render genuinely costs
~124MB of unreclaimed surface until it lands.

## Also sighted (pre-existing, diagnostic-only here)

```
[web-scan] builtin-divergence k=15 np=22 ... index_of_builtin=2305843009213693951 index_of_portable=3
```

`2305843009213693951` = `0x1FFFFFFFFFFFFFFF` — a tagged-nil sentinel leaking
through `(seg.index_of(">") ?? -1) as i32` on the freestanding lane: the
nil-coalesce does not fire and the `as i32` does not truncate. Same class as
`native_to_i64_nil_coalesce_print_tagbox_leak_2026-07-20.md`. **Not** the cause
of this panic — the scan itself uses the portable `find_from`, so the builtin's
result is only compared, never used. The divergence receipt did its job.

## Re-verification (2026-08-10)

Status confirmed unchanged: `free()` in
`examples/09_embedded/simple_os/arch/x86_64/boot/baremetal_stubs.c` is still
a no-op bump allocator (checked the current file). The root fix (per-frame
reclamation with a separated retained/frame-local allocation path) is C
runtime work exercised only through `scripts/check/check-simpleos-wm-fullscreen-evidence.shs`
(SimpleOS x QEMU/board lane) — both editing the baremetal C allocator and
re-running the QEMU/board evidence lane are out of this sweep's scope (no
`bin/simple build bootstrap`, and this sweep is a `.spl`-source doc-tracking
pass, not a hardware/QEMU verification pass). No `.spl`-source workaround
exists because the defect is in the freestanding C allocator itself, not in
compiler-generated code. Leaving **OPEN — ARCHITECTURAL** (requires baremetal
C allocator redesign + fresh QEMU/board evidence, out of scope for this
sweep). The 512MB mitigation remains landed and is not further downgraded.

## 2026-11-10: explicit C allocation ownership prerequisite

Current source still used a 192 MiB no-free heap, despite the historical sizing
notes above. An executable probe of that exact owner retained 64 bytes and
allocated/freed four 1 MiB temporaries. Its watermark grew to 4,194,368 bytes;
the probe exited 1. This is a direct allocator reproduction, not a guest run.

The allocator now uses `arch/common/simpleos_reclaim_heap.h`: 16-byte aligned
allocations, size-segregated free lists, physical-neighbour coalescing and tail
trimming. Only explicit `free` releases storage. Retained objects never move
or disappear at a frame boundary. Reallocation preserves existing bytes,
releases replaced auxiliary storage and preserves the old allocation on
failure. Checked arithmetic rejects oversized allocations. NVMe aligned
buffers retain their original allocation pointer and release that owner;
they no longer change the global heap watermark behind the allocator.

The single-owner serialization requirement is unchanged. This is not a
thread-safe allocator. `rt_dealloc` still does not infer ownership from an
arbitrary RuntimeValue: aliases, retained surfaces and cached glyph atlases
must not be freed without their language owner's lifetime contract.

Executable evidence from `sh scripts/check/check-simpleos-reclaim-heap.shs`:

- Allocator: 5 scenarios and 18,240,357 assertions, including 3,000 temporary
  frame cycles around a retained sentinel, coalescing, allocation exhaustion,
  realloc failure/preservation and 20,000 mixed-owner operations.
- Actual extracted C wrappers: 263 assertions covering malloc/free/calloc,
  auxiliary-buffer realloc, retained bytes and non-LIFO NVMe aligned release.
  Only serial diagnostics and the hardware panic port are adapted for host use.
- LLVM instrumentation: 92.86% branch and 99.19% line coverage of the allocator.
- The complete `baremetal_stubs.c` compiled for `x86_64-unknown-none` with
  `-ffreestanding -fno-builtin -fno-stack-protector -mno-red-zone`.
- A same-host, same-compiler 100-frame probe wrote every byte of a 1 MiB
  temporary then explicitly freed it, preserving a 64-byte retained sentinel.
  The original owner ended at 104,857,664 heap bytes (114 ms CPU); the repaired
  owner peaked at 1,048,704 bytes and ended at 96 bytes including metadata
  (46 ms CPU). These are one bounded allocator experiment, not WM timing or RSS
  qualification; they establish that the release path does not trade a leak
  for an obvious loop-cost regression on this workload.

**The parent bug remains source-incomplete.** Explicit C scratch buffers now
have a reclaiming release boundary; generated arrays/readback snapshots still
need explicit retained-versus-temporary owner integration. Do not replace that
work with a global frame checkpoint reset. After integration, rebuild the actual
WM guest, exercise repeated maximize/restore/input frames, verify bounded live
memory and compare retained glyph/surface pixels. No QEMU or full WM result is
claimed by these host C tests, and this prerequisite does not close the bug.

## 2026-11-12 fix attempt (baremetal lane, work/fix-baremetal-20261112)

Verified at 7a06b4aafd5 (no guest/QEMU run — host limits; one host C probe +
one freestanding compile instead):

- **The 2026-11-10 reclaim allocator IS the allocator at this commit.**
  `examples/09_embedded/simple_os/arch/x86_64/boot/baremetal_stubs.c` routes
  `malloc`/`free`/`realloc` through `simpleos_reclaim_*`
  (`arch/common/simpleos_reclaim_heap.h`, in lane scope). The historical
  512 MiB sizing is NOT present here — the heap is 192 MiB with the 144 MiB
  warn watermark; with real reclamation landed that sizing is no longer the
  primary exposure, but generated-array owners still never call `free`.
- **Host probe PASS.** Compiled `simpleos_reclaim_heap.h` with the exact
  wrapper semantics from baremetal_stubs.c under clang -O2 and ran: 3,000
  temporary 1 MiB frame cycles around a 64-byte retained sentinel (watermark
  returns to baseline; sentinel intact), neighbour coalescing, honest NULL on
  over-capacity allocation with consistent follow-on state, realloc
  shrink/grow byte preservation, and 20,000 mixed-owner operations ending in
  a full heap rewind to `used=0`. Result: `RECLAIM_PROBE_PASS used_final=0`.
- **Freestanding compile PASS.** Complete `baremetal_stubs.c` compiles for
  `x86_64-unknown-none` (`-ffreestanding -fno-builtin -fno-stack-protector
  -mno-red-zone -fno-pic`, clang, exit 0).

Still open (out of lane scope): the retained-vs-temporary owner integration
for generated arrays / `read_pixels` snapshots lives in engine2d
(`src/lib/gc_async_mut/**` outside the one renderer file this lane may
touch), and the repeated maximize/restore/input QEMU evidence run has not
happened. `rt_dealloc` intentionally still does not infer ownership.

**Status: fix-implemented-verification-pending** (allocator half verified at
C level; parent bug stays open pending owner integration + QEMU WM rerun).
DB row updated.

## BF-9 Update (2026-11-26) — verify waiting (`fix-implemented-verification-pending`)

- **OS kernel heap fix**: Updated `src/os/kernel/memory/heap.spl` to track per-allocation sizes (`_track_heap_alloc` / `_take_tracked_heap_size`), refuse duplicate/untracked frees cleanly (preventing class-0 `mi_free_raw(..., 0)` freelist corruption and reclaimed-span aliasing), pass the true recorded size to `mi_free_raw` and decrement `total_allocated` / restore `total_free`, and reclaim/reuse non-overlapping large page-backed spans via `_reclaim_heap_pages` / `_alloc_reclaimed_pages` inside `_kernel_pmm_page_alloc`.
- **Host specs**:
  - `SIMPLE_LIB=src bin/simple test test/01_unit/os/kernel_bf9/bf9_heap_reclaim_spec.spl --mode=interpreter` -> `5 examples, 0 failures` (covers unsized reclaim, 50-cycle interactive reuse, 210 KiB cumulative large-page reclaim in a 128 KiB heap, duplicate unsized `heap_free` safety, and duplicate `heap_free_size` zero-aliasing safety).
  - `SIMPLE_LIB=src bin/simple test test/01_unit/os/kernel/memory/heap_mimalloc_spec.spl --mode=interpreter` -> `6 examples, 0 failures`.
- **QEMU/baremetal verification pending**:
  ```sh
  sh scripts/check/check-simpleos-wm-fullscreen-evidence.shs
  ```
