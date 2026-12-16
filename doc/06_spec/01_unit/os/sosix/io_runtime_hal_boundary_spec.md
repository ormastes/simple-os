# SOSIX I/O runtime HAL boundary

Run `bin/simple test test/01_unit/os/sosix/io_runtime_hal_boundary_spec.spl --mode=interpreter` from the repository root.

The three examples read the live read/write, shared state and compatibility
sources. They require serial input and output through the console adapter,
descriptor routing and request allocation in the state module, and a
compatibility wrapper that delegates allocation. Each file must also be
free of the selected direct x86 port and CR3 calls. Missing sources fail
the positive checks. This is a source contract only.
