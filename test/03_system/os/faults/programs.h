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
    "fault_program_end:\n"
    ".popsection\n");
extern const char fault_program_0[], fault_program_1[], fault_program_end[];
static const char *const programs[] = { fault_program_0, fault_program_1, fault_program_end };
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
