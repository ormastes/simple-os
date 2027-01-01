# SimpleOS SSHD protocol feature expert

The canonical filesystem-launched server is under `src/os/apps/sshd/` and must
remain Pure Simple at the SSH protocol layer. `ChannelTable` owns channel
lifecycle and window mutation. Route received window-adjust payloads through
`apply_remote_window_adjust`; do not duplicate wire parsing in the session
loop. The v1 contract is documented in
`doc/05_design/os/ssh/ssh_channel_window_adjust_owner_v1.md`.

Do not claim filesystem exec completion from SSH framing coverage. Kernel exec
ownership, target launch evidence, and protocol verification remain separate.

Login: accounts come from `std.common.account`; passwords are Argon2id only.
Do not copy commit `e75f73ce22f` of ormastes/simple (the old `src/os` copy of
sshd) into this repository: it adds a second password format and a fallback
that compares plaintext.
All sessions of a daemon share one `SshLoginGuard`; everything before the login
has one time limit. Without a role an account can log in and do nothing, whatever its
name: `ssh-sftp` permits SFTP inside its home, so an FTP-only account has none.
An existing accounts file needs that role added. The role `ssh-shell` permits a terminal and a
shell, `ssh-exec` permits commands; roles are read at login. SimpleOS has no
user separation: a program gets the account's name and home in its environment
but is not confined to them, so either role is full trust.

**Blocker for production:** `SSH_INTERIM_PASSWORD_CHECKS_PER_BOOT`. An image
makes two password checks and then takes keys only, and anybody can use up
both. The 64 MiB of a check are now made once, at the start, where a full-size
known answer also proves them. Remove the limit when
`password_checks_probe_entry.spl` (x86_64) prints PASS on a booted image: 100
checks, the same used heap after the first and the last.

The files of SFTP are a value (`SftpFiles` in `apps/sshd/ssh_sftp_v3.spl`): the VFS on
SimpleOS (`services/sshd/sftp_vfs_files.spl`),
`hosted/sshd/linux_sftp_files.spl` on a Linux host. The latter opens step by step
below a held home (std `fs.confined_home`), so there the next paragraph does not apply.

SFTP confinement (`account/sftp_jail.spl`) is a path filter in the server, not
a right of the kernel: file operations run with the rights of the kernel. The
VFS has `stat_no_follow` but no open relative to a directory and no open
without following links, so a path is checked and then used in two steps.
Whoever can replace a folder by a link between them, for example a local
program, gets out of the home; an SFTP client cannot, because it can
only make links that point inside its home. Accounts with equal or nested homes share files; the start warns.
SFTP refuses to open a file for append.

Until the FAT32 library stores long names (lane L26), SFTP refuses every change
to a name that does not fit 8.3 (`account/sftp_names.spl`, one switch), because
a cut name can be the name of another file. FAT does not tell `abc` from `ABC`:
uploading one replaces the other, as on every FAT volume. A folder that is not
empty is not removed. The VFS service lists at most 128 names; a larger folder
gives an error, never a shortened list.
The RENAME of SFTP version 3 never replaces: the VFS would, so the server looks
first, also for a name that differs only in case. `posix-rename@openssh.com`
replaces a file by a file, for a safe update by upload, `fsync@openssh.com`,
rename. It refuses directories, and it is only as atomic as the rename of the
volume: FAT32 needs the replace of lane L26, an older library answers an error.

An SFTP answer waits for the window of the client; meanwhile requests wait too.
A channel holds at most one answer and one receive window (256 KiB). After the
client's EOF the waiting requests are still answered, then the channel closes.

`scp` works in its SFTP mode, the default since OpenSSH 9; `scp -O` is refused,
because the old protocol runs a command. Not supported: two sessions over one
shared connection (ControlMaster) and environment variables.

The host key must be readable by sshd alone. A failed chmod always refuses the
start, whatever the error says. On a FAT32 root the key and the accounts lie in
`/SYS/SECRET/SSHD` (`HOSTSEED`, `ACCOUNTS.SDN`); `ssh_host_seed_reserved` asks for
that place before anything is written. An entry loads both, calls
`vfs_state_secret_seal` and only then starts the daemon. A file is written as
`.NEW`, flushed, read back and renamed: the specs `*_power_cut_spec.spl` fail every
single write (minutes). Files in `/etc` move once; later ones are removed unread.
To change the accounts, write the file into the tree on another system.

Compiled code frees nothing it drops. A signature leaves megabytes, so each
crypto step runs between `ssh_scratch_begin` and `transient_scope_end`: results
go into arrays made before the scope, secrets are wiped before its end, and the
first use of the crypto modules (`ssh_crypto_self_test`) stays outside.

For all servers: storing a list shares it on rc.78, binding copies: wipe the
field in place, never through a name. `val k = self.key; wipe(k)` and
`val k = match ..: Ok(x): x; wipe(k)` clear a copy and leave the key;
`wipe(self.key)` and a wipe inside the match arm reach it. The same holds for a
function that wipes what it is given, such as the password pool of the library:
hand over the field itself, not a name for it. To keep a list that somebody else
goes on writing, bind it first (`var own = row`) and store `own`. The interpreter
does not share, so a test of this must be compiled natively and look at the
owner's buffer.

`ssh_channel.spl` holds the channel rules of RFC 4254 (one shell, command or
SFTP per channel, exact message lengths, no data after EOF, both sides close).
Merges removed them twice without a failing gate (e274cd33719 and fedb595252e in
ormastes/simple). `account/sshd_channel_rules_spec.spl` tests them through the
session: when it goes red after a merge, look at what the merge dropped.
A connection has one session channel at a time.

`ssh_session.spl` is one connection as a state machine: bytes go in through
`receive`, answers wait in `out`, the caller brings the clock (`tick`, `due_ms`).
It knows no socket. Two callers move the bytes:

- `services/sshd/ssh_service.spl`, the connection pump of the library (`net_service`): many
  connections at once, limits for each address, an orderly stop in which a
  transfer or command may finish. It is the only file that knows the pump. The
  host program uses it, and so will the ring-3 program on SimpleOS.
  The program for Linux is `hosted/sshd/main.spl` (guide: `doc/07_guide/app/sshd/sshd_linux.md`),
  its start conditions are in `sshd_start.spl` beside it.
- `sshd.spl`, the loop of the old kernel server: one connection
  at a time, ended after 60 s without a packet. Goes with that server.

A login has 60 s in total. Password checks run in the event loop, so one Argon2id
computation holds up every connection. They move to a thread when the library has
its password pool. A wrong password makes the next one wait: the request stays in
`held_login`, nothing sleeps, and at most eight connections wait.

Only the client asks for a rekey. The server does not start one after an amount
of data or time; it ends a session whose packet counter would come round.

In the pump every login that was checked has an audit entry, stored before the
client hears of it (`record_login`). When it cannot be stored, the client gets no
answer and the connection ends. A login turned away without a check (locked
address, too many waiting, no turn within the login time) ends the connection, and
its entry says why: `not checked: <reason>`, also when the client leaves or the
login time ends while it waits. Those entries are limited to 20 a second, and the
next one says how many were left out. An accepted login has two
entries: `login ok` of sshd, before the answer, and `auth ok` of the pump, after
it. Count logins by `login`.

`ssh_service_keep_throttle` loads the table of failed logins after `listen`
succeeded, and from then on it is saved after every login that was checked, before
the answer; when it cannot be saved the client gets none. The file and its key
(`<path>.key`) are for the owner only (0600). A volume without modes cannot hold
the key; see `doc/08_tracking/bug/sshd_secrets_on_volume_without_modes_2026-12-23.md`.

What a session keeps is made once and overwritten (`ssh_keep_bytes`), because
compiled code does not free a value that a field held before. A new field needs a
line in `reset()`: the next client uses the same session.
**Not for an open network yet:** see
`doc/08_tracking/bug/sshd_memory_grows_with_connections_2026-12-23.md`.

Failed logins: ten from one address (IPv6: one /64) lock it for 15 minutes, each
one doubles its wait. A wrong password also makes the next check of that name
wait, at most 4 s and from any address, but a name is never locked; an address
that logged in before is not delayed by the name. Keys wait for failures of
their own address only. The old kernel server forgets the table at a restart. A session may take new keys
as often as the client asks; before the login, twice.

A program launcher is plugged in at `SshDaemon.program_launcher` or `SshServer.launcher`
(`ssh_program.spl`); without one, `exec` and `shell` end with 126.
There is no built-in shell: it was removed on 2026-12-23, because its input and
output had no limit and stood in the loop of all clients.

SFTP keeps only the nine permission bits of a mode that a client sends. Eight
passwords may wait for a check, two of one address, and they are checked first
come, first served (`login_ticket`): with the longest pause of 4 s the last one has
its turn after about 32 s, inside the login time of 60 s. One whose own address has
to wait longer is passed until then. Before the tickets the first to ask got the
turn, and under load a login lost 14 turns in a row and was cut off unchecked. A
password that is refused without a charge to its address ends the connection.
A server without prepared password memory does not offer passwords.

Known limit: four addresses together can hold all eight waiting places, and take
them again with new connections as each is checked. Other passwords are then turned away without a check. Logins by key take no place and are
not turned away; they only wait while a password check runs, because checks run in
the event loop. The library's password pool takes the checks out of the loop.

Open points:
- The exchange hash, the key derivation, `sha256` and `x25519` copy the shared secret
  as they work (`_push_bytes` copies at each step). The copies are given back with the
  scratch memory of the event but not wiped. Wiping that memory when it is given back
  would cover all of them.
- A program never learns of the client's EOF: `SshProgramLauncher` has no call for it.
- `ssh_kex_core.spl` and `ssh_kex_crypto.spl` both have the exchange hash and the
  key derivation; one copy must go.
- `x86_64_sshd_autostart` has no credential provider.
- arm64 has no `rt_entropy_fill` (only `rt_rndr`), so sshd and the TLS server have no
  random numbers there: no link or an error, never weak bytes. See
  `doc/08_tracking/todo/arm64_rt_entropy_fill_2026-12-23.md`.
- Every account with a home has SFTP; there is no role for it.
- A missing table of failed logins counts as a first start: no strict window opens,
  so who can delete the file also removes the locks.

Before every landing on the SSH server, and for every new compiler, run
`test/03_system/os/sshd_hardening/before_landing.shs <library checkout> <compiler>
<work folder>`. It builds three programs natively and runs them (needs clang): are the secrets gone
from the buffers that owned them (`ssh_wiped_secrets_main.spl`), does signing leave a copy of
the host key seed in freed memory (`seed_memory.shs`), and does an event
cost no more once passwords can be checked (`event_cost_main.spl`). The CI of this
repository runs neither these nor the specs, so nothing else notices.

`test/03_system/os/sshd_hardening/host_openssh.shs` runs the session code
against the ssh and sftp clients of the host, without QEMU and without the
SimpleOS VFS; `host_build.shs` beside it builds the server natively. `sshd_accounts_entry.spl` (x86_64) is the image for the exit test
`sshd_hardening_exit.shs`; it reads the accounts from the disk.

### Which AES-GCM code runs

`crypto/aes_gcm_c.spl` decides, for both key sizes; sshd and TLS ask nowhere else.
x86_64 and riscv64 kernels run the C of `examples/simple_os/arch/shared/aes_gcm.h`,
other builds the Simple AES-128. `test/03_system/os/aes_gcm` boots both kernels and
prints the time of an SSH packet of 32768 bytes. sshd and the SSH
client offer only `aes256-gcm@openssh.com`; the AES-128 packet functions are there
but no login reaches them.

### Folder layout for the specs

The specs need this repository as `src/os` beside the library, in one real tree.
`N` is a checkout of this repository, `L` one of ormastes/simple, `T` a new folder:

```sh
mkdir -p $T/src/os $T/test $T/examples/09_embedded/simple_os $T/build/os
for d in src/lib src/runtime config scripts tools/counterpart; do
    mkdir -p $T/$d; rsync -a --delete $L/$d/ $T/$d/
done
rsync -a --delete --exclude .git --exclude /test --exclude /examples --exclude /.build $N/ $T/src/os/
rsync -a --delete $N/examples/simple_os/ $T/examples/09_embedded/simple_os/
rsync -a --delete $N/test/ $T/test/
[ -d $T/.git ] || git init -q $T
cd $T && SIMPLE_LIB=$T/src <seed> test --no-session-daemon test/01_unit/os/apps/sshd/ssh_wiped_secrets_spec.spl
```

Other layouts fail although the code is right (25 Dec 2026, 15 to 18 of 21 cases of
`sshd_event_session_spec` red):

- **Links into git checkouts** instead of copies: `variable ... not found` for a
  constant of the same file, or `ambiguous call`.
- **No `.git` at the root of the tree, or no `scripts/check/private_import_baseline.txt`
  there** (it comes with `scripts` of the library): `private fn ... is not visible`.

Such an error says nothing about the server: check the layout first.

