/* Bare-metal arm64 payload for arm64_call_rights.shs (Boot 1): links against
 * crt0.S + baremetal_stubs.c WITHOUT spl_syscall_admit, proving that every EL0
 * call except exit(0) is refused fail-closed with -1 while exit(5) returns. */
#include <stdint.h>
#include <stddef.h>

typedef int64_t RuntimeValue;

extern uint64_t arm64_enter_user_virtual(uint64_t root, uint64_t entry,
                                         uint64_t sp, uint64_t mair,
                                         uint64_t tcr);
extern RuntimeValue rt_arm64_user_as_create(void);
extern RuntimeValue rt_arm64_user_as_map_page(RuntimeValue root_val,
                                              RuntimeValue virt_val,
                                              RuntimeValue phys_val,
                                              RuntimeValue flags_val);
extern RuntimeValue rt_arm64_record_user_handoff(RuntimeValue entry_val,
                                                 RuntimeValue sp_val,
                                                 RuntimeValue root_val);
extern RuntimeValue rt_arm64_probe_recorded_user_handoff(void);
extern RuntimeValue rt_qemu_exit_success(void);

#define ARM64_UAS_TABLE_BYTES (64ULL * 4096ULL)
#define ARM64_VM_WRITABLE     (1ULL << 1)
#define ARM64_VM_USER         (1ULL << 2)
#define ARM64_VM_NO_EXECUTE   (1ULL << 5)
#define ARM64_MAIR_VALUE      0x000000000000FF44ULL
#define ARM64_TCR_VALUE       0x0000000080803510ULL

#define PL011_DR (*(volatile uint32_t *)(uintptr_t)0x09000000ULL)
#define PL011_FR (*(volatile uint32_t *)(uintptr_t)0x09000018ULL)

static void put_ch(char c)
{
    while (PL011_FR & (1u << 5)) {}
    PL011_DR = (uint32_t)(unsigned char)c;
}

static void put(const char *s)
{
    while (*s) put_ch(*s++);
}

static void put_dec(int64_t v)
{
    char buf[24];
    int i = 0;
    if (v < 0) {
        put_ch('-');
        v = -v;
    }
    if (v == 0) {
        put_ch('0');
        return;
    }
    while (v > 0) {
        buf[i++] = (char)('0' + (v % 10));
        v /= 10;
    }
    while (i-- > 0) put_ch(buf[i]);
}

extern const unsigned char user_begin[], user_end[];
__asm__(
    ".pushsection .rodata.user,\"a\"\n.balign 4\nuser_begin:\n"
    "mov x19, #0x10000\n"
    "mov x8, #4\n"          /* getpid */
    "svc #0\n"
    "str x0, [x19, #0]\n"
    "mov x0, #0\n"
    "mov x1, #4096\n"
    "mov x8, #10\n"         /* mmap */
    "svc #0\n"
    "str x0, [x19, #8]\n"
    "mov x0, #5\n"          /* exit(5) */
    "mov x8, #0\n"
    "svc #0\n"
    "b .\n"
    "user_end:\n.popsection\n");

static void zero_page(uint64_t addr)
{
    volatile uint64_t *p = (volatile uint64_t *)(uintptr_t)addr;
    for (int i = 0; i < 512; i++) p[i] = 0;
}

static void sync_icache(uint64_t addr, uint64_t size)
{
    uint64_t line = addr & ~63ULL;
    uint64_t end = (addr + size + 63ULL) & ~63ULL;
    while (line < end) {
        __asm__ volatile("dc cvau, %0" :: "r"(line) : "memory");
        line += 64ULL;
    }
    __asm__ volatile("dsb ish" ::: "memory");
    line = addr & ~63ULL;
    while (line < end) {
        __asm__ volatile("ic ivau, %0" :: "r"(line) : "memory");
        line += 64ULL;
    }
    __asm__ volatile("dsb ish\nisb" ::: "memory");
}

void spl_start(void)
{
    uint64_t root = (uint64_t)rt_arm64_user_as_create();
    uint64_t code = root + ARM64_UAS_TABLE_BYTES;
    uint64_t data = code + 4096ULL;
    zero_page(code);
    zero_page(data);
    uint64_t n = (uint64_t)((uintptr_t)user_end - (uintptr_t)user_begin);
    for (uint64_t i = 0; i < n; i++)
        ((volatile uint8_t *)(uintptr_t)code)[i] = user_begin[i];
    sync_icache(code, 4096ULL);
    if (!root ||
        !rt_arm64_user_as_map_page((RuntimeValue)root, 0x1000ULL, (RuntimeValue)code, ARM64_VM_USER) ||
        !rt_arm64_user_as_map_page((RuntimeValue)root, 0x10000ULL, (RuntimeValue)data,
                                   ARM64_VM_USER | ARM64_VM_WRITABLE | ARM64_VM_NO_EXECUTE)) {
        put("[arm64-noadmit] map fail\r\n");
        rt_qemu_exit_success();
        for (;;) __asm__ volatile("wfe");
    }
    rt_arm64_record_user_handoff(0x1000ULL, 0x10ff0ULL, (RuntimeValue)root);
    if ((uint64_t)rt_arm64_probe_recorded_user_handoff() != 1ULL) {
        put("[arm64-noadmit] probe fail\r\n");
        rt_qemu_exit_success();
        for (;;) __asm__ volatile("wfe");
    }
    uint64_t rc = arm64_enter_user_virtual(root, 0x1000ULL, 0x10ff0ULL,
                                           ARM64_MAIR_VALUE, ARM64_TCR_VALUE);
    volatile int64_t *res = (volatile int64_t *)(uintptr_t)data;
    put("[arm64-noadmit] exit=");
    put_dec((int64_t)rc);
    put(" getpid=");
    put_dec(res[0]);
    put(" mmap=");
    put_dec(res[1]);
    put("\r\n[arm64-noadmit] end\r\n");
    rt_qemu_exit_success();
    for (;;) __asm__ volatile("wfe");
}
