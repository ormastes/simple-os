# SFTP: new directories and files could be writable for everybody

Status: P1. Repaired on 2026-12-24; two points open, see the end.

- Found by the check of the SimpleOS SFTP client against `host_sshd`: a new directory was `drwxrwxrwx`.
- Cause: MKDIR without a mode took 0777, and a mode that the client named, for a file or a directory, was set exactly with chmod after the creation, which bypasses the umask. OpenSSH's `sftp` names a mode on every `mkdir` and `put`, so the stock client was affected too.
- Seen with OpenSSH 9.6 and the server of `fa10e5a0`: `mkdir` left 0777 and `put` of a file with mode 0666 left 0666. (`put -r` ends with a chmod that the client sends itself, so a folder of mode 0777 has 0777 with OpenSSH's server too.)
- Reach: another local user could write there when the folders above let them through.
- Repair, on Linux: what a create request names is reduced by 022, whatever the umask of the server is; without a mode a directory gets 0755. A later SETSTAT is applied as asked.
- Not changed: directories that already exist keep their modes. `find <home> -perm /022` shows them.
- Checks: `sshd_sftp_files_spec.spl`, and with the stock client `host_openssh.shs`.
- Open: a directory for which the client asks less than 0755, such as 0700, exists with 0755 less the umask of the server until the chmod that follows. The library's `confined_mkdir` takes no mode yet.
- Open: a stricter umask of the operator is bypassed. Under umask 077 a new directory still gets 0755, and a file whose mode the client names gets that mode less 022. OpenSSH's server applies the umask. Wanted: create with the mode and change nothing afterwards.
