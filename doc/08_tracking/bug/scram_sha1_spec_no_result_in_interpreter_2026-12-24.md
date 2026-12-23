# The SCRAM-SHA-1 spec gives no result within 2400 s in the interpreter

**Status:** open, cause not measured. SCRAM-SHA-1 is not shown to work or to fail.

`test/01_unit/os/crypto/scram_sha1_rfc5802_spec.spl`, run with the Rust seed's
interpreter on 2026-12-24 (this tree with the library of release/1.0.0 at 5f669b9ee3f,
a busy machine), hit its limit of 2400 s: `timeout=1 reason=daemon-no-response`.
No check reported a wrong value. The two sibling specs passed in the same job:

| spec | result |
|---|---|
| scram_sha1_rfc5802 | no result after 2400 s |
| scram_sha256_rfc5802 | 17 of 17 in 103 s |
| scram_sha512 | 15 of 15 |

So the interpreter's speed alone does not explain it.

Likely fault, not tested: the import of `pbkdf2_sha1_bytes` does not resolve.
`crypto/scram_sha1.spl` takes it from `std.crypto.pbkdf2`, and the interpreter warns that
this module does not provide it. In the library (ormastes/simple):

- `src/lib/crypto/pbkdf2.spl` hands on only the SHA-256, SHA-384 and SHA-512 functions.
  This is the difference to the two specs that pass.
- `src/lib/common/crypto/pbkdf2.spl` declares the function without `pub` (line 1609 on
  release/1.0.0, line 1564 on main). The SHA-256 and SHA-512 functions there have no `pub`
  either, and their specs pass, so a `pub` alone would probably not repair this.

The SSH server does not use SCRAM.

To do, in the library: add the function to the names that `std.crypto.pbkdf2` hands on,
make it `pub`, raise the minor version of the pack. Then run this spec
again, and the vectors of RFC 5802 in a compiled program.
