<p align="center"><img src="https://raw.githubusercontent.com/ormastes/simple/release/1.0.0/assets/brand/simple-iceman.svg" width="72" alt="Simple"></p>

# SimpleOS

A multi-architecture microkernel operating system written in the [Simple language](https://github.com/ormastes/simple).

> Part of the [Simple](https://github.com/ormastes/simple) ecosystem ([simply](https://github.com/ormastes/simply)).

## Status

Under active development; QEMU is the development harness. Package manifest: `package.sdn` (`simple-os` 0.1.1).

Targets: x86_64 (QEMU q35), AArch64 (QEMU virt), RISC-V 64 (QEMU virt + OpenSBI), RISC-V 32 (QEMU virt + OpenSBI, requires the LLVM backend).

Features: capability-based microkernel, desktop GUI (compositor, window manager, GUI apps), PS/2 keyboard and mouse, framebuffer graphics (ramfb, VBE, Limine), multiple boot paths (Multiboot, OpenSBI, direct ELF).

## Requirements

- The Simple compiler (`simple`, from [ormastes/simple](https://github.com/ormastes/simple))
- Clang and LLD
- QEMU system emulators

## Quick start

```sh
# Build an x86_64 kernel and start it in QEMU on UEFI firmware
IMAGE=scripts/qemu/x86_64_image.shs
sh $IMAGE build --simple <checkout of ormastes/simple> --compiler <simple> \
  --entry launched_program_probe_entry.spl --out build/x86_64
sh $IMAGE boot --out build/x86_64 --wait '[launched] all done' --seconds 300
sh $IMAGE stop --out build/x86_64
```

`--entry` takes any kernel entry of `examples/simple_os/arch/x86_64`. The serial output is in `build/x86_64/serial.log`.

The desktop is checked on firmware with `sh scripts/qualify_ovmf_live_wm.shs`; it needs `OVMF_CODE_4M.fd`, `qemu-system-x86_64`, clang, `lld-link` and `objcopy`.

## Layout

| Path | Contents |
|---|---|
| `kernel/` | Microkernel: boot, memory, scheduler, IPC, interrupts |
| `examples/simple_os/arch/` | Per-architecture boot entries and linker scripts |
| `drivers/` | Framebuffer, input, PCI, virtio and other drivers |
| `compositor/`, `desktop/`, `gui/` | Compositor, desktop shell, UI |
| `apps/` | GUI and command-line applications |
| `services/` | System services (VFS, FAT32, init) |
| `lib/`, `sdk/` | Vendored library subset; SDK for app development |
| `port/`, `tools/` | Porting infrastructure (LLVM, Rust, GUI apps); build and test tools |
| `test/` | Unit, integration and system tests |
| `doc/` | Research, plans, architecture, design and guides |

See `EVIDENCE_SHOWCASE.md` for captured boot and rendering evidence.

## Testing

Tests live under `test/01_unit`, `test/02_integration` and `test/03_system`; they expect the folder layout of
`ormastes/simple`. Build that layout next to a checkout of it, then run a spec there:

```sh
sh scripts/test/test_layout.shs --simple <ormastes/simple checkout> --out <dir>
cd <dir>/run && simple test test/01_unit/os/...
```

`scripts/check/check-test-paths.shs --simple <checkout>` checks that every repository path a test names exists.

CI boots no kernel. Before a change of the x86_64 boot code, the system call entry or the way programs start
lands, run these by hand. Each boots a kernel in QEMU on UEFI firmware:

```sh
sh test/03_system/os/program_attacks/program_attacks.shs <ormastes/simple checkout> <simple executable>
sh test/03_system/os/syscall_authority/syscall_authority.shs <ormastes/simple checkout> <simple executable>
sh scripts/check/check-simpleos-x86_64-nested-system-call.shs <ormastes/simple checkout>
```

## Userland development

See the [userland and library completion plan](doc/03_plan/os/simpleos_userland_and_library_completion_plan.md) and its [architecture](doc/04_architecture/simpleos_userland_library_architecture.md) for Ubuntu and common-tool coverage, implementation order, and installed qualification.

## License

Apache-2.0; see [LICENSE](LICENSE).
