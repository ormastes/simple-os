# SimpleOS: compiled code releases memory, the runtimes ignore it

Status: OPEN (P1), 2026-12-23. Analysis only, no code was changed.
Line numbers: `examples/simple_os/arch` at 994e389.

A server that runs long enough ends in "[PANIC] heap exhausted" on every
architecture. The compiler already emits the release calls. In the cached
modules of one x86_64 kernel (562 objects, entry `user_random_probe_entry.spl`,
OS a88ebf0, simple c6d86b810b9, built with the Rust seed) the relocations name:

| Function | Call sites | What x86_64 does |
|---|---|---|
| `rt_free` | 5017 | nothing |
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
| x86_64 | C `free()` joins and reuses blocks (`x86_64/boot/baremetal_stubs.c:856`, `common/simpleos_reclaim_heap.h`) | `rt_free` (`rt_extras.c:1361`), `rt_dealloc` (`baremetal_stubs.c:909`), `rt_string_free` (`:1416`), old arrays of a growing map (`:14059`) |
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
   access; `malloc` and `free` do not. Find out first whether an interrupt
   handler, a second CPU or a second task can allocate.
2. **Refuse a bad release.** `simpleos_reclaim_free` trusts the pointer. A
   second release puts a free block on the list twice. L20's branch adds
   `simpleos_reclaim_block`, which tells whether an address is a live block.
   Every release function needs that check and must do nothing if it fails.
3. **`rt_free`:** raw address from `rt_alloc`; check, then `free()`.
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
