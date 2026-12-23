/*
 * syscall_entry.s — SimpleOS x86_64 SYSCALL entry of ring 3.
 *
 * Hardware state on entry:
 *   rcx = caller RIP, r11 = caller RFLAGS, rax = system call number
 *   rdi, rsi, rdx, r10, r8, r9 = arguments 0..5 (r10, because rcx is taken)
 *   CS and SS of the kernel from MSR_STAR; MSR_SFMASK has cleared the flags the
 *   caller must not choose for the kernel (IF, TF, DF, NT, AC,
 *   IOPL).
 *
 * Only user programs come here, and SYSRETQ always goes back to ring 3. Kernel
 * code calls the dispatcher through rt_x86_syscall (baremetal_stubs.c) and never
 * executes SYSCALL. Until 2026-12-23 the return went by the caller's address: a
 * program linked inside the kernel's range went on in ring 0.
 *
 * SMP-unsafe: one stack and one scratch slot for the single CPU.
 *
 * Exports: kernel_syscall_entry_asm (for LSTAR), kernel_syscall_compat_asm (for
 *          CSTAR), get_kernel_syscall_entry_addr.
 * Calls:   simpleos_syscall_from_user(num, a0..a5) -> rax,
 *          simpleos_bad_user_return(rip), both in baremetal_stubs.c.
 */

    .section .text
    .globl kernel_syscall_entry_asm
    .type kernel_syscall_entry_asm, @function
    .align 16
kernel_syscall_entry_asm:
    movq    %rsp, _kernel_syscall_scratch_rsp(%rip)
    movq    _kernel_syscall_stack_top(%rip), %rsp
    /* A program may run inside a kernel call that waits for it. */
    movq    $0, _kernel_syscall_from_kernel(%rip)

    /* System V C wants rdi=num, rsi=a0, rdx=a1, rcx=a2, r8=a3, r9=a4, stack=a5 */
    pushq   %rcx            /* caller RIP */
    pushq   %r11            /* caller RFLAGS */
    /* The floating point registers and settings belong to the program. */
    subq    $512, %rsp
    fxsave  (%rsp)
    fxrstor _clean_fpu_state(%rip)
    subq    $8, %rsp        /* keep 16-byte alignment with one stack arg */
    pushq   %r9             /* C arg6: a5 */
    movq    %r8, %r9        /* C arg5: a4 */
    movq    %r10, %r8       /* C arg4: a3 */
    movq    %rdx, %rcx      /* C arg3: a2 */
    movq    %rsi, %rdx      /* C arg2: a1 */
    movq    %rdi, %rsi      /* C arg1: a0 */
    movq    %rax, %rdi      /* C arg0: system call number */
    call    simpleos_syscall_from_user

    addq    $16, %rsp       /* discard a5 and alignment pad */
    movq    512+8(%rsp), %rcx /* caller RIP */

    /* With an address outside the lower half, SYSRETQ of an Intel CPU faults
     * while still in ring 0, on the stack of the program. SYSCALL at the very
     * end of the lower half gives such an address. */
    movq    %rcx, %rdx
    shrq    $47, %rdx
    jnz     .Lkse_bad_return
    fxrstor (%rsp)
    movq    512(%rsp), %r11 /* caller RFLAGS */
    /* The program must not see values of the kernel. */
    xorl    %edx, %edx
    xorl    %esi, %esi
    xorl    %edi, %edi
    xorl    %r8d, %r8d
    xorl    %r9d, %r9d
    xorl    %r10d, %r10d
    movq    _kernel_syscall_scratch_rsp(%rip), %rsp
    sysretq

.Lkse_bad_return:
    movq    %rcx, %rdi
    call    simpleos_bad_user_return
    .size kernel_syscall_entry_asm, . - kernel_syscall_entry_asm

/* SYSCALL from 32-bit mode (MSR CSTAR). There are no 32-bit programs, and the
 * GDT has no 32-bit code segment; whoever comes here all the same is ended. */
    .globl kernel_syscall_compat_asm
    .type kernel_syscall_compat_asm, @function
    .align 16
kernel_syscall_compat_asm:
    movq    _kernel_syscall_stack_top(%rip), %rsp
    movq    $0, _kernel_syscall_from_kernel(%rip)
    fxrstor _clean_fpu_state(%rip)
    movl    %ecx, %edi
    call    simpleos_bad_user_return
    .size kernel_syscall_compat_asm, . - kernel_syscall_compat_asm

/* C-callable helper so Simple code can fetch the trampoline address
 * without needing raw symbol-to-u64 coercion. */
    .globl get_kernel_syscall_entry_addr
    .type get_kernel_syscall_entry_addr, @function
    .align 16
get_kernel_syscall_entry_addr:
    leaq    kernel_syscall_entry_asm(%rip), %rax
    ret
    .size get_kernel_syscall_entry_addr, . - get_kernel_syscall_entry_addr

/* Global kernel syscall stack (64 KiB). SMP-unsafe but single-CPU SimpleOS.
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

    .section .data
    /* FXRSTOR image: all registers zero, every exception masked. Loaded on every
     * way in from ring 3 and before a new program starts. */
    .align 16
    .globl _clean_fpu_state
_clean_fpu_state:
    .word   0x37F           /* x87 control word */
    .skip   22
    .long   0x1F80          /* MXCSR */
    .skip   512 - 28

    .align 8
    .globl _kernel_syscall_stack_top
_kernel_syscall_stack_top:
    .quad _kernel_syscall_stack_end

    .section .note.GNU-stack,"",@progbits
