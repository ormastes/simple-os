# ChaCha20-Poly1305 of the SSH tool is checked only by a boot program

Status: CLOSED 2026-12-31, removed: `tools/net/_SshTool`, `tools/net/ssh_tool.spl` and
`apps/sshd/ssh_cipher.spl` with `SshCipher`, its ChaCha20 and its AES-256-CTR. No program used
them. The server and the client use `apps/sshd/ssh_cipher_live.spl`, which has AES-GCM only.
