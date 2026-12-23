# arm64: a system call could read kernel memory for a program; mmap had no end

Status: FIXED in the commit of this record. Place: `examples/simple_os/arch/arm64/boot/baremetal_stubs.c`.

- `rt_copy_user_byte` looked an address up in the program's page tables without asking whether the program may read the page. The kernel's own pages are in those tables. A program could pass the address of a kernel page, and the call (`kernel/ipc/syscall_ipc.spl`, `syscall_process.spl`) read it for the program; sending it as a message to a port of its own gave the program the bytes. It now asks `arm64_user_translate_checked`, as `rt_arm64_user_copyin` does. A refused address reads as 0, because the function has no way to report an error.
- `arm64_user_mmap` had no upper limit. Reading the code, it stopped short of the kernel at 0x40000000 only because the 1 MiB for page tables ran out first. It now answers -12 beyond 0x40000000, before it takes any page.
- Its first address was 0 when a program was not started by the ELF loader, so mmap replaced the program's own low pages. It is now 0x20000000 from the start.
- Check: `scripts/check/check-arm64-kernel-pages.shs`, four checks in each of the two memory layouts.

Open:

- A program linked above 0x20000000 would have its own pages replaced by mmap.
- riscv64 and x86_64 leave the check to the caller of `rt_copy_user_byte`. The send call did not check: a boot of main c71b5964 on x86_64 showed that a program could send kernel memory. That is repaired in #141 (d60358f8). Four calls without a check of their own are left: `syscall_process.spl` 769, 802 and 818 and `syscall_spm.spl` 460; the follow-up is 277886e7.
