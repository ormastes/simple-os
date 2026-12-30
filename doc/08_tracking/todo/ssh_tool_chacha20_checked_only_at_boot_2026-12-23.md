# `SshCipher` with ChaCha20-Poly1305 has no user

Status: OPEN, only the removal is left. The SSH tool, its last user, was removed on 2026-12-31.

- Where: `apps/sshd/ssh_cipher.spl` (class `SshCipher`). The export in `apps/sshd/mod.spl` and
  `ssh_cipher_bounds_hardening_spec.spl` are all that names it.
- The SSH server does not offer ChaCha20 and does not reach this code.
- To do: remove `SshCipher` with its ChaCha20. If the library offers ChaCha20 then, its specs
  belong there.
