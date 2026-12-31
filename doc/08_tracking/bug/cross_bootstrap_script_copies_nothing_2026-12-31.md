# The SimpleOS cross-build script cannot finish: `fs.copy` does not exist

**Date:** 2026-12-31. **State:** open, no repair yet. **Files:**
`port/bootstrap_cross.spl`, `port/_BootstrapCross/*.spl`.

## Who uses it

- `scripts/bootstrap/bootstrap-from-scratch.sh` of ormastes/simple (line 2095, release
  line 1.0.0) hands every SimpleOS target to it
- `port/port_all.spl` has it as a step
- `doc/07_guide/platform/simpleos/simpleos_dev_guide.md` tells people to run it

No CI workflow runs it. Six specs read its text or call small functions of it; none makes
a copy.

## Faults

1. **`fs.copy` is called 5 times and `std.fs` has no such function.** The Rust seed's
   interpreter does not stop: a small program with `fs.copy(a, b)` ends normally and
   there is no file `b`. Its JIT says "module `fs` has no function `copy`" and falls back
   to the interpreter. By reading: `cross_compile_seed` copies the target description
   first, sees that it is missing and ends with "failed to copy target spec". Only a
   file left by an older run lets it go on. The two copies of the finished compiler
   (`cross_compile_stages.spl` lines 754 and 760) are not checked at all: the script
   says "Cross-compiled seed ready" without a file.
2. **A self-hosted compiler does not build it** (Stage 2 of 31 December):
   - `parent_dir` gives `text?`, and two places hand it to a `text` after
     `if output_dir != nil`. The type check wants it opened.
   - with those two repaired: "undefined variable fs" (`fs.copy`, `fs.list_dir`)
   - `_is_safe_path` is not imported in `cross_bootstrap_pipeline.spl`. It is in
     `scripts/check/private_names_unresolved.txt`.

**2026-12-31, later:** fault 1 is repaired. The five copies go through `copy_or_report`, which
ends the stage and names both paths when a copy fails. Fault 2 is open.

## Proposal

- the two `text?` places: `if val output_dir = parent_dir(output):`. A path without
  "/" has no folder to create, so the step is skipped, as today
- `use os.port._BootstrapCross.cross_compile_stages.{_is_safe_path}`, and its line out
  of the list
- `process.run("cp", ["--", from, to])` for the five copies, as the script already does
  for the sysroot, and stop when one fails
- import `list_dir` by name
- then one real cross build for x86_64. Without it the repair is not proven: the build
  has not reached the later steps for an unknown time.

If nobody needs the cross build, remove the script, its step in `port_all.spl`, the
lines in the guide and the branch in `bootstrap-from-scratch.sh` together.
