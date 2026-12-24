/* The rate of the riscv64 time counter, from a device tree in memory. No memory
 * outside the tree is read, whatever its fields say. */
#ifndef RV64_TIMEBASE_INC_H
#define RV64_TIMEBASE_INC_H
#include <stdint.h>

static inline uint32_t rv64_fdt_be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

/* Is the text at `at`, which must end before `end`, equal to `want`? */
static inline int rv64_fdt_is(const uint8_t *fdt, uint64_t at, uint64_t end, const char *want)
{
    for (; at < end; at++, want++) {
        if (fdt[at] != (uint8_t)*want) return 0;
        if (*want == 0) return 1;
    }
    return 0;
}

/* /cpus timebase-frequency in Hz; 0 when the tree does not give it. */
static inline uint64_t rv64_fdt_timebase_hz(const uint8_t *fdt)
{
    if (!fdt || ((uintptr_t)fdt & 3U) || rv64_fdt_be32(fdt) != 0xd00dfeedU) return 0;
    uint64_t total = rv64_fdt_be32(fdt + 4), at = rv64_fdt_be32(fdt + 8), names = rv64_fdt_be32(fdt + 12);
    if (total < 40U || total > 0x200000U) return 0;
    int depth = 0, in_cpus = 0;
    while (at + 4U <= total) {
        uint32_t token = rv64_fdt_be32(fdt + at);
        at += 4U;
        if (token == 1U) {                       /* a node begins: its name follows */
            depth++;
            if (depth == 2) in_cpus = rv64_fdt_is(fdt, at, total, "cpus");
            while (at < total && fdt[at] != 0) at++;
            at = (at + 4U) & ~(uint64_t)3U;
        } else if (token == 2U) {                /* a node ends */
            if (--depth <= 0) return 0;
            if (depth == 1) in_cpus = 0;
        } else if (token == 3U) {                /* a property: length, name, value */
            if (at + 8U > total) return 0;
            uint64_t len = rv64_fdt_be32(fdt + at), name = names + rv64_fdt_be32(fdt + at + 4U);
            at += 8U;
            if (len > total - at) return 0;
            if (depth == 2 && in_cpus && len == 4U && rv64_fdt_is(fdt, name, total, "timebase-frequency"))
                return rv64_fdt_be32(fdt + at);
            at = (at + len + 3U) & ~(uint64_t)3U;
        } else if (token != 4U) {                /* 4 is padding, 9 the end */
            return 0;
        }
    }
    return 0;
}

/* Whole seconds first, so that nothing wraps. 0 is only the answer of a board
 * without a known rate. */
static inline uint64_t rv64_ticks_to_us(uint64_t ticks, uint64_t hz)
{
    if (hz == 0) return 0;
    uint64_t us = ticks / hz * 1000000U + ticks % hz * 1000000U / hz;
    return us ? us : 1U;
}
#endif
