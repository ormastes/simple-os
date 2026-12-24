/* A ring-3 program makes a system call that the kernel serves with system calls
 * of its own. The program must come back from it, on its own stack, and the
 * kernel must know at every level who called. Real ring-3 code through the real
 * entry and SYSCALL paths; built and judged by
 * scripts/check/check-simpleos-x86_64-nested-system-call.shs.
 *
 * Built twice: with -DUSER_PROGRAM as the flat user image, then as the kernel
 * that embeds it. */
#define USER_BASE  0x8000000000ull           /* PML4[1]: nothing of the kernel */
#define USER_STACK (USER_BASE + 0x10000)

#ifdef USER_PROGRAM
typedef unsigned long u64;
static u64 sys(u64 n, u64 a)
{
    u64 r;
    __asm__ volatile("syscall" : "=a"(r), "+D"(a) : "a"(n)
        : "rcx", "rdx", "rsi", "r8", "r9", "r10", "r11", "memory");
    return r;
}
/* The exit status is the line that failed. */
#define IS(expr, want) do { if ((expr) != (want)) sys(0, __LINE__); } while (0)

__attribute__((section(".text.start"), noreturn)) void start(void)
{
    u64 before, after;
    __asm__ volatile("movq %%rsp,%0" : "=r"(before));
    IS(sys(1, 7), 1007);
    __asm__ volatile("movq %%rsp,%0" : "=r"(after));
    IS(after, before);
    sys(0, 0);
    for (;;) ;
}
#else
#include <stdint.h>
/* baremetal_stubs.c, linked beside this file: the kernel's own dispatcher. */
int64_t rt_x86_syscall(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
int64_t rt_x86_syscall_caller_is_kernel(void);
uint64_t rt_x86_install_syscall_entry_raw(void);
void rt_x86_ring3_resume(int64_t);
int64_t rt_x86_ring3_exit_rc(void);
void serial_puts(const char *);
void *memcpy(void *, const void *, unsigned long);
extern int64_t rt_x86_enter_user_first(uint64_t rip, uint64_t rsp, uint64_t cs,
    uint64_t ss, uint64_t rflags, uint64_t cr3);
extern const unsigned char user_begin[], user_end[];
__asm__(".pushsection .rodata.user,\"a\"\nuser_begin: .incbin \"" USER_IMAGE "\"\nuser_end:\n.popsection\n");

#define PAGE __attribute__((aligned(4096)))
typedef uint64_t table[512];
static PAGE table pml4, pdpt, pd, pt;
static PAGE uint8_t code[4096], stack[4096];
#define PA(p) ((uint64_t)(uintptr_t)(p))

static int64_t run(void)
{
    uint64_t root;
    __asm__ __volatile__("mov %%cr3,%0" : "=r"(root));
    memcpy(code, user_begin, (uint64_t)(user_end - user_begin));
    memcpy(pml4, (void *)(uintptr_t)(root & 0x000ffffffffff000ull), 4096);
    pml4[1] = PA(pdpt) | 7;
    pdpt[0] = PA(pd) | 7;
    pd[0] = PA(pt) | 7;
    pt[0] = PA(code) | 5;
    pt[0x10] = PA(stack) | 7;
    rt_x86_enter_user_first(USER_BASE, USER_STACK + 0xff0, 0x2B, 0x23, 0x2, PA(pml4));
    return rt_x86_ring3_exit_rc();
}

/* This image has no table of rights, and the calls here are not about rights. */
int64_t spl_syscall_admit(uint64_t num, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4)
{
    return 0;
}

/* Without an exec token the dispatcher leaves both calls to these handlers. */
int64_t spl_handle_exit(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5)
{
    rt_x86_ring3_resume((int64_t)a0);
    return -1;
}

/* Call 1 makes a system call itself, which makes one more. A program cannot be
 * started from the innermost one while a program waits for its call. */
static int in_program;
int64_t spl_handle_yield(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5)
{
    int64_t from_kernel = a0 != 7;
    if (rt_x86_syscall_caller_is_kernel() != from_kernel) return -1;
    if (a0 == 7) in_program = 1;
    if (a0 == 9) {
        if (in_program) {
            rt_x86_enter_user_first(USER_BASE, USER_STACK + 0xff0, 0x2B, 0x23, 0x2, PA(pml4));
            if (rt_x86_ring3_exit_rc() != -16) return -4;
        }
        return a1 == 1 && a2 == 2 && a3 == 3 && a4 == 4 ? 1000 : -2;
    }
    int64_t inner = rt_x86_syscall(1, a0 + 1, 1, 2, 3, 4);
    if (rt_x86_syscall_caller_is_kernel() != from_kernel) return -3;
    if (a0 == 7) in_program = 0;
    return inner < 0 ? inner : inner + (a0 == 7 ? 7 : 0);
}

void spl_start(void)
{
    rt_x86_install_syscall_entry_raw();
    int64_t rc = run();
    /* The kernel's own calls with no program's call around them. */
    if (!rc && rt_x86_syscall(1, 8, 0, 0, 0, 0) != 1000) rc = 9005;
    if (!rc && rt_x86_syscall_caller_is_kernel()) rc = 9006;
    if (!rc) rc = run();
    char status[] = "0000\r\n";
    for (int i = 3, n = (int)rc; i >= 0; i--, n /= 10) status[i] = (char)('0' + n % 10);
    serial_puts(rc ? "NESTED_SYSTEM_CALL_FAIL status=" : "NESTED_SYSTEM_CALL_OK rc=");
    serial_puts(status);
    serial_puts("NESTED_SYSTEM_CALL_END\r\n");
    for (;;) __asm__ __volatile__("cli; hlt");
}
#endif
