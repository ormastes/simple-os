# entropy_seed_u64 is predictable on arm32, x86_32 and riscv32

**Date:** 2026-12-23
**Status:** open
**Severity:** P2 (no SSH, TLS or os.crypto user on these architectures, by a source search; not checked by linking an image)

- arm32 `kernel/arch/arm32/entropy.spl` and riscv32 `kernel/arch/riscv32/entropy.spl`
  mix timer counters and boot addresses. The stack canary is made from this value,
  so it can be guessed. arm32's kernel transition key and riscv32's token keys use
  their own sources, which refuse without virtio-rng.
- x86_32 `kernel/arch/x86_32/entropy.spl` calls `rt_rdrand`, which its boot sources
  do not define. Its `rt_random_bytes` is a stub that returns 0.
- None of the three has `rt_entropy_fill`, so `os.crypto.entropy` does not link there.
- arm64 has RNDR only, without `rt_entropy_fill` and without virtio-rng.

**Wanted:** a real source (RDRAND/RDSEED with the carry flag, virtio-rng) behind
`rt_entropy_fill`, as on x86_64 and riscv64, and a stop where there is none.
