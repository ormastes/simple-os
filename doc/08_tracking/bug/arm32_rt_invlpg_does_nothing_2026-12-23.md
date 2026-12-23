# arm32: rt_invlpg does nothing

Status: OPEN.

- `rt_invlpg` in `examples/simple_os/arch/arm32/boot/baremetal_stubs.c` and in `arch/arm32/boot/baremetal_stubs.c` is a stub that ignores the address. `_vmm_invalidate_tlb` in `kernel/memory/vmm_core.spl` calls it on arm32.
- arm32 does use page tables for programs. That code (`arm32_user_transition_v13.c`) invalidates by itself, and no arm32 file calls the shared path (read 2026-12-23). So no old mapping is known to stay in use today.
- The first arm32 caller of `vmm_map_page` or `vmm_unmap_page` would leave old entries in use.
- Wanted: write back the entry, invalidate the address for all address spaces (TLBIMVAA, the inner shareable form where the CPU has it), then `dsb` and `isb`. Before that, check that the shared code writes arm32 page entries at all.
- Check: move a mapped page to another frame, as `PROBE_MOVE` does for arm64.
- `arch/arm64/boot/baremetal_stubs.c`, an older copy of the arm64 file, has the same empty stub. No build that uses it was found (2026-12-23); delete the copy or repair it.
