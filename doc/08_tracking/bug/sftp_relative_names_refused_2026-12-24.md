# SFTP: a plain scp to a relative name does not work

Status: OPEN, P2. Seen with OpenSSH 9.6 and the server of `fa10e5a0`.

- `scp file alice@host:name` ends with `scp: dest open "name": Permission denied`.
- scp sends the name as given, without asking for the full path first; `sftp` asks and therefore works. `_path_is_admitted` in `apps/sshd/ssh_sftp_v3.spl` refuses every name that does not begin with "/".
- Wanted: a relative name counts from the account's home, and is then judged like every other name. A spec, and scp in `host_openssh.shs`.
