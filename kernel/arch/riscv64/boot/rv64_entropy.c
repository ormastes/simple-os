/* Unpredictable bytes for riscv64: the Zkr seed register, else virtio-rng, else
 * nothing. There is no fallback: cycle, time and instret are counters, and a key
 * made from them can be guessed. Without a source rt_entropy_fill answers nil and
 * rt_riscv_seed, which has no way to report a failure, stops the kernel.
 *
 * Runs on one hart, before and between drivers: it polls and allocates nothing. */
#include <stdint.h>
#include "rv64_sha256_compress.h"

/* ---- Zkr (seed CSR, 0x015) ------------------------------------------------ */

/* One read, or -1 when the CPU has no Zkr or the firmware keeps it from S-mode
 * (mseccfg.SSEED). The read then traps, so the trap vector points behind it for
 * that one instruction, with interrupts off. */
static int64_t zkr_poll(void)
{
#if defined(__riscv)
    uint64_t value = 0, ok = 0, stvec = 0, sstatus = 0, sepc = 0, scause = 0, stval = 0, next = 0;
    __asm__ volatile(
        "csrrci %[status], sstatus, 2\n"
        "csrr   %[epc], sepc\n"
        "csrr   %[cause], scause\n"
        "csrr   %[tval], stval\n"
        "la     %[next], 1f\n"
        "csrrw  %[vec], stvec, %[next]\n"
        "li     %[ok], 0\n"
        "csrrw  %[value], 0x015, x0\n"
        "li     %[ok], 1\n"
        ".balign 4\n"
        "1:\n"
        "csrw   stvec, %[vec]\n"
        "csrw   sepc, %[epc]\n"
        "csrw   scause, %[cause]\n"
        "csrw   stval, %[tval]\n"
        "csrw   sstatus, %[status]\n"
        : [value] "=&r"(value), [ok] "=&r"(ok), [vec] "=&r"(stvec), [status] "=&r"(sstatus),
          [epc] "=&r"(sepc), [cause] "=&r"(scause), [tval] "=&r"(stval), [next] "=&r"(next)
        : : "memory");
    return ok ? (int64_t)(value & 0xffffffffu) : -1;
#else
    return -1;
#endif
}

/* 16 bits with the state ES16, 0 when the source stays silent or is dead. */
static int zkr_half(uint16_t *out)
{
    for (int attempt = 0; attempt < 100000; attempt++) {
        int64_t value = zkr_poll();
        if (value < 0) return 0;
        switch ((value >> 30) & 3) {
        case 2: *out = (uint16_t)value; return 1;   /* ES16 */
        case 3: return 0;                           /* DEAD */
        default: break;                             /* BIST, WAIT */
        }
    }
    return 0;
}

/* 32 bytes. The specification promises 8 bits of entropy in each 16-bit sample:
 * SHA-256 over 40 samples (80 bytes) takes in 320 bits for the 256 it gives. */
static int zkr_block(uint8_t out[32])
{
    uint8_t block[128];
    for (int i = 0; i < 128; i++) ((volatile uint8_t *)block)[i] = 0;
    uint32_t state[8] = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
    };
    int ok = 1;
    for (int i = 0; ok && i < 80; i += 2) {
        uint16_t half = 0;
        ok = zkr_half(&half);
        block[i] = (uint8_t)half; block[i + 1] = (uint8_t)(half >> 8);
    }
    block[80] = 0x80; block[126] = 640 >> 8; block[127] = 640 & 0xff;   /* padding, length in bits */
    sha256_compress(state, block);
    sha256_compress(state, block + 64);
    for (int i = 0; ok && i < 32; i++) out[i] = (uint8_t)(state[i / 4] >> (24 - 8 * (i % 4)));
    for (int i = 0; i < 128; i++) ((volatile uint8_t *)block)[i] = 0;
    for (int i = 0; i < 8; i++) ((volatile uint32_t *)state)[i] = 0;
    return ok;
}

/* ---- virtio-rng on the MMIO transport (QEMU virt) --------------------------- */

#define RNG_MMIO_BASE   0x10001000ul
#define RNG_MMIO_STRIDE 0x1000ul
#define RNG_MMIO_SLOTS  8u

struct rng_desc { uint64_t addr; uint32_t len; uint16_t flags, next; };
static struct {
    struct rng_desc desc[2];
    volatile uint16_t avail[4 + 1];             /* flags, idx, ring[2], event */
    __attribute__((aligned(4096))) volatile uint32_t used[1 + 2 * 2 + 1];
    uint8_t data[64];
} g_rng __attribute__((aligned(4096)));

static volatile uint32_t *rng_device(void)
{
    for (uint32_t slot = 0; slot < RNG_MMIO_SLOTS; slot++) {
        volatile uint32_t *m = (volatile uint32_t *)(RNG_MMIO_BASE + slot * RNG_MMIO_STRIDE);
        if (m[0] == 0x74726976u && (m[1] == 1u || m[1] == 2u) && m[2] == 4u) return m;
    }
    return 0;
}

#define RNG_FENCE() __atomic_thread_fence(__ATOMIC_SEQ_CST)
#if defined(__riscv)
#define RNG_IO_FENCE() __asm__ volatile("fence iorw, iorw" : : : "memory")
#else
#define RNG_IO_FENCE() RNG_FENCE()
#endif

/* Start the device afresh for one draw of at most 64 bytes. */
static int rng_draw(volatile uint32_t *m, uint8_t *out, uint32_t count)
{
    uint32_t got = 0;
    int ok = 0;
    volatile uint8_t *clear = (volatile uint8_t *)&g_rng;
    for (uint32_t i = 0; i < sizeof g_rng; i++) clear[i] = 0;
    m[0x70 / 4] = 0;                                    /* reset */
    m[0x70 / 4] = 1; m[0x70 / 4] = 3;                   /* acknowledge, driver */
    m[0x24 / 4] = 0; m[0x20 / 4] = 0;                   /* no low features */
    if (m[1] == 2u) {
        m[0x24 / 4] = 1; m[0x20 / 4] = 1;               /* VERSION_1 */
        m[0x70 / 4] = 11;
        if (!(m[0x70 / 4] & 8u)) goto done;
    }
    m[0x30 / 4] = 0;
    if (m[0x34 / 4] < 2) goto done;
    m[0x38 / 4] = 2;
    if (m[1] == 2u) {
        uint64_t d = (uintptr_t)g_rng.desc, a = (uintptr_t)g_rng.avail, u = (uintptr_t)g_rng.used;
        m[0x80 / 4] = (uint32_t)d; m[0x84 / 4] = (uint32_t)(d >> 32);
        m[0x90 / 4] = (uint32_t)a; m[0x94 / 4] = (uint32_t)(a >> 32);
        m[0xa0 / 4] = (uint32_t)u; m[0xa4 / 4] = (uint32_t)(u >> 32);
        m[0x44 / 4] = 1;
        m[0x70 / 4] = 15;
    } else {
        /* legacy: one page-aligned block, used ring on the next page */
        m[0x28 / 4] = 4096; m[0x3c / 4] = 4096;
        m[0x40 / 4] = (uint32_t)((uintptr_t)&g_rng >> 12);
        m[0x70 / 4] = 7;
    }
    g_rng.avail[0] = 1;                                 /* NO_INTERRUPT: this code polls */
    for (uint16_t round = 0; got < count && round < 64; round++) {
        g_rng.desc[0].addr = (uintptr_t)(g_rng.data + got);
        g_rng.desc[0].len = count - got;
        g_rng.desc[0].flags = 2;                        /* the device writes */
        g_rng.avail[2 + (round & 1)] = 0;
        RNG_FENCE();
        g_rng.avail[1] = (uint16_t)(round + 1);
        RNG_IO_FENCE();
        m[0x50 / 4] = 0;
        uint32_t polls = 0;
        while ((uint16_t)(g_rng.used[0] >> 16) != (uint16_t)(round + 1)) {
            RNG_IO_FENCE();
            if (++polls == 50000000u) goto done;
        }
        RNG_FENCE();
        uint32_t len = g_rng.used[1 + 2 * (round & 1) + 1];
        if (len == 0 || len > count - got) goto done;   /* the device's word is checked */
        got += len;
    }
    if (got == count) {
        for (uint32_t i = 0; i < count; i++) out[i] = g_rng.data[i];
        ok = 1;
    }
done:
    m[0x70 / 4] = 0;
    RNG_IO_FENCE();
    for (uint32_t i = 0; i < sizeof g_rng; i++) clear[i] = 0;
    return ok;
}

/* ---- One source for every caller -------------------------------------------- */

/* Fill `out` with `count` bytes. Answers 0, and leaves only zeros behind, when no
 * source works or a source repeats itself. */
int simpleos_entropy_read(uint8_t *out, uint64_t count)
{
    uint64_t previous = 0;
    int seen = 0;
    int use_zkr = zkr_poll() >= 0;
    volatile uint32_t *rng = use_zkr ? 0 : rng_device();
    int ok = count == 0 || use_zkr || rng != 0;
    for (uint64_t i = 0; ok && i < count;) {
        uint8_t block[64];
        ok = use_zkr ? zkr_block(block) && zkr_block(block + 32) : rng_draw(rng, block, 64);
        for (int w = 0; ok && w < 8; w++) {
            uint64_t word = 0;
            for (int k = 0; k < 8; k++) word |= (uint64_t)block[8 * w + k] << (8 * k);
            if (word == 0 || word == ~0ull || (seen && word == previous)) ok = 0;
            previous = word; seen = 1;
        }
        for (uint32_t k = 0; ok && k < 64 && i < count; k++) out[i++] = block[k];
        for (uint32_t k = 0; k < 64; k++) ((volatile uint8_t *)block)[k] = 0;
    }
    *(volatile uint64_t *)&previous = 0;
    if (!ok) for (uint64_t i = 0; i < count; i++) ((volatile uint8_t *)out)[i] = 0;
    return ok;
}

extern int64_t rt_array_new_with_cap_u64(int64_t cap);
extern int8_t rt_array_push(int64_t array, int64_t value);

/* `count` fresh bytes as [u8], or nil; at most 1 MiB, as in the hosted runtime. */
int64_t rt_entropy_fill(uint64_t count)
{
    const int64_t nil = 3;
    if (count > (1u << 20)) return nil;
    int64_t array = rt_array_new_with_cap_u64((int64_t)count);
    if (array == nil || array == 0) return nil;
    uint8_t block[64];
    int ok = 1;
    for (uint64_t i = 0; ok && i < count; i += 64) {
        uint64_t size = count - i < 64 ? count - i : 64;
        ok = simpleos_entropy_read(block, size);
        for (uint64_t k = 0; ok && k < size; k++) rt_array_push(array, (int64_t)block[k] << 3);
    }
    for (uint32_t k = 0; k < 64; k++) ((volatile uint8_t *)block)[k] = 0;
    return ok ? array : nil;
}

/* Diagnostic only: a source is present, not that a draw worked. */
int64_t rt_entropy_hardware_ready(void)
{
    return zkr_poll() >= 0 || rng_device() != 0;
}

/* The firmware prints: no driver may be up yet. */
static void entropy_panic(const char *text)
{
#if defined(__riscv)
    for (; *text; text++) {
        register long a0 __asm__("a0") = *text;
        register long a7 __asm__("a7") = 1;
        __asm__ volatile("ecall" : "+r"(a0) : "r"(a7) : "a1", "memory");
    }
    for (;;) __asm__ volatile("csrci sstatus, 2\nwfi");
#else
    (void)text;
    for (;;) {}
#endif
}

uint64_t rt_riscv_seed(void)
{
    uint64_t value = 0;
    if (!simpleos_entropy_read((uint8_t *)&value, sizeof value))
        entropy_panic("[PANIC] no entropy source: this CPU has no Zkr seed and there is no virtio-rng\r\n");
    return value;
}

extern int64_t rt_string_new(int64_t data, int64_t len);

int64_t rt_random_bytes(int64_t count_rv)
{
    const int64_t nil = 3;
    if ((count_rv & 7) != 0) return nil;
    int64_t count = (count_rv < 0)
        ? (int64_t)(~((~(uint64_t)count_rv) >> 3))
        : (int64_t)((uint64_t)count_rv >> 3);
    return count < 0 ? nil : rt_entropy_fill((uint64_t)count);
}

int64_t rt_random_bytes_c(int64_t count)
{
    uint64_t probe = 0;
    if (!simpleos_entropy_read((uint8_t *)&probe, sizeof probe))
        entropy_panic("[PANIC] no entropy source: this CPU has no Zkr seed and there is no virtio-rng\r\n");
    *(volatile uint64_t *)&probe = 0;
    int64_t result = count < 0 ? 3 : rt_entropy_fill((uint64_t)count);
    return result == 3 ? rt_array_new_with_cap_u64(0) : result;
}

int64_t rt_random_i64(void)
{
    return (int64_t)rt_riscv_seed();
}

int64_t rt_random_hex(int64_t len_rv)
{
    const int64_t nil = 3;
    static const char hex[] = "0123456789abcdef";
    if (len_rv <= 0 || len_rv > 2048) return nil;
    uint8_t raw[2048];
    char text[4097];
    int64_t result = nil;
    if (simpleos_entropy_read(raw, (uint64_t)len_rv)) {
        for (int64_t i = 0; i < len_rv; i++) {
            text[i * 2] = hex[raw[i] >> 4];
            text[i * 2 + 1] = hex[raw[i] & 0xF];
            ((volatile uint8_t *)raw)[i] = 0;
        }
        text[len_rv * 2] = 0;
        result = rt_string_new((int64_t)(uintptr_t)text, len_rv * 2);
    }
    for (int64_t i = 0; i < len_rv; i++) ((volatile uint8_t *)raw)[i] = 0;
    for (int64_t i = 0; i <= len_rv * 2; i++) ((volatile uint8_t *)text)[i] = 0;
    return result;
}
