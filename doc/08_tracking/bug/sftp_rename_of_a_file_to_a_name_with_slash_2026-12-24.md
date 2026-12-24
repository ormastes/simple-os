# SFTP: renaming a file to `new/` creates `new`

Status: OPEN, P3. Found in the security reading of 2026-12-24 by reading the code (`apps/sshd/ssh_sftp_v3.spl`, `_absolute`).

- A slash behind a name asks for a folder. For a name that does not exist yet the server lets it through, because MKDIR needs that. RENAME takes the same way, so `rename note new/` makes the file `new`.
- POSIX refuses this for a file and allows it for a folder.
- No security fault: the new name is inside the account home and is judged like any other.
- Wanted: RENAME and posix-rename refuse a new name with a slash behind it when what is moved is no folder.
