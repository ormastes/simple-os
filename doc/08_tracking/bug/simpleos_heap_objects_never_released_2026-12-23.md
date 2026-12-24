# SimpleOS: compiled code releases memory, the runtimes ignore it

Status: OPEN (P1), 2026-12-23. Analysis; step 3 is done, the rest is open.
Line numbers: `examples/simple_os/arch` at 994e389.

A server that runs long enough ends in "[PANIC] heap exhausted" on every
architecture. The compiler already emits the release calls. In the cached
modules of one x86_64 kernel (562 objects, entry `user_random_probe_entry.spl`,
OS a88ebf0, simple c6d86b810b9, built with the Rust seed) the relocations name:

| Function | Call sites | What x86_64 does |
|---|---|---|
| `rt_free` | 5017 | frees (since 2026-12-25) |
| `rt_string_free` | 2112 | nothing |
| `rt_array_free` | 353 | missing on main; real in L20's branch (fff9762) |
| `rt_alloc` | 12640 | allocates |
| `rt_string_concat` | 2506 | allocates |
| `rt_transient_array_scope_begin` | 2 | refuses |

These are call sites in the cache, before unused sections are dropped. How many
bytes a request leaks was not measured.

## What is freed today

| Runtime | Freed | Not freed |
|---|---|---|
| x86_64 | C `free()` joins and reuses blocks (`x86_64/boot/baremetal_stubs.c:856`, `common/simpleos_reclaim_heap.h`); `rt_free` uses it | `rt_dealloc` (`baremetal_stubs.c:909`), `rt_string_free` (`:1416`), old arrays of a growing map (`:14059`) |
| arm64 | `free()` reuses blocks of 4096 bytes or more, without joining them (`arm64/boot/baremetal_stubs.c:391`); `rt_array_free` uses it (`:9195`) | smaller blocks, `rt_free` (`:9365`), `rt_dealloc` (`:476`), `rt_string_free` (`:8882`) |
| riscv64 | nothing | `free` (`baremetal_stubs.c:235`, `baremetal_runtime_core.inc.c:180`, `ghdl_boot_info_runtime.c:123`), `rt_array_free` (`baremetal_runtime_core.inc.c:2150`), `rt_string_free` (`baremetal_stubs.c:2776`) |
| arm32 | nothing | `free` (`:164`), `rt_dealloc` (`:205`) |
| x86_32 | nothing | `free` (`:251`), `rt_dealloc` (`:315`) |
| aarch64 and riscv64 freestanding | nothing | `rt_free` (`aarch64/boot/freestanding_runtime.c:150`, `kernel/arch/riscv64/boot/freestanding_runtime.c:150`) |

On riscv64 `rt_transient_array_scope_begin` answers 1 (yes) although nothing is
released at the end (`baremetal_runtime_core.inc.c:2177`). x86_64 answers 0.

## A way out for x86_64

The heap can already reuse memory, so no new allocator is needed. In this order:

1. **Lock the heap.** `simpleos_reclaim_heap.h` says that the caller serializes
   access; `malloc` and `free` do not. On x86_64 at ba5b245 nothing can allocate
   at the same time (read in the source, not tested): every interrupt vector
   ends the program or stops the machine, system calls run with interrupts off,
   and a second CPU only counts itself and halts. So a release needs no lock
   today, but it does as soon as a timer switches tasks or a second CPU runs
   kernel code. Say so in the comment of the release function.
2. **Refuse a bad release.** `simpleos_reclaim_free` trusts the pointer. A
   second release puts a free block on the list twice. L20's branch adds
   `simpleos_reclaim_block`, which tells whether an address is a live block.
   Every release function needs that check and must do nothing if it fails.
3. **`rt_free`** (done, 2026-12-25): raw address from `rt_alloc`; check, then `free()`.
4. **`rt_string_free`:** check the block and that it is a string, then clear
   the type, `free()`, answer 1. Answer 0 for all others, as the host does.
   First every function that hands out a string must follow the rule below.
5. **`rt_array_free`:** as in L20's branch: data, then header, not the elements.
6. **`rt_dealloc`:** leave it. No call was found in the cache above.
7. **Event scopes last.** The host lists every object made in a scope, keeps
   those that were promoted (`rt_transient_heap_promote` walks the object
   graph) and frees the rest (`runtime_native.c`, `rt_transient_array_scope_*`).
   The kernel has neither the list nor the walk. Until both exist, `begin` must
   keep answering 0. Steps 3 to 5 do not need scopes.

## The danger

A wrong release is worse than a leak: the block is handed out again, and two
owners write to it. In a server that can put one session's data into another's.

- **A result that is not new.** The compiler releases the text of `a + b` and
  of `"{x}"` after use because it counts as new. In the kernel
  `rt_value_to_string` returns its argument when that is a string (`:1431`).
  `rt_string_trim` (`:9625`) and `rt_string_repeat` (`:9694`) can do the same.
  If the compiler releases such a result, it releases a string that someone
  still holds. Compare each of these functions with the host's before step 4.
  Bug `simpleos_x86_64_wm_rt_string_concat_heap_growth_2026-12-22` shows how
  easily it happens: its fix lets `rt_string_concat` return an operand. That
  fix is only in the top-level `arch/` copy. Do not carry it over.
- **Keepers the compiler does not see.** C code that stores a value in a static
  variable, for example the TLS secrets in `baremetal_stubs.c`, or in a map.
- **Old contents.** Reused memory is not zero. `rt_alloc` clears it, plain
  `malloc` does not. Keys stay readable after a release until overwritten.
- **Values that are not in the heap:** literals, static objects, user memory.
  The check in step 2 covers them.

## Kernel functions that hand back their argument

Read in the x86_64 kernel at 994e389 (`baremetal_stubs.c` if no file is named),
in the C runtime of the host (`runtime_native.c`) and in the compiler; nothing
was run. "New" in the last column means that the compiler may free the result.

| Kernel function | Hands back | Host | What the compiler believes |
|---|---|---|---|
| `rt_string_concat` | always new | always new | new |
| `rt_value_to_string` (`:1422`) | the string itself | the same | not new, **except** for `print` of an `any` value |
| `rt_to_string` (`:9267`), `rt_value_format_string` without a format (`:9942`) | the string itself | the same for `rt_to_string`; the other not compared | not new |
| `rt_string_trim`, `_trim_start`, `_trim_end` (`:9625`-`:9645`) | the string itself if nothing is cut | always new | borrowed (release plan); new in the seed's rule |
| `rt_string_to_upper`, `_to_lower` (`:9654`, `:9671`) | the string itself, only on failure | always new | as for trim |
| `rt_string_repeat` (`:9694`) | the string itself for one repeat or an empty text | the same for one repeat | no rule found |
| `rt_string_replace` (`common/baremetal_text_replace.h`) | the string itself without a match | the same | new in the seed's rule |
| `rt_string_split` (`:9449`) | a new array that holds the string itself if the separator is longer | not compared | borrowed |
| `rt_string_new` with length 0 | one shared empty text | shared, marked "never free" | new |
| `rt_for_iterable` (`:1118`) | the collection itself | the same for arrays | no rule found |
| `rt_enum_payload` (`:13961`), `rt_unwrap_or_self` (`:19335`), `rt_unwrap_or_trap` | a part of the argument, or itself | the same | a part, not new |
| `rt_array_copy` (`:10210`) | the argument if it is no array | the same | no rule found |
| `rt_push`, `rt_clear`, `rt_sort`, `rt_array_sort`, `rt_map_set`, `rt_map_clear` | the changed collection | the same for `rt_sort`; others not compared | no rule found |
| `rt_clone` (`:9292`), `rt_freeze` (`:9311`), `rt_value_clone`, `rt_shared_clone` (`rt_extras.c:199`, `:903`) | the argument for what they do not copy | not compared | no rule found |

The seed's rule (`array_move.rs`, `is_fresh_text_method_name`) is active only
in its JIT, which does not run in the kernel.

What has to change before `rt_string_free` frees anything:

- `trim`, `trim_start`, `trim_end`, `to_upper`, `to_lower`: always make a new
  text, as the host does.
- The empty text of `rt_string_new`: needs a mark that refuses a release.
- `rt_value_to_string`: `switch_operators_calls.spl:3205` of the compiler marks
  its result new when an `any` value is printed, and frees it (`:3302`). If the
  value is a text, that would be the caller's text. The host may have the same
  mistake; this was read, not tried.
- `rt_string_replace`, `rt_string_repeat`: the same as on the host today. Copy,
  or the compiler must never count them as new.

## How to prove it

- Fill a block with a pattern on release, in a test build. A stale reader then
  fails at once instead of now and then. Run the ssh, ftp and sso images on it.
- Repeat one request 10,000 times in a booted kernel: the used size of the heap
  (`_heap_off`) must stop growing after the first requests.
- One test for each release function: release twice, release a literal, release
  the middle of a block.

The other architectures come later: arm64 can use the same heap header instead
of its own lists. riscv64, arm32 and x86_32 need it before any release can work.

## The older copies in the top-level `arch/`

**Update:** a88ebf0 (on main in c4b122b) removed the sources in
`arch/x86_64/boot` that nothing builds, among them `baremetal_stubs.c`. The
x86_64 rows below describe 994e389. The copies for the other architectures are
still there.

The kernels built by `scripts/qemu/x86_64_image.shs` use
`examples/simple_os/arch`. The top-level `arch/` holds older copies of the same
runtimes. **They cannot simply be deleted:** `.github/workflows/release.yml`
packs `arch` into the target kit (line 678) and requires
`arch/x86_64/entry.spl` and `linker.ld`, the README builds from them, and fixes
still land in both trees. So the kit ships the older runtimes. Whether a kernel
builds from the kit was not tried.

| File | Lines, against `examples/simple_os/arch` |
|---|---|
| `arch/x86_64/boot/baremetal_stubs.c` | 15354, 19403 |
| `arch/x86_64/boot/rt_extras.c` | 3990, 1665 |
| `arch/x86_64/boot/primitives.c` | 1077, 928 |
| `arch/x86_64/boot/type_stubs.c` | 12897, 11014 |
| `arch/x86_64/boot/auto_stubs.c` | 4033, 4042 |
| `arch/x86_64/boot/collections.c`, `hashmap.c` | same length, different text |
| `arch/x86_64/boot/curve25519_ring_helper.c` | 363, 243 |
| `arch/x86_64/boot/ed25519_verify_helper.c` | 124, 133 |
| `arch/arm64/boot/baremetal_stubs.c` | 3488, 9662 |
| `arch/riscv64/boot/baremetal_stubs.c` | 1806, 2895 |
| `arch/riscv64/boot/ghdl_boot_info_runtime.c` | 468, 558 |
| `arch/riscv32/boot/baremetal_stubs.c` | 628, 393 |
| `arch/arm32/boot/baremetal_stubs.c` | 1906, 3598 |
| `arch/x86_32/boot/baremetal_stubs.c` | 1429, 2856 |
| `arch/common/baremetal_bump_heap.h` | 26, 134 |
| `arch/common/baremetal_runtime.h` | 127, 190 |

Proposal: fill `arch/` of the kit from `examples/simple_os/arch`, change the
README, then delete these copies. `arch/x86_64/boot/ovmf_gop_wm_efi_entry.c`
stays: it has no counterpart, and `scripts/qualify_ovmf_live_wm.shs` builds it.

## When the heap is full

`rt_heap_exhausted` prints a message and stops the CPU it runs on. On x86_64
and x86_32 it also turns interrupts off; arm and riscv only wait in a loop, so
an interrupt handler could still run there. No runtime stops the other CPUs. On
x86_64 a second CPU only halts today, so nothing goes on.
