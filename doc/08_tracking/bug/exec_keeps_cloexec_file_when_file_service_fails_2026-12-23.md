# exec keeps a close-on-exec file open when the file service does not answer

Status: OPEN.

- `_close_cloexec_fds_with_backends` ignores the result of `posix_close`. For a file, `posix_close` keeps the descriptor when the file service cannot be reached.
- The new program then inherits a file that was marked close-on-exec.
- Found 2026-12-23 while repairing `syscall_spec.spl`; its close-on-exec example uses a serial descriptor and does not cover this.
- Wanted: exec drops the descriptor whatever the service answers, and a test with an unreachable service.
