/*
 * enter_user_first.s — SimpleOS x86_64 first-dispatch ring-3 entry helper.
 *
 * FR-SOS-024 Phase 3. Called by the kernel after `create_user_task` builds a
 * user-mode TCB and its address space. Swaps to the per-task PML4 and iretq's
 * into the user's entry point at CPL 3.
 *
 * C-ABI signature (extern fn from Simple), 6 arguments in Sys V AMD64 order:
 *
 *   void rt_x86_enter_user_first(
 *       uint64_t rip,       // rdi
 *       uint64_t rsp,       // rsi
 *       uint64_t cs,        // rdx  (must have RPL=3 for ring-3 target)
 *       uint64_t ss,        // rcx  (must have RPL=3)
 *       uint64_t rflags,    // r8   (IOPL and other system bits are dropped)
 *       uint64_t cr3_phys)  // r9
 *
 * All user GPRs are zeroed before the iretq — the user task's entry
 * convention (SysV AMD64 for _start) reads argc/argv/envp from the stack
 * top (`rsp` points at argc).
 *
 * Caveats (MVP):
 *   - Syscalls from CPL 3 go through the LSTAR trampoline, which swaps to
 *     `_kernel_syscall_stack_top` directly. Faults from CPL 3 use TSS.RSP0,
 *     loaded here through rt_x86_tss_init.
 *   - Returns when the program has ended (rt_x86_ring3_resume), or at once with
 *     the status -16 when a program's system call is the caller. If the user calls exit (syscall 0) the baremetal
 *     dispatcher exits QEMU via isa-debug-exit.
 *   - Assumes cr3_phys maps the kernel image at its HHDM/identity range,
 *     which `create_user_address_space()` already arranges.
 */

    .section .text
/* int64_t rt_x86_on_syscall_stack(void) — 1 when the caller stands on the system
 * call stack, that is inside the system call of a program. Changes only rax. */
    .globl rt_x86_on_syscall_stack
    .type rt_x86_on_syscall_stack, @function
    .align 16
rt_x86_on_syscall_stack:
    pushq   %rcx
    leaq    16(%rsp), %rcx          /* rsp of the caller */
    leaq    _kernel_syscall_stack_base(%rip), %rax
    cmpq    %rax, %rcx
    jb      .Lother_stack
    leaq    _kernel_syscall_stack_end(%rip), %rax
    cmpq    %rax, %rcx
    jae     .Lother_stack
    popq    %rcx
    movl    $1, %eax
    ret
.Lother_stack:
    popq    %rcx
    xorl    %eax, %eax
    ret
    .size rt_x86_on_syscall_stack, . - rt_x86_on_syscall_stack

    .globl rt_x86_enter_user_first
    .type rt_x86_enter_user_first, @function
    .align 16
rt_x86_enter_user_first:
    /* Not from a program's own system call: that call waits on the one system
     * call stack, and the first call of the new program would overwrite it. The
     * caller gets the status -16 (EBUSY) and no program has run. */
    call    rt_x86_on_syscall_stack
    testl   %eax, %eax
    jz      .Lenter_allowed
    movq    $-16, _ring3_exit_rc(%rip)
    ret
.Lenter_allowed:
    /* A fault from ring 3 needs TSS.RSP0. Loaded here, before any state is
     * saved, so no launcher can forget it (idempotent, cannot fail). */
    pushq   %rdi
    pushq   %rsi
    pushq   %rdx
    pushq   %rcx
    pushq   %r8
    pushq   %r9
    subq    $8, %rsp                /* 16-byte alignment for the call */
    call    rt_x86_tss_init
    addq    $8, %rsp
    popq    %r9
    popq    %r8
    popq    %rcx
    popq    %rdx
    popq    %rsi
    popq    %rdi

    /* The one place that decides which flags ring 3 starts with: arithmetic,
     * direction and IF pass, everything else is dropped. Above all IOPL: no
     * launcher can hand out I/O ports or cli/sti. NT would fault the iretq. */
    andl    $0xED5, %r8d
    orl     $2, %r8d

    /* Stash CR3 into a callee-saved register before any stack push so the
     * stack writes happen before we swap address spaces. The pushes below
     * write to the kernel stack, which must still be mapped after cr3 load
     * (and it is — create_user_address_space copies the kernel mappings). */
    movq    %r9, %rax               /* cr3 */

    /* Establish the exit savepoint (2026-09-24). Only the CONSUMER of this
     * mechanism (rt_x86_ring3_resume, below) existed in this file — nothing
     * ever filled _ring3_resume_buf or set _ring3_resume_valid, so the
     * ring-3 program's exit(2) syscall had nowhere to longjmp and the kernel
     * fell off the user stack into garbage. Save the kernel context here,
     * BEFORE any push: [rsp] is exactly the return address into
     * arch_x86_64_enter_user_task, and cr3 is still the kernel's. On exit,
     * rt_x86_ring3_resume restores all of these and rets — so this function
     * "returns" with the exit status in _ring3_exit_rc. */
    movq    %rbx, _ring3_resume_buf+0(%rip)
    movq    %rbp, _ring3_resume_buf+8(%rip)
    movq    %r12, _ring3_resume_buf+16(%rip)
    movq    %r13, _ring3_resume_buf+24(%rip)
    movq    %r14, _ring3_resume_buf+32(%rip)
    movq    %r15, _ring3_resume_buf+40(%rip)
    movq    %rsp, _ring3_resume_buf+48(%rip)
    pushq   %rax
    movq    %cr3, %rax
    movq    %rax, _ring3_resume_buf+56(%rip)   /* kernel cr3, not the user's */
    /* If a kernel call waits for the program, the mark of that call. It is 0
     * while the program runs. */
    movq    _kernel_syscall_from_kernel(%rip), %rax
    movq    %rax, _ring3_resume_from_kernel(%rip)
    movq    $0, _kernel_syscall_from_kernel(%rip)
    popq    %rax
    movq    $1, _ring3_resume_valid(%rip)

    /* Fault-only IRET receipt.  Capture the unmodified ABI arguments before
     * the diagnostic UART writes and before the frame is built, so an IRET
     * #GP can distinguish an invalid supplied frame from descriptor state.
     * These are kernel-private BSS words in the cloned PML4[0] mapping. */
    movq    %rdi, _ring3_iret_rip(%rip)
    movq    %rsi, _ring3_iret_rsp(%rip)
    movq    %rdx, _ring3_iret_cs(%rip)
    movq    %rcx, _ring3_iret_ss(%rip)
    movq    %r8,  _ring3_iret_rflags(%rip)

    /* One line per start of a program, not per turn. */
    cmpq    $0, _ring3_enter_regs(%rip)
    jne     .Lenter_frame
    /* Diagnostic-only boundary receipts. Preserve the cached CR3 and user
     * CS around the first UART write: this code runs before the iret frame is
     * built and must not mutate either value consumed below. */
    pushq   %rax
    pushq   %rdx
    movw    $0x3f8, %dx
    movb    $'A', %al
    outb    %al, %dx
    popq    %rdx
    popq    %rax
.Lenter_frame:

    /* Build the iret frame on the current (kernel) stack.
     * Hardware pops in order RIP, CS, RFLAGS, RSP, SS — so we push SS first. */
    pushq   %rcx                    /* SS   (arg4) */
    pushq   %rsi                    /* RSP  (arg2) */
    pushq   %r8                     /* RFLAGS (arg5) */
    pushq   %rdx                    /* CS   (arg3) */
    pushq   %rdi                    /* RIP  (arg1) */

    /* Swap to the user address space. Kernel is mapped in the user PML4
     * (clone of kernel range), so execution continues past this. */
    movq    %rax, %cr3
    cmpq    $0, _ring3_enter_regs(%rip)
    jne     .Lenter_registers

    /* B proves the new CR3 accepted and still maps kernel serial code. */
    movw    $0x3f8, %dx
    movb    $'B', %al
    outb    %al, %dx

.Lenter_registers:
    /* Zero the registers so the user starts with a clean register file. */
    fxrstor _clean_fpu_state(%rip)
    xorl    %eax, %eax
    xorl    %ebx, %ebx
    xorl    %ecx, %ecx
    xorl    %edx, %edx
    xorl    %esi, %esi
    xorl    %edi, %edi
    xorl    %ebp, %ebp
    xorl    %r8d,  %r8d
    xorl    %r9d,  %r9d
    xorl    %r10d, %r10d
    xorl    %r11d, %r11d
    xorl    %r12d, %r12d
    xorl    %r13d, %r13d
    xorl    %r14d, %r14d
    xorl    %r15d, %r15d

    /* A paused program goes on with its own registers instead. The pointer is
     * good for one entry. Its call answers 0; the registers that a call may
     * change stay 0. */
    movq    _ring3_enter_regs(%rip), %rax
    testq   %rax, %rax
    jz      .Lenter_clean
    movq    $0, _ring3_enter_regs(%rip)
    fxrstor (%rax)
    movq    512+16(%rax), %rbx
    movq    512+24(%rax), %rbp
    movq    512+32(%rax), %r12
    movq    512+40(%rax), %r13
    movq    512+48(%rax), %r14
    movq    512+56(%rax), %r15
    xorl    %eax, %eax
    iretq
.Lenter_clean:
    /* C is immediately before the hardware CPL transition. It uses eax and edx, so
     * they are zeroed again: the program starts with every register 0. */
    movw    $0x3f8, %dx
    movb    $'C', %al
    outb    %al, %dx
    xorl    %eax, %eax
    xorl    %edx, %edx
    iretq
    .size rt_x86_enter_user_first, . - rt_x86_enter_user_first

/* --------------------------------------------------------------------------
 * rt_x86_ring3_resume(int64_t rc)  [rdi = rc]  — longjmp counterpart.
 *
 * Called from rt_syscall_dispatch case 0 when a standalone ring-3 program
 * exits. Restores the kernel context captured at the top of
 * rt_x86_enter_user_first and `ret`s — so rt_x86_enter_user_first appears to
 * return to arch_x86_64_enter_user_task, which returns to
 * x86_64_fs_exec_enter_image_ring3, which returns up to the sshd accept loop.
 * The exit code is stashed in _ring3_exit_rc for the Simple loader to read
 * (rax cannot be trusted through the intervening serial_println calls).
 * Does NOT return to its own caller. -------------------------------------- */
    .globl rt_x86_ring3_resume
    .type rt_x86_ring3_resume, @function
    .align 16
rt_x86_ring3_resume:
    movq    %rdi, _ring3_exit_rc(%rip)          /* stash rc */
    movq    $0, _ring3_resume_valid(%rip)       /* consume the savepoint */
    movq    _ring3_resume_buf+56(%rip), %rax
    movq    %rax, %cr3                           /* restore kernel cr3 FIRST */
    movq    _ring3_resume_from_kernel(%rip), %rax
    movq    %rax, _kernel_syscall_from_kernel(%rip)
    movq    _ring3_resume_buf+0(%rip), %rbx
    movq    _ring3_resume_buf+8(%rip), %rbp
    movq    _ring3_resume_buf+16(%rip), %r12
    movq    _ring3_resume_buf+24(%rip), %r13
    movq    _ring3_resume_buf+32(%rip), %r14
    movq    _ring3_resume_buf+40(%rip), %r15
    movq    _ring3_resume_buf+48(%rip), %rsp    /* back on the accept-loop stack */
    xorl    %eax, %eax
    ret
    .size rt_x86_ring3_resume, . - rt_x86_ring3_resume

/* int64_t rt_x86_ring3_resume_valid(void) — 1 while a savepoint is live. */
    .globl rt_x86_ring3_resume_valid
    .type rt_x86_ring3_resume_valid, @function
    .align 16
rt_x86_ring3_resume_valid:
    movq    _ring3_resume_valid(%rip), %rax
    ret
    .size rt_x86_ring3_resume_valid, . - rt_x86_ring3_resume_valid

/* int64_t rt_x86_ring3_exit_rc(void) — last ring-3 program's exit status. */
    .globl rt_x86_ring3_exit_rc
    .type rt_x86_ring3_exit_rc, @function
    .align 16
rt_x86_ring3_exit_rc:
    movq    _ring3_exit_rc(%rip), %rax
    ret
    .size rt_x86_ring3_exit_rc, . - rt_x86_ring3_exit_rc

    .section .bss
    .align 16
    .globl _ring3_resume_buf
_ring3_resume_buf:
    .skip 64            /* rbx,rbp,r12,r13,r14,r15,rsp,cr3 */
    .globl _ring3_resume_valid
_ring3_resume_valid:
    .skip 8
_ring3_resume_from_kernel:
    .skip 8
    .globl _ring3_enter_regs
_ring3_enter_regs:          /* a struct slice_context, or 0 */
    .skip 8
    .globl _ring3_exit_rc
_ring3_exit_rc:
    .skip 8
    .globl _ring3_iret_rip
_ring3_iret_rip:
    .skip 8
    .globl _ring3_iret_rsp
_ring3_iret_rsp:
    .skip 8
    .globl _ring3_iret_cs
_ring3_iret_cs:
    .skip 8
    .globl _ring3_iret_ss
_ring3_iret_ss:
    .skip 8
    .globl _ring3_iret_rflags
_ring3_iret_rflags:
    .skip 8

    .section .note.GNU-stack,"",@progbits
