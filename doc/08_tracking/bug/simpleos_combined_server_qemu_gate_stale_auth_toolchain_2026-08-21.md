# Combined SimpleOS server QEMU gate uses stale authority

Status: wait-verify

`scripts/check/check-simpleos-servers-qemu.shs:25` selects the Rust seed and
its SSH probe later uses the hardcoded password `simpleos`. Both contradict the
current production contract: target evidence must use an admitted pure-Simple
compiler, and `src/os/apps/sshd/ssh_session_auth.spl` exposes configured
public-key authentication rather than hardcoded password admission.

Unblock by replacing the build input with a provenance-admitted Simple binary,
injecting an ephemeral authorized public key through the configured credential
owner, removing password/`sshpass` use, and adding live HTTP H1 rejection plus
SSH auth/channel/SFTP transcript checks. Until then this wrapper is diagnostic,
not production protocol PASS evidence.


---

## Lane disposition 2026-11-13 (p3-misc-b)

SimpleOS release/admission/artifact-blocked item per in-file status; requires the SimpleOS target-artifact pipeline and owner lanes this Windows seed lane cannot run. No change from this lane.

## Fix & Host Verification Status (2026-11-29)

Status: wait-verify

- **Code fixes:**
  - `examples/09_embedded/simple_os/arch/x86_64/servers_entry.spl`: replaced unconfigured `SshDaemon.new(22)` with `SshdCredentialProvider.new(...)` and `SshDaemon.new_with_provider(22, ssh_provider)` reading ephemeral credentials from `build.os.generated.servers_ssh_credentials`.
  - `scripts/check/check-simpleos-servers-qemu.shs`: removed Rust seed fallback and `sshpass`/password auth; added `simple_compiler_select` (`x86_64-unknown-none`), ephemeral `ssh-keygen -t ed25519` credential generation, negative non-pubkey auth rejection, authorized Ed25519 + SFTP channel checks, HTTP H1 missing-`Host`/bad-version rejection checks, and `--self-test`.
- **Host verification:** `sh scripts/check/check-simpleos-servers-qemu.shs --self-test` PASS.
- **Pending:** live QEMU boot against `qemu-system-x86_64` (not installed on host).

## 2026-12-08 ARM64 Linux verification (A3-V3)

- **Status:** `wait-verify`
- `sh scripts/check/check-simpleos-servers-qemu.shs --self-test`: PASS.
- Pending: live `qemu-system-x86_64` guest boot and HTTP/SSH/SFTP probes (`qemu-system-x86_64` not installed on `thor`).
