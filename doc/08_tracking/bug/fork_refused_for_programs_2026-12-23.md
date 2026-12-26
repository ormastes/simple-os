# fork (call 57) is refused for programs with -95

Date: 2026-12-23
Status: open; the refusal goes only with the pull request that finishes fork,
including the end of a forked child.

Refused for RV32 in `kernel/arch/riscv32/trap_runtime_v1.spl`, the only path on which
a program reaches fork on this branch. On x86_64 the boot layer answers -38 to call 57
of every program. When all calls of programs pass the list `_refused_for_programs` in
`kernel/ipc/syscall.spl`, that list replaces this line.

Why, all found by reading `sched_clone_task_impl` and `vmm_cow_clone_pages`:

- the clone takes 2 MiB pages of the kernel for page tables and clears bits in kernel
  memory;
- parent and child share all tables below the top one, and both free them;
- no page fault handler answers the first write after a fork;
- the clone knows page tables of x86_64 only;
- when a child ends, nobody waits for it: on x86_64 that stops the kernel or returns
  to the launch of the parent.
