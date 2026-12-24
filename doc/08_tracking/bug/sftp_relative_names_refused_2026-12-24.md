# SFTP: a plain scp to a relative name does not work

Status: P1. Repaired on 2026-12-24 with a spec and `host_openssh.shs`. Seen with OpenSSH 9.6 and the server of `fa10e5a0`.

- `scp file alice@host:name` ends with `scp: dest open "name": Permission denied`.
- scp sends the name as given, without asking for the full path first; `sftp` asks and therefore works. `_path_is_admitted` in `apps/sshd/ssh_sftp_v3.spl` refuses every name that does not begin with "/".
- Repair: the server makes the names of a request absolute in one place, before it looks at the request. A relative name counts from the account's home; its empty and "." parts go, ".." stays and is refused, also when it would stay inside. Then every name is judged as before. "~" is an ordinary name for the server; scp takes "~/" off itself.
- Also repaired: a slash behind a folder, as in `scp file alice@host:/home/alice/box/`.
- Not changed: the names of a link request must still be absolute, because of `sftp_symlink_order_of_openssh_2026-12-24.md`.
