# x86_64: an FS base per task, before a program gets a second thread

Status: OPEN. Owner: task switching (lane L30). Needed for two programs that run at the same time with native thread-local storage, and for threads.

- Nothing sets the FS base of a ring-3 program. The Simple runtime uses thread-local variables (event scopes, slabs); built the ordinary way its first access faults at address -0x40 (measured 2026-12-23).
- Now: `port/llvm/sysroot.shs` builds the runtime with `-femulated-tls`, and `libc/simpleos_emutls.c` keeps one copy per variable. That is right only while a program has one thread.
- To do: save and restore MSR_FS_BASE (0xC0000100) per task, let a program set its own (a system call, or CR4.FSGSBASE), set up the TLS block in `libc/simpleos_crt0.S`, build without `-femulated-tls`, delete `simpleos_emutls.c`.
- Check: `test/01_unit/os/libc/simpleos_emutls_test.c` fails with this text as soon as `pthread_create` succeeds.
