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
 *   1. Swaps from a program's stack to a global kernel stack (SMP-unsafe but
 *      SimpleOS is single-CPU today; per-CPU GS-base scratch can be wired in
 *      later without changing the C-side ABI). A ring-0 caller stays on its
 *      own stack: it may itself be serving a program's call on the global one.
 *   2. Adapts the SYSCALL register convention to the System V C ABI.
 *   3. Calls rt_syscall_dispatch(num, a0..a5) which returns int64_t in rax.
 *   4. Returns via SYSRETQ for ring-3 callers, or plain jmp+popfq for
 *      ring-0 callers (see "Ring-0-safe return" below).
 *
 * Ring-0-safe return:
 *   Kernel-internal code issues `syscall` from ring 0 (e.g. desktop_e2e's
 *   launcher path → posix_spawn → syscall(13, ...)). Hardware does not
 *   record the caller's CPL. All of that code goes through the one `syscall`
 *   instruction of rt_x86_syscall (baremetal_stubs.c), so a caller is ring 0
 *   exactly when it returns to _kernel_syscall_return, the label behind it.
 *   That byte is kernel code, which no program can map. Ring-0 callers return
 *   via `jmp *%rcx`; every other caller gets `sysretq`, i.e. CPL 3.
 *
 *   Until 2026-12-23 any address inside the kernel image counted as ring 0,
 *   and a program linked there came back from its first call in ring 0.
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
 *   _kernel_syscall_return        - behind the kernel's `syscall` instruction
 *                                   (baremetal_stubs.c); not weak, so a kernel
 *                                   without it does not link
 */

    .section .text
    .globl kernel_syscall_entry_asm
    .type kernel_syscall_entry_asm, @function
    .align 16
kernel_syscall_entry_asm:
    /* Only a ring-0 caller keeps its stack ("Ring-0-safe return" above); it is
     * built without a red zone. All that belongs to this call goes on the
     * stack, because the dispatcher may come back here before it returns. */
    movq    %rsp, _kernel_syscall_scratch_rsp(%rip)
    cmpq    $_kernel_syscall_return, %rcx
    je      .Lkse_on_stack
    movq    _kernel_syscall_stack_top(%rip), %rsp
.Lkse_on_stack:
    andq    $-16, %rsp
    pushq   _kernel_syscall_scratch_rsp(%rip)
    pushq   _kernel_syscall_caller_rip(%rip)    /* the call this one is in */
    /* Publish the caller RIP for the duration of the dispatch so the kernel
     * can tell a ring-0 caller (in-kernel desktop shell/WM) from a ring-3
     * one when it copies a name buffer (rt_x86_syscall_caller_is_kernel).
     * The previous one is put back after the dispatcher returns. */
    movq    %rcx, _kernel_syscall_caller_rip(%rip)

    /* Preserve SYSRET state and call the scalar C dispatcher:
     *   rt_syscall_dispatch(num, a0, a1, a2, a3, a4, a5)
     * Hardware gives us:
     *   rax=num, rdi=a0, rsi=a1, rdx=a2, r10=a3, r8=a4, r9=a5
     * System V C wants:
     *   rdi=num, rsi=a0, rdx=a1, rcx=a2, r8=a3, r9=a4, stack=a5
     */
    pushq   %rcx            /* caller RIP */
    pushq   %r11            /* caller RFLAGS */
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
    popq    %r11            /* restore caller RFLAGS */
    popq    %rcx            /* restore caller RIP */
    popq    _kernel_syscall_caller_rip(%rip)

    /* sysretq (ring-3 caller) or plain jmp (ring-0 caller): see "Ring-0-safe
     * return" above. rax holds the dispatcher return value and must be
     * preserved through both paths. */
    cmpq    $_kernel_syscall_return, %rcx
    jne     .Lkse_ring3_return

    /* Ring-0 return: restore RFLAGS from r11, restore the caller's RSP,
     * and jump to the saved RIP. Keeps CPL=0; sysretq would forcibly
     * transition to CPL=3 into a kernel-text address and crash.
     *
     * popfq on a value pushed from r11 is safe — the kernel's SFMASK
     * cleared IF before entry, but the caller's saved r11 has the
     * original IF bit. */
    pushq   %r11
    popfq
    popq    %rsp
    jmpq    *%rcx

.Lkse_ring3_return:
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

    .align 8
    .globl _kernel_syscall_caller_rip
_kernel_syscall_caller_rip:
    .skip 8

    .section .data
    .align 8
    .globl _kernel_syscall_stack_top
_kernel_syscall_stack_top:
    .quad _kernel_syscall_stack_end

    .section .note.GNU-stack,"",@progbits
