# SFTP: put -p and scp -p do not work

Status: OPEN, P2. Seen with OpenSSH 9.6 and the server of `fa10e5a0`.

- `put -p <file>` ends with `dest open "...": Operation unsupported` and transfers nothing: the client names mode and times already in OPEN, and the server takes the mode alone. `put -rp` fails at MKDIR in the same way.
- After an upload the client sends mode and times together in FSETSTAT. FSETSTAT takes the size alone.
- Such requests are answered with "operation unsupported" and nothing is changed. Until 2026-12-24 SETSTAT and MKDIR answered "bad message".
- Missing: `std.nogc_sync_mut.fs.confined_home` can set a mode on an open file (`confined_chmod_file`), but no times.
- Wanted: a call for the times in the library, mode and times in FSETSTAT, and OPEN and MKDIR that take the mode and leave the times to the FSETSTAT that follows, as OpenSSH's server does.
