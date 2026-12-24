# Other kernels allocate at every use of an enum variant without a payload

Status: OPEN (P2), 2026-12-24. Read in the source, not measured.

Compiled code calls `rt_enum_new` for the right side of `state == State.Closed`
each time, and nothing releases the object. The hosted runtime and, since this
change, x86_64 make one object for each type and variant. These still make a new
one (paths below `examples/simple_os/arch`):

| Kernel | Place | Today |
|---|---|---|
| arm64 | `arm64/boot/baremetal_stubs.c:2597` | shared only for `None` with tag 1; the hashed tag 2371748697 and all other variants allocate |
| riscv64 | `riscv64/boot/baremetal_runtime_core.inc.c:676`, `riscv64/boot/baremetal_stubs.c:756` | allocates, never freed |
| aarch64 (EFI) | `aarch64/boot/freestanding_runtime.c:1032` | allocates, never freed |
| arm32 | `arm32/boot/baremetal_stubs.c:773` | allocates, never freed |
| x86_32 | `x86_32/boot/baremetal_stubs.c:1912` | allocates, never freed |

Fix: move the table of `rt_enum_new` in `x86_64/boot/baremetal_stubs.c` to
`common/` and use it in each. `baremetal_rt_option_match_contract_test.shs <arch>`
already runs for arm64, arm32 and x86_32; its block for shared values runs only
for x86_64 so far.
