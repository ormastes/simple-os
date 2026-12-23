# x86_64: a program linked at 0x10000000 comes back from a system call in ring 0

Status: FIXED on 2026-12-23 (was P0, security), see the last point. Seen in QEMU only, not on a board.

- Seen on 2026-12-23: the ring-3 proof linked at 0x10000000 is entered with `cs=0x2b` and prints `[ring3] cpl=0` after its first system calls. The same program at 0x40000000 prints `cpl=3`.
- Cause (read): `syscall_entry.s` decides by the return address. An address between `_kernel_start` and `_kernel_text_end` counts as kernel; the linker script does not define `_kernel_text_end`, so the range ends at the end of the whole kernel image, about 0x2a400000.
- Effect: whoever supplies the ELF chooses its address, so any program can get ring 0. Our own programs lie at 0x40000000, which protects nothing against a stranger's file.
- Wanted: the way back does not depend on an address. The loader should also refuse a program that overlaps the kernel image.
- Partly done: both ELF loaders and every page mapper now refuse a program outside 0x40000000-0x4FFFFFFF and 0x8000000000 up (`kernel/types/memory_types.spl`), so a file can no longer choose an address the entry code takes for the kernel. The check below is therefore refused by the loader and cannot turn green as written; test the entry code another way.
- Old check: `ring3_proof.shs --base 0x10000000`. The loader refuses that program now.
- Fix: the kernel has one `syscall` instruction (`rt_x86_syscall`). Only the address right behind it, `_kernel_syscall_return`, counts as ring 0. That page belongs to the kernel, so no program can run there. A missing symbol is a link error, and `scripts/qemu/x86_64_image.shs` refuses an image with a second `syscall` instruction or a different return address.
- Check: `test/03_system/os/syscall_authority/syscall_authority.shs`. Its second program runs at an address inside the kernel image, in a page the test maps by hand. Before the fix it came back in ring 0: `[PANIC] kernel fault vector=6 rip=0x2988a090`. Now it reads `cs=43` after its calls, gets `map_bar=-1` and `send_kernel=-14`.
