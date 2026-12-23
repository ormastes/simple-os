# arm64, riscv64, aarch64 kernels: a 64-bit integer loses its top bits as a value

Status: open. Found by reading, while the x86_64 runtime was repaired
(`a3659eb0`); not run on these kernels.

A value holds an integer in 61 bits. The hosted runtime, and x86_64 since that
repair, put a wider one in a box on the heap. These do not:

| runtime | what is wrong |
|---------|---------------|
| `riscv64/boot/baremetal_runtime_core.inc.c` | `rt_value_int` shifts by 3 and drops the top bits. The `rt_typed_words_u64_push/set/at` functions, `rt_value_unbox_int` and `rt_native_eq` (`riscv_common.h`) know no box |
| `aarch64/boot/freestanding_runtime.c` | the same in `rt_value_int`, `rt_typed_words_u64_push/set`. The comment at `rt_value_unbox_int` says that no value is lost; `rt_value_int` has lost it by then |
| `arm64/boot/baremetal_stubs.c`, `value_runtime_owner.c` | has boxes, but `DECODE_INT` in `baremetal_stubs.c` shifts without the sign (`value_runtime_owner.c` uses the shared one, corrected on 2026-12-23), and comparison, arithmetic, hash, print and conversion take the address of a box for the number |

Seen on x86_64 before the repair: wrong results from 2^60 on, and foreign heap
printed when a box was read as a text.

Order: arm64 first, then riscv64 and freestanding_runtime.c.

How: one function reads an integer value and one pair makes it, as
`rt_value_as_int`, `rt_value_int` and `simpleos_word_value` do on x86_64; readers
of text and arrays check the type of the object. i64 -1 and u64 2^64-1 are
different values.

Done when `test/03_system/os/wide_values` (or its C part) passes on each of the
three kernels, and
`test/01_unit/os/kernel/boot/x86_64_value_helpers_kinds_test.shs` has a twin for
each runtime.
