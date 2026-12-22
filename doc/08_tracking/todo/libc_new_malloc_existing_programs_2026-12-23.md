# Existing programs with the new libc malloc

Status: OPEN. Not shown booted for any program that existed before.

`libc/simpleos_malloc.c` replaced the old allocator for every program that links `libsimpleos_c.a`:

- in-guest clang and lld (`port/llvm/clang_static.shs`, `port/llvm/build.shs`): not booted, no SimpleOS build of LLVM is on the host. On the host, clang 23.1.2 with this allocator preloaded compiles a C++ file to the same object as with glibc;
- Rust programs (`port/rust/build.shs`): not booted. `alloc.rs` of the port gave `free` and `realloc` an address inside a block when the alignment was above 16 or above the size. The old allocator ignored that and leaked, the new one ends the program. Fixed in both copies, test `simpleos_rust_alloc_test.shs`. A Rust program linked before this fix with the new libc would stop;
- C programs the guest links itself: `lib/libsimpleos_c.a` from the installer payload;
- the shell (`apps/shell`) is not concerned: it is part of the kernel image and has the boot runtime's heap.

A wrong or double free ended without effect before. Now the program stops with `malloc: not a block` or `malloc: double free` and exit code 134.

To do: relink clang, compile a hello world in the guest, look for `malloc: ` in the serial log; the same for `port/rust/examples/hello.rs`.

The guest clang run should follow soon. A hint from the review for it: C++ aligned `new` passes the alignment to the allocator unchecked. The compiler only gives powers of two; a caller that names the function itself with anything else gets a wrongly aligned block.
