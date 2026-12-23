# Swap and owned pages per address space

Status: OPEN, belongs to lane L30, after `program_memory` and the vmm changes of L24, L29 and L30 are on main.

Condition until then: pages of a program (`program_memory`) never register with swap. Swap looks every page up in the kernel's own page table; a program's page would be missing there, or be another page at the same address.

- Lost in September: swap out, swap in, release and page fault took the page-table root of the task. The page was detached before it was copied, a shared page was dropped by reference count, a partial release was rolled back, and a failed slot release was tried again.
- Source: ormastes/simple `88aac2ffe28^1`, `src/os/kernel/memory/`: `memory_swap_coordinator.spl`, `memory_swap_runtime.spl`, `memory_leveling_vmm.spl`, `memory_leveling_runtime.spl`, `memory_leveling_manager.spl`, `memory_owned_pages.spl`. Not `35db6bf53bf^1`: it has the older files.
- Lost twice: `2b070928a3a` (4 October) restored `memory_swap_runtime.spl`, and that was gone again before #4135.
- `vmm_active_root` and `pmm_put_page`, which that code calls, do not exist today.
- `memory_leveling_manager.spl` has newer DMA checks: merge it by line, do not copy the file.
- `test/02_integration/os/memory_swap_address_space_isolation_spec.spl` calls `swap_out_page_in_space`. No revision found defines it; the old name is `swap_out_page_in(..., address_space_root)`. The spec stays red until this is done.
