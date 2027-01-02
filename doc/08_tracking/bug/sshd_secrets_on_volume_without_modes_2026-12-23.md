# sshd cannot keep its secrets on a volume without file modes

**Status:** closed for the host key and the accounts (2027-01-02, see the end). Open for
the throttle key and for ftpd.
**Owners of the secret tree:** lanes L30 and L4.

FAT32 has no file modes. sshd refuses to start when it cannot protect a secret,
so today it does not start from such a volume. Until the rule below exists,
refusing is right.

## Decision (2026-12-23)

On SimpleOS the host key, the throttle key and the accounts lie in a tree that
only the service's own signed rights may open. The kernel checks that, not a
file mode. The question becomes "protected by its mode OR by the secret tree of
the system". One library function answers it for all servers. That a volume has
no modes is never a yes, and neither is an error of chmod.

## Who has to ask that function

| caller | secret | today |
|---|---|---|
| `services/sshd/ssh_service.spl` `_throttle_secret` | throttle key | mode 0600 or no start |
| `apps/sshd/host_key_loader.spl` `_restrict_seed`, through `ssh_host_seed_owner_only` and `ssh_host_seed_reserved` | host key | in `/SYS/SECRET/SSHD` on FAT32; elsewhere chmod or no start |
| `examples/simple_os/arch/x86_64/sshd_accounts_entry.spl` `_daemon` | in `/SYS/SECRET/SSHD`, by `sshd_accounts_load` |
| ftpd, `src/app/ftpd/main.spl` `secret_text` (ormastes/simple) | accounts, password file | mode 0600 or refused |
| ftpd, `src/lib/nogc_async_mut/ftp/server.spl` `ftpd_throttle_secret` (ormastes/simple) | throttle key | mode 0600 or no start |

The saved throttle table needs no secrecy (its names and addresses are hashed
under the key), but nobody else may write it: a changed table gives fresh
attempts.

Creating the throttle key is the same code in sshd and ftpd. It moves to the
library together with the limit of audit entries, after ftpd has landed.

## Seen in a boot (2026-12-25)

The image of `sshd_accounts_entry.spl`, booted in QEMU (UEFI firmware, FAT32 disk
on NVMe, no board), reads the accounts and then stops with "cannot restrict SSH
host key /etc/hostseed to its owner". This is the refusal described above. Until
the secret tree exists, `sshd_hardening_exit.shs` cannot log in to this image.

The refused start leaves an empty `/etc/hostseed`, because the file is created
before its mode is set. By the code, the next start then reports a damaged key,
which hides the real reason.

## Repaired (2027-01-02)

`HOSTSEED` and `ACCOUNTS.SDN` lie in `/SYS/SECRET/SSHD`. sshd asks for that place before
it writes, loads both and closes the road before it listens. The former files in `/etc`
move there; an empty `/etc/hostseed` is removed. The image of `sshd_accounts_entry.spl`
starts from FAT32 and keeps its key over a restart:
`test/03_system/os/sshd_hardening/sshd_secret_files_boot.shs` (QEMU, UEFI firmware, no
board). No image of arm64 or riscv64 starts this server with accounts from the disk.
