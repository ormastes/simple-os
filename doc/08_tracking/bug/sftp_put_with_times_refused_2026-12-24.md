# SFTP: put -p and scp -p do not keep the times

Status: OPEN, P1. Seen with OpenSSH 9.6 and the server of `fa10e5a0`.

- Until the change of the relative names, `put -p <file>` ended with `dest open "...": Operation unsupported` and transferred nothing: the client names mode and times already in OPEN, and in MKDIR. Now OPEN and MKDIR take the mode and leave the times aside, as OpenSSH's server does (tried with requests of our own on 9.6). The file arrives, and the client reports the refusal that follows.
- After an upload the client sends mode and times together in FSETSTAT. FSETSTAT takes the size alone.
- Such requests are answered with "operation unsupported" and nothing is changed. Until 2026-12-24 the answer was "bad message".
- Missing: `std.nogc_sync_mut.fs.confined_home` can set a mode on an open file (`confined_chmod_file`), but no times.
- Wanted: a call for the times in the library, and mode and times together in SETSTAT and FSETSTAT.
- The other way round, `get -p` and `scp -p` from the server keep the mode but not the time: the Linux server sends no times in STAT and FSTAT (`hosted/sshd/linux_sftp_files.spl`, `times_available: false`). Wanted: send them.
