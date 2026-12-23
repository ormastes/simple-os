# SSH server on Linux (`hosted/sshd`)

```
sshd check --config sshd.sdn
sshd serve --config sshd.sdn --stop-file /run/sshd.stop
```

```
listen: ["127.0.0.1:2222"]
state_dir: "/var/lib/sshd"
host_key: "/etc/simple/sshd.key"
auth:
  accounts: "/etc/simple/accounts.sdn"
audit:
  path: "/var/log/sshd-audit.log"
```

Build: `ENTRY=src/os/hosted/sshd/main.spl test/03_system/os/sshd_hardening/host_build.shs
<library checkout> <simple compiler> <work folder> <output>`. Test of the program:
`linux_program.shs <output>` in the same folder.

- **Not released yet.** Before that: a role for SFTP, file access that checks and uses a
  path in one step, and its own file layer instead of the one of the tests.
- **Not for an open network yet:** memory grows with every login, see
  `doc/08_tracking/bug/sshd_memory_grows_with_connections_2026-12-23.md`. An address
  other than loopback gives a warning at every start.
- The host key is a file of 32 random bytes (an Ed25519 seed), mode 0600. Make it once:
  `(umask 077; head -c 32 /dev/urandom > /etc/simple/sshd.key)`. The server never makes
  or repairs it: a missing, damaged or readable key refuses the start. The raw
  seed is the only format of this first version; reading keys of OpenSSH comes later, in
  the library.
- The accounts file is the one of ftpd (`std.common.account`), mode 0600;
  `authorized_keys` holds key blobs in base64url without padding. `ftpd account` prints
  one with a password; its role `ftp` means nothing here. Every enabled account with a
  key or password that is in the file has SFTP inside its home, also one meant for FTP only.
- The server refuses to run as root and changes no user: files belong to the user of
  the server. For port 22 give it the capability `cap_net_bind_service`, or redirect the port.
- No shell and no command is started: `shell` and `exec` end with 126, or are refused
  without the roles `ssh-shell` and `ssh-exec`.
- SIGTERM, SIGINT or the stop file end it in order: running transfers have 30 s.
- Exit codes: 0 stopped in order, 1 failed, 2 wrong command line, 3 configuration,
  accounts or host key refused. After 1 a supervisor should start it again.
- Accounts and host key are read at the start only.
- `limits.preauth_deadline_ms`, `limits.max_frame_bytes`, `limits.max_send_queue_bytes` and
  `limits.max_auth_attempts`
  have no effect: sshd has its own login limits, the others follow from the buffers of a
  session. The keys of `tls` are refused.
- SFTP checks a path and then uses it, in two steps. Who can change folders in a home as
  another local user can win that race: homes must be writable by the user of the server only.
- IPv6 addresses in `listen` are refused: the native runtime has no IPv6 yet.
