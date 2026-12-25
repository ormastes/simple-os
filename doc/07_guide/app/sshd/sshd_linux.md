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
`linux_program.shs <output> <ftpd binary>` in the same folder.

- **Not released yet.** Before that: the build script moves out of `test/`.
- **Not for an open network yet:** memory grows with every login, see
  `doc/08_tracking/bug/sshd_memory_grows_with_connections_2026-12-23.md`. The start
  is refused with an address other than loopback, unless the configuration says
  `allow_open_network: true`; then there is a warning at every start.
- The host key is a file of 32 random bytes (an Ed25519 seed), mode 0600. Make it once:
  `(umask 077; head -c 32 /dev/urandom > /etc/simple/sshd.key)`. The server never makes
  or repairs it: a missing, damaged or readable key refuses the start. The raw
  seed is the only format of this first version; reading keys of OpenSSH comes later, in
  the library.
- The accounts file is the one of ftpd (`std.common.account`), mode 0600;
  `authorized_keys` holds key blobs in base64url without padding. `ftpd account` prints
  one with a password and the role `ftp`, which permits nothing here: SFTP inside the
  home needs the role `ssh-sftp`. An account may have both.
- `serve` refuses to run as root and changes no user: files belong to the user of the
  server. `check` may run as root, it only reads. For port 22 give it the capability `cap_net_bind_service`, or redirect the port.
- No shell and no command is started. For an account with the role `ssh-shell` or
  `ssh-exec` such a request ends with 126; without the role it is refused.
- One password is checked at a time, and all other clients wait for it.
- A login has 60 s in all, or the time of `limits.preauth_deadline_ms`. That is a hard limit, also when the server itself was busy
  meanwhile; it can end a login at most one round of the event loop late.
- SIGTERM, SIGINT or the stop file end it in order: running transfers have 30 s, so the
  stop takes at most 30 s. A second signal does nothing.
- The server refuses to start when the stop file is already there. Keep it in a folder
  that only its owner can write: who can make the file can stop the server. The check
  follows links, so the folder must belong to the owner of the server. The server does
  not remove the file: who made it does, in the unit of a supervisor before the start.
  Until then every start is refused with 3.
- Exit codes: 0 stopped in order, 1 failed, 2 wrong command line, 3 configuration,
  accounts, host key, stop file or root refused. After 1 a supervisor should start it again.
- Accounts and host key are read at the start only.
- `state_dir` and the folder of the audit log must not be links: every start with one is
  refused, because a new file in it could not be synced.
- `limits.max_send_queue_bytes` is what may wait for a client that reads slowly, 131072 without the
  key. Below 65536 the start is refused. Every connection keeps a buffer of this size: the line
  `memory: up to ...` at the start names the sum.
- `limits.preauth_deadline_ms` is the time for a login, 5000 to 600000, 60000 without the key.
  Below about 32000 correct passwords can be refused while somebody guesses, because their
  turn comes too late. A longer time does not let a password wait longer: after 60 s, or at
  once when its address must wait longer than that, it is refused. Keys are not affected.
- `limits.max_auth_attempts` is how many login requests one connection may send, 3 to 10, 6
  without the key. Asking for the login methods, asking whether a key is known, a signature and a
  password are one request each, so a key login needs three. A client that offers many keys needs
  more. The limit for failures from one address is another one and has no key.
- `limits.max_frame_bytes` is refused, because the size is fixed by the buffer of a session.
  The keys of `tls` are refused.
- SFTP reaches files only through the opened home folder, step by step and never through a
  link (`std.nogc_sync_mut.fs.confined_home`). A folder that is exchanged for a link during
  a transfer leads nowhere. Links in a home are listed, their text can be read, and they can
  be renamed and removed; nothing goes through them, also not when they stay inside the home.
- SFTP creates no links: `ln` gets the status "operation unsupported", whatever it names.
  Such a request is logged as denied, also a malformed one, which gets the same answer.
- Two things a local user can still do: a hard link made inside a home shows the file it
  belongs to, and the text of a link, given out on request, may name a place outside.
- What a client creates is never writable for group or others: the mode it names is
  reduced by 022, whatever the umask of the server is. A later `chmod` is applied as asked. Times cannot be set: with
  `put -p` and `scp -p` the file arrives and the client reports the refusal.
- A name without a slash in front counts from the home, as in `scp file alice@host:name`.
  `..` is resolved by text, without a look at links; a name that leads above the home is
  refused. Only the resulting name is judged: a part that a later `..` takes away again, as in
  `a\b/../note`, is not looked at.
- SFTP does not list a folder with more than 1024 entries, does not append, and shows
  neither owner nor times (owner and group read 0). `chmod` takes the permission bits only,
  of a file or folder that the server can read. It refuses names with a backslash, a control
  byte, or only dots and spaces.
- IPv6 addresses in `listen` are refused: the native runtime has no IPv6 yet.
