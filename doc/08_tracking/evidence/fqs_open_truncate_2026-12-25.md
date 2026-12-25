# Open with truncate, and the memory areas of a program, 2026-12-25

Host: aarch64 Linux. Tested commit: ad9a7d6b3abf875094c4b60fb13283031b0fb709. Specs ran in the interpreter of the Rust
seed of ormastes/simple 25680dca932 (sha256 c0c02d58fbd3…). The x86_64 kernel is built by the same seed
and boots from UEFI firmware (OVMF) in QEMU without hardware acceleration. No board.

| What | Command | Result |
|---|---|---|
| mmap, munmap and brk calls | `syscall_mmap` spec | 17/17 |
| shared mappings | `vmm_shared_mmap` spec | 46/46 |
| memory areas, copy on write | `vmm_vma`, `vmm_cow` specs | 18/18, 18/18 |
| flags of open, on a FAT32 disk in memory | `syscall_file_open_flag_honesty` spec | 7/7 |
| execve | `execve` spec | 8/8 |
| arm64, C kernel through UEFI | `arm64_open_truncate` spec | 1/1 (2 checks) |
| x86_64, a program that runs in user mode | `working_directory.shs` | PASS: 11 answers |

The x86_64 program opens a file with truncate, sees size 0, writes to it, and gets an error for a taken
mmap range. It does not call execve and does not use the memory that mmap gives: that still does not
work (simpleos_brk_mmap_reserve_only_x86_64_2026-12-24, open).

After the merge with main (#264, one munmap) the specs ran again at 74b0a7142a04162c75e8bad7334c7c4085a1477c:
`syscall_mmap` 17/17, `vmm_munmap` 6/6, `vmm_shared_mmap` 46/46, `vmm_vma` 18/18, `vmm_cow` 18/18,
`syscall_file_open_flag_honesty` 7/7, `execve` 8/8.
The x86_64 boot of `open_truncate` ran again on UEFI firmware in QEMU after the merge: 11 of 11 answers.
