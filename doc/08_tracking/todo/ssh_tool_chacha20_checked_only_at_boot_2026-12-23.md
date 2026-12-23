# ChaCha20-Poly1305 of the SSH tool is checked only by a boot program

- Where: `apps/sshd/ssh_cipher.spl` (class `SshCipher`), used by `tools/net/_SshTool`.
- The SSH server does not offer ChaCha20 and does not reach this code.
- No spec covers it. `ssh_unit_entry.spl` (x86_64) checks it on a booted image: round
  trip, changed and short packets, the sequence number. `os_ssh_spec` named the same
  checks, but could not run in this repository.
- To do: when `tools/net` moves to the library's SSH code, remove `SshCipher` with
  its ChaCha20. If the library offers ChaCha20 then, its specs belong there.
