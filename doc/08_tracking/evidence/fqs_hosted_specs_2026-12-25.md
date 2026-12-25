# Two kernel specs on an arm64 machine, 2026-12-25

Host: aarch64 Linux. Tested commit: 8912d32046afa852e15ff326c15e4c37edabc0cf. Interpreter of the Rust seed of ormastes/simple
25680dca932 (sha256 c0c02d58fbd3…).

| Spec | Result | Before |
|---|---|---|
| `test/01_unit/os/kernel/scheduler/scheduler_spec.spl` | 71/71 | 67/71 |
| `test/01_unit/os/posix/fd_io_route_spec.spl` | 12/12 | 11/12 |

Not run here: the same specs on an x86_64 machine. Their expectations for it are the old ones.
