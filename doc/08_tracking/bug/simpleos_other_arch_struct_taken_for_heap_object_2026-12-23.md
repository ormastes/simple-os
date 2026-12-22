# Kernels other than x86_64 take a struct for a string, array or enum

Status: OPEN (P1 for arm64 and riscv64). Found 2026-12-23 while fixing x86_64.

## Defect

Compiled code tags plain structs like heap objects, and before it frees the copy
of a struct argument it compares that copy with the result (`rt_native_neq`). A
struct has no `HeapHeader`. The C runtimes of arm64, riscv64, arm32, riscv32 and
x86_32 read its first word as one: `IS_HEAP` tests the pointer tag only. The
bounds checks (`riscv_plausible_heap_ref`, `arm64_heap_contains`) do not help,
because the struct lies inside the heap.

## Effect

When the first 32 bits of the struct are 1 (string), 2 (array) or 7 (enum) and
the other operand really is such an object, the runtime follows the next words of
the struct as length and pointer. On x86_64 only one byte was compared, so random
numbers were enough: the Ed25519 public key came out wrong in the kernel. The
other architectures compare 32 bits. Large random numbers rarely hit that, small
ones do: a struct that starts with a count, an id or an enum index.

Exposed is every function that takes a struct and returns a string, array or
enum. No program is known to be wrong on these architectures: found by reading,
not measured there. Unlike x86_64 they do not go on after such a fault as far as
was read, but a wrong length inside mapped memory gives no fault at all.

riscv64 compares strings and enums but not arrays, and the runtime in
`ghdl_boot_info_runtime.c` compares by identity, so it is not affected.

## Fix

As on x86_64 (`arch/common/object_header.h`): the allocator marks a block whose
constructor wrote a header, and all readers ask `HAS_HEADER`. arm64 and riscv64
use bump heaps without a block head, so they need either the shared
`simpleos_reclaim_heap.h` or a mark per allocation (16 bytes to keep the
alignment). Until then `HAS_HEADER` is the tag test there.

Test to port: `struct-words` in `arch/x86_64/runtime_probe_entry.spl`.
