# arm64 has no rt_entropy_fill: no SSH and no TLS server there

Status: OPEN.

- `os.crypto.random` takes every random byte from the one entropy owner, which calls `rt_entropy_fill`. The arm64 boot sources define only `rt_rndr`.
- So sshd and the TLS server have no random numbers on arm64: the image does not link, or the call fails. Neither uses weak bytes instead.
- To do: RNDR with its condition flag, or virtio-rng, behind `rt_entropy_fill`, as on x86_64 and riscv64, and a stop where there is none.
- With it: a check in `test/03_system/os/simpleos_crypto_random_gate_spec.spl`, as for riscv64 and x86_64.
- See also `doc/08_tracking/bug/entropy_seed_predictable_arm32_x86_32_riscv32_2026-12-23.md`.
