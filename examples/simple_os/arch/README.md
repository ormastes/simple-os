# SimpleOS boot files

One directory per architecture: `boot/` holds the C and assembly that a kernel starts
with, `linker.ld` its layout. `common/` and `shared/` are included by them.

## Arrays on 32-bit

arm32, x86_32 and riscv32 share one array: `common/boot/baremetal_arrays.h`.

| Offset | Field |
|---|---|
| 0 | type (2) |
| 4 | size of the header |
| 8 | length |
| 12 | capacity |
| 16 | address of the items, 8 bytes each |

The header never moves. A push into a full array allocates a new block of items; when
the heap has no room for it, the kernel prints `[PANIC] heap exhausted` and stops. The
Simple core runtimes in `kernel/arch/<arch>` read the same offsets.

**Build arm32 and x86_32 kernels with a self-hosted compiler.** The Rust seed emits
accesses to items that follow the header, so it would read wrong addresses. The linker
scripts of these two therefore refuse to link the boot runtime unless the symbol
`simpleos_compiler_is_self_hosted` exists. A build script that has checked its compiler
passes it to the linker:

    ld.lld -T arch/x86_32/linker.ld --defsym=simpleos_compiler_is_self_hosted=1 ...

`arch/x86_32/build_probe.shs` builds a small kernel that way, and
`test/01_unit/os/kernel/arch/core_runtime_32bit/run.shs` one for each architecture. Both
let the compiler make only the object (`native-build --emit-object`) and link it
themselves, because `native-build` leaves out the files in `boot/`.

**`os build` does not link a kernel for these two yet.** A self-hosted `native-build`
ignores `--linker-script` for bare i686 and arm32 without a message, and links its own
start files. The link then stops on functions that only `boot/` has, such as
`rt_port_outb` (row `native_build_i686_ignores_linker_script_2026-12-24` in
ormastes/simple). It stops there before the check of the linker script matters, also when
`SIMPLE_BAREMETAL_LINKER_SCRIPT` forces that script. `os build` already passes the symbol,
for the day when the boot files are linked: `native-build` has no option for it, so
`os build` writes `<output>.self_hosted.ld`, which sets the symbol and includes the real
script.
