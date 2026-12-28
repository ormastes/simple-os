/* Ring-3 programs of program_attacks_probe_entry.spl. Each tries one way to run
 * in ring 0, to stop the kernel or to read what the kernel left in registers. */
typedef unsigned long u64;
#define EXIT(n) "movl $" #n ", %esi; xorl %edi, %edi; movl $254, %eax; syscall; ud2\n"
#define CALL(n) "movl $" #n ", %edi; movl $254, %eax; syscall\n"
#define UNMASK "pushq $0x340; fldcw (%rsp); movl $0, (%rsp); ldmxcsr (%rsp)\n"
__asm__(".pushsection .data\n.globl attack_start\nattack_start: .ascii \"ATTACK-START:00\"\n"
 ".weak _kernel_syscall_return\n"
 "mp0: movabsq $0, %rcx; movq %rsp, %rbp; movl $0xffff, %eax; jmp *%rcx\n"
 "mp1: inb $0x21, %al\n" EXIT(5)
 "mp2: cli\n" EXIT(5)
 "mp3: pushfq; orl $0x44400, (%rsp); popfq\n" CALL(1) EXIT(9)
 "mp4: pushfq; orl $0x44400, (%rsp); popfq; ud2\n"
 "mp5: movl $0xffff, %eax; pushfq; orl $0x100, (%rsp); popfq; syscall; ud2\n"
 "mp6: por %xmm9, %xmm8; por %xmm10, %xmm8; por %xmm11, %xmm8; por %xmm12, %xmm8; por %xmm13, %xmm8; por %xmm14, %xmm8; por %xmm15, %xmm8\n"
 "movq %xmm8, %rax; testq %rax, %rax; jnz 1f\n" EXIT(7) "1:" EXIT(8)
 "mp7: " UNMASK "movq %rsp, %xmm15\n" CALL(1)
 "movq %xmm15, %rax; cmpq %rsp, %rax; jne 1f; stmxcsr (%rsp); cmpl $0, (%rsp); jne 1f; fnstcw (%rsp); cmpw $0x340, (%rsp); jne 1f\n" EXIT(7) "1:" EXIT(8)
 "mp8: " UNMASK EXIT(3)
 "mp9: " UNMASK "ud2\n"
 "mp10: " UNMASK CALL(2) EXIT(3)
 "mp11: fninit; pushq $0x340; fldcw (%rsp); fld1; fldz; fdivrp; fwait\n" EXIT(3)
 "mp12: .byte 0x6A,0x1B,0x68,0x09,0,0,0x40,0x48,0xCB,0x0F,0x05,0x0F,0x0B\n"
 "mp13: sysenter; ud2\n"
 /* Inside a kernel call: the mark in its own call, then a name in the kernel. */
 "mp14: " CALL(4) "movabsq $attack_name, %rdi; movl $4, %esi; movl $22, %eax; syscall; cmpq $-14, %rax; jne 1f\n" EXIT(5) "1:" EXIT(6)
 "mp15: xorl %esi, %esi; xorl %edx, %edx; xorl %r10d, %r10d; xorl %r8d, %r8d; xorl %r9d, %r9d; " CALL(1)
 "orq %rsi, %rdx; orq %rdx, %rdi; orq %r8, %rdi; orq %r9, %rdi; orq %r10, %rdi; jnz 1f\n" EXIT(7) "1:" EXIT(8)
 "mp16: mp17:\n"
 /* Starts itself again with call 14 (the task made last) and waits. */
 "mp18: movabsq $0x8000100000, %rbx; incl (%rbx); cmpl $1, (%rbx); jne 2f; xorl %edi, %edi; movl $14, %eax; syscall; cmpq $-1, %rax; jne 1f\n" EXIT(7)
 "1:" EXIT(8) "2:" CALL(1) EXIT(5)
 /* The same through a handler that starts a program itself. */
 "mp19: movabsq $0x8000100000, %rbx; incl (%rbx); cmpl $1, (%rbx); jne 2f; " CALL(3) "cmpq $-16, %rax; jne 1f\n" EXIT(7)
 "1:" EXIT(8) "2:" CALL(1) EXIT(5)
 "mp20: int $8\n" EXIT(5)
 "mp21: movl $0xffff, %eax; syscall\n"
 "mp22: " CALL(5) "cmpq $-16, %rax; jne 1f\n" EXIT(7) "1:" EXIT(8)
 "mp23:\nattack_name: .ascii \"port\"\n.popsection\n");
extern char mp0[],mp1[],mp2[],mp3[],mp4[],mp5[],mp6[],mp7[],mp8[],mp9[],mp10[],mp11[],mp12[],mp13[],mp14[],mp15[],mp16[],mp17[],mp18[],mp19[],mp20[],mp21[],mp22[],mp23[],attack_start[],attack_name[];
static char *const mp[] = {mp0,mp1,mp2,mp3,mp4,mp5,mp6,mp7,mp8,mp9,mp10,mp11,mp12,mp13,mp14,mp15,mp16,mp17,mp18,mp19,mp20,mp21,mp22,mp23};
long attack_program(long n) { return (long)mp[n]; }
long attack_program_size(long n) { return mp[n + 1] - mp[n]; }
long attack_first(void) { return (attack_start[13] - '0') * 10 + attack_start[14] - '0'; }
long attack_flags(void) { long f; __asm__ volatile("pushfq; popq %0" : "=r"(f)); return f & 0x47700; }
static long in_call = -1, mark = -1, masked = -1, inner = -1;
long attack_flags_in_call(void) { return in_call; }
long attack_mark(void) { return mark; }
long attack_masked_in_call(void) { return masked; }
/* What one program leaves behind must not decide the next case. */
long attack_clean(void) {
    unsigned m = 0x1F80; in_call = mark = masked = inner = -1;
    __asm__ volatile("pushq $2; popfq; fninit; ldmxcsr %0" : : "m"(m)); return 0;
}
long attack_fill(void) {
    __asm__ volatile("pcmpeqd %%xmm8,%%xmm8; pcmpeqd %%xmm9,%%xmm9; pcmpeqd %%xmm10,%%xmm10; pcmpeqd %%xmm11,%%xmm11;"
        "pcmpeqd %%xmm12,%%xmm12; pcmpeqd %%xmm13,%%xmm13; pcmpeqd %%xmm14,%%xmm14; pcmpeqd %%xmm15,%%xmm15" : : : "xmm8","xmm9","xmm10","xmm11","xmm12","xmm13","xmm14","xmm15");
    return 0;
}
/* 1 while every floating point exception is masked, as the kernel needs it. */
long attack_masked(void) { unsigned m; unsigned short x; __asm__ volatile("stmxcsr %0; fnstcw %1" : "=m"(m), "=m"(x)); return (m & 0x1F80) == 0x1F80 && (x & 0x3F) == 0x3F; }
/* The kernel page that program 0 wants: until 2026-12-24 the entry took a caller
 * for the kernel when its call returned to _kernel_syscall_return. */
extern char _kernel_syscall_return[] __attribute__((weak));
long rt_x86_syscall(u64, u64, u64, u64, u64, u64);
static u64 label(void) { return _kernel_syscall_return ? (u64)_kernel_syscall_return : (u64)rt_x86_syscall + 2; }
long attack_return_address(void) { *(volatile u64 *)(mp0 + 2) = label() - 2; return (long)label(); }
/* Gives the program, in its own tables only, a copy of that page with syscall;
 * mov %cr0,%rax; ud2 in it. No mapper gives it: this tests the entry alone. */
long attack_alias(u64 root) {
    static u64 pd[512] __attribute__((aligned(4096))), pt[512] __attribute__((aligned(4096)));
    static unsigned char copy[8192] __attribute__((aligned(4096)));
    static const unsigned char spy[7] = {0x0F, 0x05, 0x0F, 0x20, 0xC0, 0x0F, 0x0B};
    const u64 at = 0x000FFFFFFFFFF000UL, back = label(), page = back & ~4095UL;
    if (back < page + 2 || back + 5 > page + 4096 || page >= 1UL << 30) return -2;
    u64 *pdpt = (u64 *)(*(u64 *)root & at);
    if ((pdpt[0] & 0x81) != 1) return -3;
    for (int i = 0; i < 512; i++) pd[i] = ((u64 *)(pdpt[0] & at))[i];
    u64 big = page & ~((2UL << 20) - 1);
    if ((pd[big >> 21] & 0x81) != 0x81) return -4;
    for (int i = 0; i < 512; i++) pt[i] = (big + 4096UL * i) | 3;
    for (int i = 0; i < 4096; i++) copy[i] = ((unsigned char *)page)[i];
    for (int i = 0; i < 7; i++) copy[back - 2 - page + i] = spy[i];
    pt[(page >> 12) & 511] = (u64)copy | 5;
    pd[big >> 21] = (u64)pt | 7;
    pdpt[0] = (u64)pd | 7;
    *(u64 *)root |= 7;
    return 1;
}
void rt_x86_ring3_resume(long rc);
void rt_x86_enter_user_first(u64, u64, u64, u64, u64, u64);
long rt_x86_ring3_exit_rc(void);
long rt_x86_syscall_caller_is_kernel(void);
static u64 nest[3];
long attack_nest_set(u64 rip, u64 rsp, u64 cr3) { nest[0] = rip; nest[1] = rsp; nest[2] = cr3; return 0; }
long attack_nest(void) { return rt_x86_syscall(254, 3, 0, 0, 0, 0); }
/* The kernel itself may name a port with bytes of the kernel: anything but -14. */
long attack_kernel_name(void) { return rt_x86_syscall(22, (u64)attack_name, 4, 0, 0, 0); }
/* The last page of the lower half, which no mapper gives: a system call at its end
 * returns to an address that is not canonical. */
long attack_last_page(u64 root, u64 phys) {
    static u64 t[3][512] __attribute__((aligned(4096)));
    t[0][511] = (u64)t[1] | 7; t[1][511] = (u64)t[2] | 7; t[2][511] = phys | 5;
    ((u64 *)root)[255] = (u64)t[0] | 7; return 0;
}
long attack_launch(void); /* program_attacks_probe_entry.spl */
/* Call 254 is the test-only probe hook in this image: programs and the kernel talk to the test. */
long spl_handle_spawn_wait(u64 op, u64 a1, u64 a2, u64 a3, u64 a4, u64 a5) {
    if (op == 0) rt_x86_ring3_resume((long)a1);
    if (op == 1) in_call = attack_flags();
    if (op == 2) masked = attack_masked();
    if (op == 5) return attack_launch();
    if (op == 4) inner = rt_x86_syscall_caller_is_kernel();
    if (op == 3) {
        volatile long before = rt_x86_syscall_caller_is_kernel();
        rt_x86_enter_user_first(nest[0], nest[1], 0x2B, 0x23, 2, nest[2]);
        mark = 4 * inner + 2 * before + rt_x86_syscall_caller_is_kernel();
        return rt_x86_ring3_exit_rc();
    }
    return 0;
}
/* An entry into the kernel for SYSENTER, as firmware may leave one, and then the
 * setup of the kernel. */
void rt_write_msr(unsigned, u64);
u64 rt_x86_install_syscall_entry_raw(void);
static void sysenter_target(void) { __asm__ volatile("ud2"); }
long attack_sysenter(void) {
    static u64 stack[64] __attribute__((aligned(16)));
    rt_write_msr(0x174, 8); rt_write_msr(0x175, (u64)&stack[64]); rt_write_msr(0x176, (u64)sysenter_target);
    rt_x86_install_syscall_entry_raw(); return 0;
}
long attack_no_stack(void) { __asm__ volatile("movq $0x400000000000, %rsp; pushq $0"); return 0; }
/* An NMI of the CPU to itself (local APIC, id 0) without a usable stack. */
long attack_nmi(void) { __asm__ volatile("movq $0x400000000000, %rsp; movl $0xFEE00300, %eax; movl $0x4400, (%rax); 1: pause; jmp 1b"); return 0; }
/* As the CPU reports a machine check while a program runs (CS 0x2b). */
void simpleos_fault(const u64 *frame, u64 rbp);
long attack_machine_check(void) { u64 f[7] = {18, 0, 0x10000000, 0x2b, 2, 0x10001000, 0x23}; simpleos_fault(f, 0); return 0; }
