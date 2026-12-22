# The ring-3 link test does not run in CI

Status: OPEN.

- `scripts/qemu/ring3_program.shs` fails when the C runtime of ormastes/simple starts to use a function the libc here does not have. Until 2026-12-23 nothing noticed that: about 20 functions were missing.
- `.github/workflows/ci.yml` checks out only `src/lib` of simple at release/1.0.0. The test needs `src/lib`, `src/runtime`, `config`, `scripts/check/lib`, and clang, ld.lld, llvm-ar, llvm-nm, make, rsync, git. It takes about a minute with a warm cache.
- To do: widen the sparse checkout, install the tools, run the script with the compiler the job already downloads.
