/*
 * syscall_entry.s — SimpleOS x86_64 SYSCALL kernel trampoline.
 *
 * Hardware state on SYSCALL entry:
 *   rcx = caller RIP (saved by hardware)
 *   r11 = caller RFLAGS (saved by hardware)
 *   rax = syscall number
 *   rdi, rsi, rdx, r10, r8, r9 = syscall args 0..5
 *     (NOTE: SYSCALL uses r10 instead of rcx for arg3 because rcx holds
 *      the saved caller RIP.)
 *   CS loaded from MSR_STAR[47:32]  (kernel CS)
 *   SS loaded from MSR_STAR[47:32]+8
 *   IF cleared via MSR_SFMASK
 *
 * This trampoline is the C-callable bridge from the SYSCALL instruction
 * to the Simple-side kernel syscall dispatcher. It:
 *
 *   1. Swaps to a global kernel stack (SMP-unsafe but SimpleOS is single-
 *      CPU today; per-CPU GS-base scratch can be wired in later without
 *      changing the C-side ABI).
 *   2. Adapts the SYSCALL register convention to the System V C ABI.
 *   3. Calls rt_syscall_dispatch(num, a0..a5) which returns int64_t in rax.
 *   4. Returns via SYSRETQ, always: only ring 3 comes here.
 *
 * Kernel code calls the dispatcher through rt_x86_syscall (baremetal_stubs.c)
 * and never executes SYSCALL. So nothing has to be guessed from the caller's
 * address, and a program that such a call starts has this stack for itself. A
 * kernel call during a program's call is part of that call and lies on this stack
 * above it. A program cannot be started from there (enter_user_first.s).
 *
 * Symbols exported:
 *   kernel_syscall_entry_asm      - the trampoline itself (goes in LSTAR)
 *   get_kernel_syscall_entry_addr - C-callable helper returning the
 *                                   address of the trampoline
 *
 * Symbols referenced:
 *   rt_syscall_dispatch           - C-side scalar dispatcher
 *                                   (baremetal_stubs.c)
 *   _kernel_syscall_stack_top     - top of the global kernel stack
 *   _kernel_syscall_scratch_rsp   - holds caller rsp until it is on the stack
 *   _kernel_syscall_from_kernel   - 1 while kernel code is the caller
 *                                   (baremetal_stubs.c)
 *   _clean_fpu_state              - crt0.s
 */

    .section .text
    .globl kernel_syscall_entry_asm
    .type kernel_syscall_entry_asm, @function
    .align 16
kernel_syscall_entry_asm:
    /* Save caller rsp and switch to the global kernel syscall stack.
     * Using a global stack is safe on single-CPU SimpleOS. When SMP
     * lands, replace with per-CPU GS-base scratch (see comment at top). */
    movq    %rsp, _kernel_syscall_scratch_rsp(%rip)
    movq    _kernel_syscall_stack_top(%rip), %rsp
    /* A program may run inside a kernel call that waits for it. */
    movq    $0, _kernel_syscall_from_kernel(%rip)

    /* Preserve SYSRET state and call the scalar C dispatcher:
     *   rt_syscall_dispatch(num, a0, a1, a2, a3, a4, a5)
     * Hardware gives us:
     *   rax=num, rdi=a0, rsi=a1, rdx=a2, r10=a3, r8=a4, r9=a5
     * System V C wants:
     *   rdi=num, rsi=a0, rdx=a1, rcx=a2, r8=a3, r9=a4, stack=a5
     */
    pushq   _kernel_syscall_scratch_rsp(%rip)
    /* What a paused program needs back and the C code would keep to itself. */
    movq    %rcx, _syscall_user_regs+0(%rip)
    movq    %r11, _syscall_user_regs+8(%rip)
    movq    %rbx, _syscall_user_regs+16(%rip)
    movq    %rbp, _syscall_user_regs+24(%rip)
    movq    %r12, _syscall_user_regs+32(%rip)
    movq    %r13, _syscall_user_regs+40(%rip)
    movq    %r14, _syscall_user_regs+48(%rip)
    movq    %r15, _syscall_user_regs+56(%rip)
    pushq   %rcx            /* caller RIP */
    pushq   %r11            /* caller RFLAGS */
    /* The floating point registers and settings belong to the program. */
    subq    $520, %rsp      /* 512 bytes at a multiple of 16 */
    fxsave  (%rsp)
    movq    %rsp, _syscall_user_fpu(%rip)
    fxrstor _clean_fpu_state(%rip)
    subq    $8, %rsp        /* keep 16-byte alignment with one stack arg */
    pushq   %r9             /* C arg6: a5 */
    movq    %r8, %r9        /* C arg5: a4 */
    movq    %r10, %r8       /* C arg4: a3 */
    movq    %rdx, %rcx      /* C arg3: a2 */
    movq    %rsi, %rdx      /* C arg2: a1 */
    movq    %rdi, %rsi      /* C arg1: a0 */
    movq    %rax, %rdi      /* C arg0: syscall number */
    call    rt_syscall_dispatch
    /* rax now holds the int64_t return value from the dispatcher. */

    addq    $16, %rsp       /* discard a5 and alignment pad */
    fxrstor (%rsp)
    addq    $520, %rsp
    popq    %r11            /* restore caller RFLAGS */
    popq    %rcx            /* restore caller RIP */

    /* Standard ring-3 return path: hardware restores CS/SS from STAR,
     * RFLAGS from r11, RIP from rcx. With an rcx that is not canonical sysretq
     * faults in ring 0 on Intel CPUs, so a program that has one goes on at 0,
     * where nothing is mapped for it: it faults in ring 3 and ends. An iretq
     * would raise that fault in the kernel too. */
    movq    %rcx, %rdx
    shrq    $47, %rdx
    jz      .Lkse_canonical
    xorl    %ecx, %ecx
.Lkse_canonical:
    /* The program must not see values of the kernel. */
    xorl    %edx, %edx
    xorl    %esi, %esi
    xorl    %edi, %edi
    xorl    %r8d, %r8d
    xorl    %r9d, %r9d
    xorl    %r10d, %r10d
    popq    %rsp
    sysretq
    .size kernel_syscall_entry_asm, . - kernel_syscall_entry_asm

/* C-callable helper so Simple code can fetch the trampoline address
 * without needing raw symbol-to-u64 coercion. */
    .globl get_kernel_syscall_entry_addr
    .type get_kernel_syscall_entry_addr, @function
    .align 16
get_kernel_syscall_entry_addr:
    leaq    kernel_syscall_entry_asm(%rip), %rax
    ret
    .size get_kernel_syscall_entry_addr, . - get_kernel_syscall_entry_addr

/* Global kernel syscall stack (64 KiB: the kernel's own calls during a
 * program's call lie on it too). SMP-unsafe but single-CPU SimpleOS.
 * _kernel_syscall_stack_top (in .data) points at the high end. */
    .section .bss
    .align 16
    .globl _kernel_syscall_stack_base
_kernel_syscall_stack_base:
    .skip 65536
    .globl _kernel_syscall_stack_end
_kernel_syscall_stack_end:

    .align 8
    .globl _kernel_syscall_scratch_rsp
_kernel_syscall_scratch_rsp:
    .skip 8

    .globl _syscall_user_regs
_syscall_user_regs:         /* rip, rflags, rbx, rbp, r12, r13, r14, r15 */
    .skip 64
    .globl _syscall_user_fpu
_syscall_user_fpu:          /* the FXSAVE area of the call, on its stack */
    .skip 8

    .section .data
    .align 8
    .globl _kernel_syscall_stack_top
_kernel_syscall_stack_top:
    .quad _kernel_syscall_stack_end

    .section .note.GNU-stack,"",@progbits
