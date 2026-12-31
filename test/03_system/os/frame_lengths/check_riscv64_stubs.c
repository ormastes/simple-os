/* The boot file that most riscv64 kernels link has no TCP of its own: every socket call says
 * so. A kernel that opens a port links the runtime that check_riscv64.c tests. */
#include SOURCE

static int refused(int64_t answer) { return DECODE_INT(answer) == -95; }

static int check(void)
{
    if (!refused(rt_net_socket(6))) return 1; /* a socket is not available */
    if (!refused(rt_net_bind(0, 22))) return 2; /* nor is a port */
    if (!refused(rt_net_listen(0, 4))) return 3; /* nobody listens */
    if (!refused(rt_net_accept(0))) return 4; /* nobody comes in */
    if (!refused(rt_net_send_bytes(0, rt_string_from_cstr("x")))) return 5; /* nothing is sent */
    if (!refused(rt_net_close(0))) return 6; /* there is nothing to close */
    return 0;
}

__attribute__((naked, noreturn)) void check_start(void)
{
    __asm__ volatile(".option push\n .option norelax\n la gp, __global_pointer$\n .option pop\n"
                     "call check_main\n");
}

__attribute__((used)) void check_main(void)
{
    register long a7 __asm__("a7") = 93, a0 __asm__("a0") = check();
    __asm__ volatile("ecall" : : "r"(a7), "r"(a0));
    for (;;) {}
}
