# x86_64: a program could stop the kernel with its trap flag

**Status:** fixed by the commit that adds this record.

A ring-3 program set the trap flag (`pushfq; or $0x100,(%rsp); popfq`) and made a
system call. `MSR_SFMASK` was 0x200, so SYSCALL cleared only the interrupt flag.
The CPU then trapped after the first instruction of the kernel's entry, in ring 0:

    [PANIC] kernel fault vector=1 rip=0x8001530 error=0x0 cr2=0x10000000 callers:

Any program could stop the machine that way. Before the kernel stopped at its
first fault, the handler stepped over it and went on, so nobody noticed.

**Fix:** SFMASK is 0x44700 (`kernel/arch/x86_64/cpu.spl`). It also clears the
direction flag (the kernel's string instructions would run backwards), nested
task and alignment check. The program gets its own flags back at SYSRETQ.

**Test:** `user-trap-flag-in-syscall` in `test/03_system/os/faults/faults.shs`.
The program now traps in ring 3 after the system call and ends with status 139.

**Still open:** programs start with IOPL 3 (`rflags` 0x3002, for example
`kernel/loader/x86_64_fs_exec_ring3.spl`), so they may use every I/O port and
switch off interrupts.
