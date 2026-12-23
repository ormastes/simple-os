# TLS Signature Positive Verification Blockers

Status: closed (2026-12-23)

**Filed:** 2026-06-06
**Status:** closed 2026-12-23, see the last section.
**Area:** `src/os/tls13/`, `std.nogc_sync_mut.io.signature_sffi`, OS crypto system specs

## Summary

The TLS/server signature path now fails closed instead of emitting a malformed
CertificateVerify with an empty signature, but positive signature verification
is not production-ready on this worktree.

Current evidence:

- `bin/simple test test/03_system/os/os_rt_ed25519_sign_spec.spl --clean --json`
  - `total_passed: 5`, `total_failed: 3`
  - PKCS#8 Ed25519 signing returns 64-byte deterministic signatures, but
    `ed25519_verify` and `openssl pkeyutl -verify` reject the produced
    signatures.
- `bin/simple test test/03_system/os/os_rt_rsa_pss_verify_spec.spl --clean --json`
  - `total_passed: 9`, `total_failed: 3`
  - Tampered/wrong-input rejection works, but known-good RSA-PSS SHA-256,
    SHA-384, and SHA-512 positive fixtures are rejected.
- `bin/simple test test/03_system/os/os_tls_cert_chain_spec.spl --clean --json`
  - `total_passed: 1`, `total_failed: 3`
  - Leaf pieces parse, but RSA-PSS signature verification rejects the leaf and
    `verify_cert_chain` reports `unsupported certificate signature algorithm`
    on the valid chain.
- `bin/simple test test/01_unit/os/tls13/server_accept_spec.spl --clean --json`
  - `total_passed: 32`, `total_failed: 0`
  - Server CertificateVerify generation returns `[]` when signing fails, and
    handshake preparation stops with `certificate_verify_failed` instead of
    emitting an empty-signature server flight.
- `bin/simple test test/01_unit/os/tls13/cert_verify_ed25519_spec.spl --clean --json`
  - `total_passed: 6`, `total_failed: 0`
  - Pure Simple Ed25519 now accepts valid CertificateVerify signatures and
    rejects wrong-key/tampered signatures. TLS no longer falls through to the
    permissive runtime fallback after pure Simple rejection.

## Required Fix

Restore positive SFFI signature verification/signing interop for Ed25519 and
RSA-PSS, then tighten `server_accept_spec.spl` back to require a real
CertificateVerify and encrypted server flight for the valid fixture path.

## 2026-12-17 — ARM64 Native & Pure-Simple TLS Verification (`3de75f02069`)

- Fixed Stage-2 syntax error in `src/os/crypto/p384_point.spl:313-314`, added pure-Simple `RsaPssHash.Sha384` + `rsa_pss_sha384_verify` (`os.crypto.rsa_pss`), and wired `std.common.crypto.ed25519.pure_ed25519_verify` + `os.crypto.rsa_pss.rsa_pss_sha{256,384,512}_verify` into `src/os/tls13/_CertVerify/{signature_verify.spl, der_parsing.spl}`.
- Verified on Stage-2 ARM64 LLVM ELF (`3de75f020691f0975596d99cac55b70e4906f4ea`): `pure_ed25519_{self_test,sign_from_seed_v1,verify}` + `ed25519_verify_native_checked` + OpenSSL `rsa_pss_sha{256,384,512}_verify` positive and tampered/wrong-message negative vectors pass (`B9_PURE_AOT_OK`, `RUN_RC=0`).
- Verified on `simple-seed-tip --mode=interpreter`: `os_tls_cert_chain_spec.spl` (5/5), `cert_verify_ed25519_spec.spl` (6/6), `cert_verify_ecdsa_spec.spl` (8/8), `server_accept_spec.spl` (37/37), `os_rt_ed25519_sign_spec.spl` (16/16), `os_rt_rsa_pss_verify_spec.spl` (12/12), `rsa_pss_sha256_kat_spec.spl` (7/7).
- Held at `verification_pending`: Stage-2 ARM64 LLVM build of `os.tls13.cert_verify` fails at `ld.lld` link on missing `rt_ecdsa_p256_verify_checked`, and `src/runtime/runtime_crypto_sffi_v2_impl.h` only provides `rt_ed25519_verify_checked` (missing `rt_ecdsa_p256_*`, `rt_rsa_pss_sha*_verify_checked`, `rt_ed25519_sign_*`).

## 2026-12-23 closed

The C functions named above exist now (`simple` 21780d79257). The repository split had
left out `3de75f02069`, so TLS used the Ed25519 of `os.crypto` again and
`p384_point.spl` did not parse for Stage 2. Its `os/` part is restored. Built by
Stage 2, that Ed25519 computes wrong points: it refused valid signatures and signed
wrongly. Its key generation, signing and verification now use the std implementation.

`test/03_system/os/tls_native_check.spl`, built by the admitted Stage 2 (`eefba6a212f`)
with LLVM on ARM64, passes 17 of 17 good and bad cases: certificate chain, P-256,
Ed25519, and the C-backed RSA-PSS SHA-256/384/512 and Ed25519 signing. The arithmetic in
`crypto/ed25519_ops.spl` itself is not repaired; its cause was not searched.
