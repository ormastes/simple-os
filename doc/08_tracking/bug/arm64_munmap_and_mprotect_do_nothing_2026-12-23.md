# arm64: munmap and mprotect do nothing

Status: OPEN. Place: `examples/simple_os/arch/arm64/boot/baremetal_stubs.c`, system calls 11 and 12.

| Call | Answer | Effect |
|---|---|---|
| munmap (11) | 0, a false success | the page stays mapped and is never reused |
| mprotect (12) | -95 since the commit of this record, 0 before | none |

- Who calls them: programs through `munmap` and `mprotect` in `libc/simpleos_libc.c`. The malloc of our libc calls neither. The Simple runtime calls `munmap` for mapped files, and `mprotect` for its memory guard and to make loaded code executable; it reports or handles an error of `mprotect`. LLVM calls `mprotect` in its memory layer for generated code and in the JIT.
- Why munmap still answers 0: the comment in the C file says that the guest `lld` crashed in `operator new(nothrow)` when it got -38 (run-20260926_101506). In the LLVM source read here `lld` ignores a failing munmap, and malloc has been replaced since. So the reason may be gone, but only a run of the guest `clang` and `lld` can show that.
- Harm: a program that unmaps a page to catch wrong accesses does not catch them. A program that maps and unmaps in a loop uses up the page pool.
- Wanted: munmap takes the page out of the table, calls `rt_invlpg` and gives the page back; mprotect changes the entry and calls `rt_invlpg`. Until then munmap should answer -95 as well, once the run above passes with it.
- Waits for it: `doc/08_tracking/todo/libc_malloc_returns_pages_2026-12-23.md`.
- With `SIMPLE_MEM_GUARD_RATE` set, `rt_mem_guard_alloc_sampled` maps at least three pages, gets -95 from mprotect, calls munmap and falls back to a normal allocation. munmap keeps the pages, so every sampled allocation loses them. The guard is off by default.
- mmap maps pages that cannot be executed, so generated code could not run here before mprotect refused either.
