/* rv64_cpu_primitives.inc.h — self-contained RISC-V S-mode primitives shared by
 * the kernel freestanding runtime and the examples boot runtime
 * (examples/09_embedded/simple_os/arch/riscv64/boot/rv64_kernel_primitives.c).
 * Requires spl_i64 / spl_u64 typedefs from the including TU. */

spl_i64 rt_riscv64_syscall(spl_u64 id, spl_u64 arg0, spl_u64 arg1,
                           spl_u64 arg2, spl_u64 arg3, spl_u64 arg4)
{
    register spl_u64 a0 __asm__("a0") = arg0;
    register spl_u64 a1 __asm__("a1") = arg1;
    register spl_u64 a2 __asm__("a2") = arg2;
    register spl_u64 a3 __asm__("a3") = arg3;
    register spl_u64 a4 __asm__("a4") = arg4;
    register spl_u64 a7 __asm__("a7") = id;
    __asm__ volatile("ecall"
                     : "+r"(a0)
                     : "r"(a1), "r"(a2), "r"(a3), "r"(a4), "r"(a7)
                     : "memory");
    return (spl_i64)a0;
}

void rt_riscv64_fence_i(void) { __asm__ volatile("fence.i" ::: "memory"); }

#ifndef RV64_DCACHE_LINE_SIZE
#define RV64_DCACHE_LINE_SIZE 64ULL
#endif

#if defined(RV64_DCACHE_TEST_HOOK)
extern void rv64_dcache_test_on_clean(spl_u64 line);
extern void rv64_dcache_test_on_fence(void);
#define RV64_DCACHE_EMIT_CLEAN(line) rv64_dcache_test_on_clean(line)
#define RV64_DCACHE_EMIT_FENCE() rv64_dcache_test_on_fence()
#elif defined(__riscv) && (__riscv_xlen == 64)
/* Raw Zicbom cbo.clean 0(rs1): opcode=0x0f (MISC-MEM), funct3=2, rd=x0, imm=1.
 * Encodes directly under -march=rv64gc without requiring +zicbom. */
#define RV64_DCACHE_EMIT_CLEAN(line) \
    __asm__ volatile(".insn i 0x0f, 2, x0, %0, 1" :: "r"(line) : "memory")
#define RV64_DCACHE_EMIT_FENCE() \
    __asm__ volatile("fence rw, rw" ::: "memory")
#elif defined(__riscv)
#define RV64_DCACHE_EMIT_CLEAN(line) ((void)(line))
#define RV64_DCACHE_EMIT_FENCE() \
    __asm__ volatile("fence rw, rw" ::: "memory")
#else
#define RV64_DCACHE_EMIT_CLEAN(line) ((void)(line))
#define RV64_DCACHE_EMIT_FENCE() __atomic_thread_fence(__ATOMIC_SEQ_CST)
#endif

/* Default 0 so non-Zicbom QEMU virt / hardware never traps on illegal cbo.clean. */
static volatile int g_rt_riscv64_zicbom_enabled = 0;

void rt_riscv64_dcache_set_zicbom(spl_i64 enabled) {
    g_rt_riscv64_zicbom_enabled = (enabled != 0) ? 1 : 0;
}

spl_i64 rt_riscv64_dcache_has_zicbom(void) {
    return g_rt_riscv64_zicbom_enabled ? 1LL : 0LL;
}

void rt_riscv64_dcache_clean_range(spl_u64 addr, spl_u64 size) {
    if (g_rt_riscv64_zicbom_enabled && size > 0ULL) {
        spl_u64 line_mask = RV64_DCACHE_LINE_SIZE - 1ULL;
        spl_u64 cur = addr & ~line_mask;
        spl_u64 offset = addr - cur;
        spl_u64 rem = (size > (~0ULL - offset)) ? ~0ULL : (size + offset);
        for (;;) {
            RV64_DCACHE_EMIT_CLEAN(cur);
            if (rem <= RV64_DCACHE_LINE_SIZE) {
                break;
            }
            if ((~0ULL - cur) < RV64_DCACHE_LINE_SIZE) {
                break;
            }
            rem -= RV64_DCACHE_LINE_SIZE;
            cur += RV64_DCACHE_LINE_SIZE;
        }
    }
    RV64_DCACHE_EMIT_FENCE();
}

typedef struct RtRiscv64SbiRet {
    spl_i64 error;
    spl_i64 value;
} RtRiscv64SbiRet;

RtRiscv64SbiRet rt_riscv64_sbi_call(spl_u64 ext, spl_u64 fid,
                                     spl_u64 arg0, spl_u64 arg1,
                                     spl_u64 arg2, spl_u64 arg3,
                                     spl_u64 arg4, spl_u64 arg5)
{
    register spl_u64 a0 __asm__("a0") = arg0;
    register spl_u64 a1 __asm__("a1") = arg1;
    register spl_u64 a2 __asm__("a2") = arg2;
    register spl_u64 a3 __asm__("a3") = arg3;
    register spl_u64 a4 __asm__("a4") = arg4;
    register spl_u64 a5 __asm__("a5") = arg5;
    register spl_u64 a6 __asm__("a6") = fid;
    register spl_u64 a7 __asm__("a7") = ext;
    __asm__ volatile("ecall"
                     : "+r"(a0), "+r"(a1)
                     : "r"(a2), "r"(a3), "r"(a4), "r"(a5), "r"(a6), "r"(a7)
                     : "memory");
    RtRiscv64SbiRet result = {(spl_i64)a0, (spl_i64)a1};
    return result;
}


void *rt_memcpy(void *dst, const void *src, spl_i64 n) {
    volatile unsigned char *d = (volatile unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    if (n <= 0) {
        return dst;
    }
    spl_u64 rem = (spl_u64)n;
    if (rem >= 8ULL && ((((spl_u64)d) ^ ((spl_u64)s)) & 7ULL) == 0ULL) {
        while (((spl_u64)d & 7ULL) != 0ULL) {
            *d++ = *s++;
            rem--;
        }
        while (rem >= 8ULL) {
            *(volatile spl_u64 *)d = *(const spl_u64 *)s;
            d += 8;
            s += 8;
            rem -= 8ULL;
        }
    }
    while (rem > 0ULL) {
        *d++ = *s++;
        rem--;
    }
    return dst;
}

void *rt_memset(void *dst, signed char val, spl_i64 n) {
    volatile unsigned char *d = (volatile unsigned char *)dst;
    unsigned char b = (unsigned char)val;
    if (n <= 0) {
        return dst;
    }
    spl_u64 rem = (spl_u64)n;
    if (rem >= 8ULL) {
        while (((spl_u64)d & 7ULL) != 0ULL) {
            *d++ = b;
            rem--;
        }
        spl_u64 pat = (spl_u64)b * 0x0101010101010101ULL;
        while (rem >= 8ULL) {
            *(volatile spl_u64 *)d = pat;
            d += 8;
            rem -= 8ULL;
        }
    }
    while (rem > 0ULL) {
        *d++ = b;
        rem--;
    }
    return dst;
}

void rt_load_barrier(void) {
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
}
void rt_store_barrier(void) {
    __atomic_thread_fence(__ATOMIC_RELEASE);
}
/* unsafe_addr_of: identity cast, no allocator/heap dependency — mirrors the
 * hosted implementation exactly (src/runtime/runtime_native.c:4853,
 * `return (uint64_t)value;`). Surfaced as undefined once the rt_volatile
 * family / rt_load_barrier fixes above let the linker get further into this
 * closure. */
spl_u64 unsafe_addr_of(spl_i64 value) {
    return (spl_u64)value;
}
