# Some SimpleOS kernel runtimes lack text functions that native code calls

Status: open. Found by review of the FAT32 name fixes; confirmed by searching
the sources. No failure has been seen in a running kernel.

`text.len()` counts characters and can compile to `rt_string_char_count`.
Slices and `byte_at` use `rt_slice_text_bytes` and `rt_string_byte_at`.

| Runtime | Missing |
|---|---|
| `examples/09_embedded/simple_os/arch/x86_64/boot/baremetal_stubs.c` | `rt_string_char_count` |
| `src/os/kernel/arch/riscv64/boot/freestanding_runtime.c` | `rt_string_char_count`, `rt_slice_text_bytes`, `rt_string_byte_at` |

The Rust seed's Cranelift backend counts bytes and does not need
`rt_string_char_count`. A kernel built with the pure-Simple compiler does. If a
missing symbol is replaced by a stub that returns 0, every FAT32 path splits
wrongly and files cannot be opened.

Fix: define the functions as the arm64 runtime does, and make the link fail on
a missing `rt_*` symbol instead of using a stub.
