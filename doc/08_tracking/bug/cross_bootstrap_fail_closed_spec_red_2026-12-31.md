# Seven cases of the cross bootstrap fail-closed test are red

**Status:** open, not started.

`test/01_unit/os/simpleos_cross_bootstrap_fail_closed_spec.spl` fails in seven cases at
`e41377d2`, run with the seed compiler in the test layout.

- admits static host x86 and rejects dynamic foreign architectures
- builds the host seed before stage 1 and never executes the target seed
- contains no seed-wrapper bootstrap fallback
- keeps bootstrap compilers host-runnable and disables stub fallback
- preserves an isolated cache for every stage
- propagates package failure and advertises only a published archive
- separates target artifacts and fails closed before packaging

The cases compare text of source files with expected lines, and those lines are no longer
there. So the failures say that the script changed, not which behaviour is wrong. No case
runs a stage. Which of the rules still hold was not looked at.

Proposal: decide with `cross_bootstrap_script_copies_nothing_2026-12-31.md` whether the
script stays. If it stays, replace the text cases by cases that call the functions, as
`test/01_unit/os/port/cross_bootstrap_copy_spec.spl` does. If it goes, this test goes too.
