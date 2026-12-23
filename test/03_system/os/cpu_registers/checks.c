/* The privileged runtime functions take and give plain addresses. Runs inside
 * the booted kernel, which maps its own memory one to one. */
#include <stdint.h>
typedef uint64_t u64;
extern int64_t rt_invlpg(u64), rt_lgdt(u64), rt_lidt(u64), rt_install_idt(u64), rt_write_cr3(u64);
extern u64 rt_read_cr3(u64), rt_read_cr2(u64);

typedef struct __attribute__((packed)) { uint16_t limit; u64 base; } Table;
static u64 tables[3][512] __attribute__((aligned(4096)));
static volatile u64 pages[2][512] __attribute__((aligned(4096)));
static int64_t bad;

/* Straight to COM1: serial_puts can be bound to a Simple function. */
static void say(const char *s)
{
    for (; *s; s++) {
        uint8_t ready;
        do __asm__ volatile("inb %1, %0" : "=a"(ready) : "Nd"((uint16_t)0x3FD)); while (!(ready & 0x20));
        __asm__ volatile("outb %0, %1" : : "a"((uint8_t)*s), "Nd"((uint16_t)0x3F8));
    }
}

static void check(const char *name, int ok)
{
    say("[cpu] "); say(name); say(ok ? " ok\n" : " BAD\n");
    bad += !ok;
}

/* X86Interrupt.init() runs between these two. The table that crt0.s loaded has
 * the only entries that work, so it must still be there afterwards. */
static Table idt_before;
int64_t cpu_idt_before(void)
{
    __asm__ volatile("sidt %0" : "=m"(idt_before));
    return 0;
}
int64_t cpu_idt_after(void)
{
    Table now;
    __asm__ volatile("sidt %0" : "=m"(now));
    __asm__ volatile("lidt %0" : : "m"(idt_before));
    check("interrupt-init-keeps-idt", now.base == idt_before.base && now.limit == idt_before.limit);
    return bad;
}

int64_t cpu_register_checks(void)
{
    u64 flags, cr3, old2;
    __asm__ volatile("pushfq; popq %0; cli" : "=r"(flags));
    __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));

    /* One page in a part of the address space that nobody uses, moved to
     * another frame: after rt_invlpg the new frame is seen. */
    volatile u64 *at = (volatile u64 *)0x700000000000ULL;
    u64 *root = (u64 *)(cr3 & ~0xFFFULL);
    pages[0][0] = 0xAAAA; pages[1][0] = 0xBBBB;
    int empty = root[224] == 0;
    check("unused-range", empty);
    if (empty) {
        root[224] = (u64)tables[0] | 3; tables[0][0] = (u64)tables[1] | 3; tables[1][0] = (u64)tables[2] | 3;
        *(volatile u64 *)&tables[2][0] = (u64)pages[0] | 3;
        int first = at[0] == 0xAAAA;
        *(volatile u64 *)&tables[2][0] = (u64)pages[1] | 3;
        rt_invlpg((u64)at);
        check("invlpg", first && at[0] == 0xBBBB);
        root[224] = 0;
        __asm__ volatile("mov %0, %%cr3" : : "r"(cr3) : "memory");
    }

    __asm__ volatile("mov %%cr2, %0" : "=r"(old2));
    __asm__ volatile("mov %0, %%cr2" : : "r"(0x40001238ULL));
    check("read-cr2", rt_read_cr2(0) == 0x40001238ULL);
    __asm__ volatile("mov %0, %%cr2" : : "r"(old2));
    check("read-cr3", rt_read_cr3(0) == cr3);

    Table old, now, want __attribute__((aligned(16)));
    __asm__ volatile("sidt %0" : "=m"(old));
    want = old; want.limit = 0x7FF;
    rt_lidt((u64)&want);
    __asm__ volatile("sidt %0" : "=m"(now));
    check("lidt", now.base == want.base && now.limit == want.limit);
    rt_install_idt((u64)tables[0]);
    __asm__ volatile("sidt %0" : "=m"(now));
    check("install-idt", now.base == (u64)tables[0]);
    __asm__ volatile("lidt %0" : : "m"(old));

    __asm__ volatile("sgdt %0" : "=m"(old));
    want = old; want.limit = (uint16_t)(old.limit - 8);
    rt_lgdt((u64)&want);
    __asm__ volatile("sgdt %0" : "=m"(now));
    __asm__ volatile("lgdt %0" : : "m"(old));
    check("lgdt", now.base == want.base && now.limit == want.limit);

    /* Last: with a wrong address the kernel ends here. */
    say("[cpu] write-cr3 next\n");
    rt_write_cr3(cr3);
    check("write-cr3", 1);
    __asm__ volatile("pushq %0; popfq" : : "r"(flags) : "cc");
    return bad;
}
