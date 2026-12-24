/* The kernel side of desktop_slice_probe_entry.spl: what the kernel itself does
 * while a program of the desktop is inside a call, and what a run must restore. */
typedef unsigned long u64;
extern long rt_x86_exec_token_install(u64 task, u64 generation, u64 cr3);
extern long rt_x86_slice_run(u64 pid, u64 rip, u64 rsp, u64 cr3);

/* Call 120, free in this kernel: 7 when the older mode is refused now, else 8. */
long spl_handle_spawn_wait(u64 a0, u64 a1, u64 a2, u64 a3, u64 a4, u64 a5) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5;
    return rt_x86_exec_token_install(99, 1, 0x5000) == 0 ? 7 : 8;
}

/* Runs a program with settings of its own. The low byte is the status; 0x100: the
 * floating point settings changed, 0x200: the interrupt flag changed. */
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
    if (mx_after != mx || cw_after != cw) status |= 0x100;
    if (!(flags & 0x200)) status |= 0x200;
    return status;
}
