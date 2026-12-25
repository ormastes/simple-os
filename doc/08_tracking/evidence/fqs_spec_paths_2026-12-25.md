# Specs that looked for code in the wrong place, 2026-12-25

Host: aarch64 Linux, clang 23. Tested commit: 49cf76f2ad8d787ddbffeb76c59222c61f78788f. Interpreter of the Rust seed of ormastes/simple 25680dca932
(sha256 c0c02d58fbd3…), in the folder that `scripts/test/test_layout.shs` makes from ormastes/simple 73a18b8aa0e.

| Spec | Result | Before |
|---|---|---|
| `test/01_unit/os/services/ipc/ipc_named_port_name_pointer_spec.spl` | 2/2 | 1/2 |
| `test/01_unit/os/services/wm/wm_service_named_port_text_bytes_spec.spl` | 2/2 | 1/2 |
| `test/01_unit/os/userlib/rt_file_facade_atomic_write_contract_spec.spl` | 2/2 | 0/2 |
| `test/01_unit/os/kernel/logging/klog_hex_call_sites_spec.spl` | 1/1 | 1/1, on empty text |
| `test/03_system/os/simpleos_result_struct_unwrap_prevention_spec.spl` | 3/3 | not run |
| `test/03_system/os/simpleos_x86_64_freestanding_runtime_providers_spec.spl` | 10/10 | not run |
| `test/01_unit/os/port/simpleos_string_replace_contract_spec.spl` | 3/3 | 0/3 |
| `test/01_unit/os/port/simpleos_i686_string_literal_contract_spec.spl` | 2/2 | 1/2 |
| `test/01_unit/os/kernel/arch/arm32_runtime_value_shims_spec.spl` | 5/5 | 2/5 |
| `test/01_unit/os/kernel/arch/rtvalue64_32bit_arch_spec.spl` | 8/8 | 6/8 |

No product code changed. The C test of text replace now compiles, and runs once with a 32-bit and once with a 64-bit
text length. `check-test-paths.shs` reports a source of this repository that a test names without `src/os`: its selftest
has a case for that, and on the old specs it names all of them.
