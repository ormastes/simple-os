# Page mappers call private address rules of another directory

Status: fixed in source, open until the specs below pass with a self-hosted
compiler.

`vmm_map_page` calls `x86_kernel_root_map_refused` of `types/memory_types.spl`.
The function was private. The interpreter refuses such a call ("private fn ...
is not visible"), so every interpreted spec that maps a page ended there. Kernel
images are not affected: native builds link the call.

- `372890d` made the rules in `memory_types.spl` and `x86_user_window_blocked`
  public. It left `x86_user_window_safe`, which the ring-3 loader imports.
- This change makes `x86_user_window_safe` public and adds the specs.

Specs, in `test/01_unit/os/kernel/memory/`: `vmm_mapper_address_rules_repro_spec.spl`
and `memory_rule_visibility_prevention_spec.spl`.

Now visible behind this error: in ormastes/simple (release/1.0.0),
`test/02_integration/os/memory_leveling_vmm_effects_spec.spl` and
`test/02_integration/os/memory_swap_fault_spec.spl` get past the private call
and stop at "called unwrap on None". Cause not known. Eight of the 28 memory
specs run there do not finish in 420 s.
