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

static long has_task, seen = -1, seen_mark = -1;
/* 1 while kernel code is the caller of the dispatcher (baremetal_stubs.c). */
extern unsigned long _kernel_syscall_from_kernel;
/* Twice the mark plus the mark that the last system call of a program saw. */
long fault_probe_mark(long set) { long was = 2 * (long)_kernel_syscall_from_kernel + seen_mark; _kernel_syscall_from_kernel = set; return was; }

/* Two contexts, each in the middle of its own call: the mark stays with its owner. */
void rt_x86_64_context_switch(unsigned long from, unsigned long to);
static unsigned long here[18], there[18], other_stack[512] __attribute__((aligned(16)));
static long other_first = -1, other_again = -1;
static void other_context(void) {
    other_first = (long)_kernel_syscall_from_kernel;
    _kernel_syscall_from_kernel = 1;
    rt_x86_64_context_switch((unsigned long)there, (unsigned long)here);
    other_again = (long)_kernel_syscall_from_kernel;
    rt_x86_64_context_switch((unsigned long)there, (unsigned long)here);
}
long fault_probe_switch(void) {
    there[7] = (unsigned long)&other_stack[511];  /* rsp, as after a call */
    there[16] = (unsigned long)other_context;     /* rip */
    there[17] = 2;                                /* rflags */
    _kernel_syscall_from_kernel = 1;
    rt_x86_64_context_switch((unsigned long)here, (unsigned long)there);
    long first = (long)_kernel_syscall_from_kernel;
    _kernel_syscall_from_kernel = 0;
    rt_x86_64_context_switch((unsigned long)here, (unsigned long)there);
    long second = (long)_kernel_syscall_from_kernel;
    _kernel_syscall_from_kernel = 0;
    return other_first == 0 && first == 1 && other_again == 1 && second == 0;
}

static unsigned long msr(unsigned n) { unsigned lo, hi; __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(n)); return (unsigned long)hi << 32 | lo; }
static void set_msr(unsigned n, unsigned long v) { __asm__ volatile("wrmsr" : : "c"(n), "a"((unsigned)v), "d"((unsigned)(v >> 32))); }
struct __attribute__((packed)) table { unsigned short limit; unsigned long base; };
unsigned long rt_x86_install_syscall_entry_raw(void);

/* 1 while the other two system call instructions lead nowhere: SYSENTER is off
 * even if the firmware had set it up, and SYSCALL in 32-bit mode has an entry. */
long fault_probe_other_entries(void) {
    set_msr(0x174, 8); set_msr(0x175, 0x1000); set_msr(0x176, 0x1000);
    rt_x86_install_syscall_entry_raw();
    return !msr(0x174) && !msr(0x175) && !msr(0x176) && msr(0xC0000083) != 0;
}
/* Shows the program page at 0x40000000 also at 0x10000000, among the addresses
 * of the kernel image, in the tables of this program only. */
long fault_probe_alias(unsigned long root) {
    static unsigned long pd[512] __attribute__((aligned(4096))), pt[512] __attribute__((aligned(4096)));
    const unsigned long at = 0x000FFFFFFFFFF000UL;
    unsigned long *pdpt = (unsigned long *)(*(unsigned long *)root & at);
    unsigned long *pd1 = (unsigned long *)(pdpt[1] & at);
    if ((pdpt[1] & 0x85) != 5 || (pd1[0] & 0x85) != 5 || (pdpt[0] & 0x81) != 1) return 0;
    unsigned long page = *(unsigned long *)(pd1[0] & at);
    if ((page & 5) != 5) return 0;
    for (int i = 0; i < 512; i++) {
        pd[i] = ((unsigned long *)(pdpt[0] & at))[i];
        pt[i] = (0x10000000UL + 4096UL * i) | 3;
    }
    pt[0] = page;
    pd[128] = (unsigned long)pt | 7;
    pdpt[0] = (unsigned long)pd | 7;
    return 1;
}
/* Puts a 32-bit code segment for programs into the GDT, or takes it out. */
long fault_probe_segment32(long on) {
    struct table gdt;
    __asm__ volatile("sgdt %0" : "=m"(gdt));
    ((volatile unsigned long *)gdt.base)[3] = on ? 0x00CFFA000000FFFFUL : 0;
    return 0;
}
/* 1 if NMI, double fault and machine check have stacks of their own, and x87
 * errors are exceptions (CR0.NE). */
long fault_probe_stacks(void) {
    struct table idt;
    unsigned long cr0;
    __asm__ volatile("sidt %0" : "=m"(idt));
    __asm__ volatile("movq %%cr0, %0" : "=r"(cr0));
    const unsigned char *gate = (const unsigned char *)idt.base;
    int nmi = gate[2 * 16 + 4] & 7, twice = gate[8 * 16 + 4] & 7, machine = gate[18 * 16 + 4] & 7;
    return nmi && twice && machine && nmi != twice && twice != machine && nmi != machine && (cr0 & 0x20);
}

void rt_x86_ring3_exit(long status);
void simpleos_fault(const unsigned long *frame, unsigned long rbp);
void rt_user_heap_init_returning(unsigned long base, unsigned long size);
/* Toolchain mode on, as a launcher without exec token leaves it. */
long fault_probe_toolchain(void) { rt_user_heap_init_returning(0, 0); return 0; }
/* getpid(1) of a program without a task: 1 in toolchain mode, otherwise refused. */
long simpleos_syscall_from_user(unsigned long num, unsigned long a0, unsigned long a1, unsigned long a2,
                                unsigned long a3, unsigned long a4, unsigned long a5);
long fault_probe_getpid(void) { return simpleos_syscall_from_user(4, 1, 0, 0, 0, 0, 0); }
long fault_probe_task(long on) { has_task = on; return seen; }
long spl_syscall_adopted_v1(void) { return has_task; }
long spl_syscall_trap_v1(unsigned long num, unsigned long a0, unsigned long a1, unsigned long a2,
                         unsigned long a3, unsigned long a4, unsigned long a5) {
    seen = fault_probe_flags();
    seen_mark = (long)_kernel_syscall_from_kernel;
    if (has_task == 2) _kernel_syscall_from_kernel = 1;  /* the program ends in a call of the kernel */
    if (num == 0) rt_x86_ring3_exit((long)a0);
    return -38;
}
