# x86_64: a program could stop the kernel with its trap flag

**Status:** fixed by the commit that adds this record.

A ring-3 program set the trap flag (`pushfq; or $0x100,(%rsp); popfq`) and made a
system call. `MSR_SFMASK` was 0x200, so SYSCALL cleared only the interrupt flag.
The CPU then trapped after the first instruction of the kernel's entry, in ring 0:

    [PANIC] kernel fault vector=1 rip=0x8001530 error=0x0 cr2=0x10000000 callers:

Any program could stop the machine that way. Before the kernel stopped at its
first fault, the handler stepped over it and went on, so nobody noticed.

**Fix:** SFMASK is 0x47700 (`rt_x86_install_syscall_entry_raw` in
`examples/simple_os/arch/x86_64/boot/baremetal_stubs.c`). It also clears the
direction flag (the kernel's string instructions would run backwards), IOPL,
nested task and alignment check. The program gets its own flags back at SYSRETQ.

**Test:** `user-trap-flag-in-syscall` in `test/03_system/os/faults/faults.shs`.
The program now traps in ring 3 after the system call and ends with status 139.

**I/O ports:** programs started with IOPL 3 (`rflags` 0x3002), so they could use
every port and switch off interrupts. `enter_user_first.s` now takes IOPL and the
other system flags out of any start value (`user-cli`, `user-port`).
