# sshd cannot keep its secrets on a volume without file modes

**Status:** open, for the SimpleOS step. Not part of the landing on Linux.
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
| `apps/sshd/host_key_loader.spl` `_restrict_seed`, through `ssh_host_seed_owner_only` and `ssh_host_seed_reserved` | host key | chmod or no start; `ssh_host_seed_reserved` always says no |
| `examples/simple_os/arch/x86_64/sshd_accounts_entry.spl` `_daemon` | accounts | **not checked at all** |
| ftpd, `src/app/ftpd/main.spl` `secret_text` (ormastes/simple) | accounts, password file | mode 0600 or refused |
| ftpd, `src/lib/nogc_async_mut/ftp/server.spl` `ftpd_throttle_secret` (ormastes/simple) | throttle key | mode 0600 or no start |

The saved throttle table needs no secrecy (its names and addresses are hashed
under the key), but nobody else may write it: a changed table gives fresh
attempts.

Creating the throttle key is the same code in sshd and ftpd. It moves to the
library together with the limit of audit entries, after ftpd has landed.
