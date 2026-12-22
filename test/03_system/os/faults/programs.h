/* Ring-3 programs of fault_probe_entry.spl, and the task model of the kernel
 * (lane L29) played by the test: it notes the flags the kernel runs with. */
__asm__(
    ".pushsection .rodata\n"
    /* 0: set AC, NT and DF, make a system call, exit(9). */
    "fault_program_0:\n"
    "pushfq; orl $0x44400, (%rsp); popfq; movl $0xffff, %eax; syscall\n"
    "movl $9, %edi; xorl %eax, %eax; syscall\n"
    /* 1: set them, then fault. */
    "fault_program_1:\n"
    "pushfq; orl $0x44400, (%rsp); popfq; ud2\n"
    /* 2: every vector register is zero at the start. Unmask all exceptions, make
     * a system call, find the own registers and settings again, exit(7). */
    "fault_program_2:\n"
    ".irp n, 1,2,3,4,5,6,7,8,9,10,11,12,13,14,15\n por %xmm\\n, %xmm0\n .endr\n"
    "movq %xmm0, %rax; movhlps %xmm0, %xmm0; movq %xmm0, %rcx; orq %rcx, %rax; jnz 1f\n"
    "pushq $0x340; fldcw (%rsp); movl $0, (%rsp); ldmxcsr (%rsp)\n"
    "movq %rsp, %xmm15\n"
    "movl $0xffff, %eax; syscall\n"
    "movq %xmm15, %rax; cmpq %rsp, %rax; jne 1f\n"
    "stmxcsr (%rsp); cmpl $0, (%rsp); jne 1f\n"
    "fnstcw (%rsp); cmpw $0x340, (%rsp); jne 1f\n"
    "movl $7, %edi; xorl %eax, %eax; syscall\n"
    "1: ud2\n"
    /* 3: unmask all exceptions, then fault. */
    "fault_program_3:\n"
    "pushq $0x340; fldcw (%rsp); movl $0, (%rsp); ldmxcsr (%rsp); ud2\n"
    "fault_program_end:\n"
    ".popsection\n");
extern const char fault_program_0[], fault_program_1[], fault_program_2[], fault_program_3[],
    fault_program_end[];
static const char *const programs[] = { fault_program_0, fault_program_1, fault_program_2,
    fault_program_3, fault_program_end };
long fault_probe_program(long n) { return (long)programs[n]; }
long fault_probe_program_size(long n) { return programs[n + 1] - programs[n]; }

/* AC, NT, DF, IF and TF of the caller. */
long fault_probe_flags(void) { long f; __asm__ volatile("pushfq; popq %0" : "=r"(f)); return f & 0x44700; }

static long has_task, seen = -1;
void rt_x86_ring3_exit(long status);
long fault_probe_task(long on) { has_task = on; return seen; }
long spl_syscall_adopted_v1(void) { return has_task; }
long spl_syscall_trap_v1(unsigned long num, unsigned long a0, unsigned long a1, unsigned long a2,
                         unsigned long a3, unsigned long a4, unsigned long a5) {
    seen = fault_probe_flags();
    if (num == 0) rt_x86_ring3_exit((long)a0);
    return -38;
}
