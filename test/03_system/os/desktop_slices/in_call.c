/* The kernel side of desktop_slice_probe_entry.spl: what the kernel itself does
 * while a program of the desktop is inside a call, and what a run must restore. */
typedef unsigned long u64;
extern long rt_x86_exec_token_install(u64 task, u64 generation, u64 cr3);
extern long rt_x86_slice_run(u64 pid, u64 rip, u64 rsp, u64 cr3);

/* Call 254, test-only probe hook in this kernel: 7 when the older mode is refused now, else 8. */
long spl_handle_spawn_wait(u64 a0, u64 a1, u64 a2, u64 a3, u64 a4, u64 a5) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5;
    return rt_x86_exec_token_install(99, 1, 0x5000) == 0 ? 7 : 8;
}

/* Runs a program with settings of its own. The low byte is the status; 0x1000: the
 * floating point settings changed, 0x2000: the interrupt flag changed. */
long slice_probe_restores(u64 pid, u64 rip, u64 rsp, u64 cr3) {
    unsigned mx = 0x9F80, mx_after, mx_kernel = 0x1F80;
    unsigned short cw = 0x27F, cw_after, cw_kernel = 0x37F;
    u64 flags;
    long status;
    __asm__ volatile("ldmxcsr %0; fldcw %1; sti" : : "m"(mx), "m"(cw));
    status = rt_x86_slice_run(pid, rip, rsp, cr3);
    __asm__ volatile("pushfq; popq %0; cli; stmxcsr %1; fnstcw %2; ldmxcsr %3; fldcw %4"
        : "=r"(flags), "=m"(mx_after), "=m"(cw_after) : "m"(mx_kernel), "m"(cw_kernel));
    if (status < 0) return status;
    if (mx_after != mx || cw_after != cw) status |= 0x1000;
    if (!(flags & 0x200)) status |= 0x2000;
    return status;
}

/* Programs that pause. Position independent; ud2 is never reached. */
__asm__(
".section .rodata\n"
/* 0: fills every register that a call keeps from its own id, yields three times
 * and looks after each: 7, or 8 if one is different or the call did not say 0. */
"slice_p0: movl $4, %eax; syscall; movq %rax, %rbx\n"
"  leaq 1(%rbx), %rbp; leaq 2(%rbx), %r12; leaq 3(%rbx), %r13; leaq 4(%rbx), %r15\n"
"  movq %rbx, %xmm6; movdqa %xmm6, %xmm15; pushq %rbx; pushq $0x9f80; ldmxcsr (%rsp)\n"
"  movw $0x27f, (%rsp); fldcw (%rsp); movl $3, %r14d; std\n"
"1: movl $1, %eax; syscall; testq %rax, %rax; jne 9f; pushfq; popq %rax; testl $0x400, %eax; je 9f\n"
"  leaq 1(%rbx), %rax; cmpq %rax, %rbp; jne 9f; leaq 2(%rbx), %rax; cmpq %rax, %r12; jne 9f\n"
"  leaq 3(%rbx), %rax; cmpq %rax, %r13; jne 9f; leaq 4(%rbx), %rax; cmpq %rax, %r15; jne 9f\n"
"  movq %xmm15, %rax; cmpq %rax, %rbx; jne 9f; cmpq 8(%rsp), %rbx; jne 9f\n"
"  movl $0, (%rsp); stmxcsr (%rsp); cmpl $0x9f80, (%rsp); jne 9f\n"
"  fnstcw (%rsp); cmpw $0x27f, (%rsp); jne 9f; decl %r14d; jnz 1b\n"
"  movl $7, %edi; xorl %eax, %eax; syscall; ud2\n"
"9: movl $8, %edi; xorl %eax, %eax; syscall; ud2\n"
/* 1: makes a port and waits for a message on it, with a yield after every -EAGAIN:
 * 7 when it came, 8 for any other answer. */
"slice_p1: xorl %edi, %edi; xorl %esi, %esi; movl $22, %eax; syscall; movq %rax, %rbx; subq $512, %rsp\n"
"1: movq %rbx, %rdi; movq %rsp, %rsi; movl $512, %edx; xorl %r10d, %r10d; xorl %r8d, %r8d; xorl %r9d, %r9d\n"
"  movl $133, %eax; syscall; testq %rax, %rax; jns 2f; cmpq $-11, %rax; jne 9f\n"
"  movl $1, %eax; syscall; jmp 1b\n"
"2: movl $7, %edi; xorl %eax, %eax; syscall; ud2\n"
"9: movl $8, %edi; xorl %eax, %eax; syscall; ud2\n"
/* 2: sleeps, a call that blocks: 7 when it answers -EAGAIN and the program goes on. */
"slice_p2: movl $1000000, %edi; movl $51, %eax; syscall; cmpq $-11, %rax; jne 9f\n"
"  movl $7, %edi; xorl %eax, %eax; syscall; ud2\n"
"9: movl $8, %edi; xorl %eax, %eax; syscall; ud2\n"
/* 3: yields with a stack pointer that is no address. */
"slice_p3: movabsq $0x8000000000000000, %rsp; movl $1, %eax; syscall; ud2\n"
/* 4: yields for ever. */
"slice_p4: movl $1, %eax; syscall; jmp slice_p4\n"
/* 5: like 1, but asks for its id before it yields: it may wait for something else. */
"slice_p5: xorl %edi, %edi; xorl %esi, %esi; movl $22, %eax; syscall; movq %rax, %rbx; subq $512, %rsp\n"
"1: movq %rbx, %rdi; movq %rsp, %rsi; movl $512, %edx; xorl %r10d, %r10d; xorl %r8d, %r8d; xorl %r9d, %r9d\n"
"  movl $133, %eax; syscall; movl $4, %eax; syscall; movl $1, %eax; syscall; jmp 1b\n"
/* 6: receives with a time limit, a call that blocks: yields, then 7 if it said -EAGAIN. */
"slice_p6: xorl %edi, %edi; xorl %esi, %esi; movl $22, %eax; syscall; movq %rax, %rdi\n"
"  movl $1000, %esi; xorl %edx, %edx; xorl %r10d, %r10d; xorl %r8d, %r8d; xorl %r9d, %r9d\n"
"  movl $21, %eax; syscall; movq %rax, %rbx; movl $1, %eax; syscall\n"
"  cmpq $-11, %rbx; jne 9f; movl $7, %edi; xorl %eax, %eax; syscall; ud2\n"
"9: movl $8, %edi; xorl %eax, %eax; syscall; ud2\n"
/* 7: connects to the port "compositor": 7, or the errno it is refused with. */
"slice_p7: leaq 2f(%rip), %rdi; movl $10, %esi; movl $23, %eax; syscall; movl $7, %edi\n"
"  testq %rax, %rax; jg 1f; negl %eax; movl %eax, %edi\n"
"1: xorl %eax, %eax; syscall; ud2\n"
"2: .ascii \"compositor\"\n"
"slice_p8: .previous\n");
extern const unsigned char slice_p0[], slice_p1[], slice_p2[], slice_p3[], slice_p4[], slice_p5[], slice_p6[], slice_p7[], slice_p8[];

/* One byte of a program, -1 behind its end. */
long slice_probe_code(long program, long at) {
    const unsigned char *p[] = {slice_p0, slice_p1, slice_p2, slice_p3, slice_p4, slice_p5, slice_p6, slice_p7, slice_p8};
    return p[program] + at < p[program + 1] ? p[program][at] : -1;
}
