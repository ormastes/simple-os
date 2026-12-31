# Find runtime functions that a kernel does not have before a new compiler calls them

**Date:** 2026-12-31. **State:** open.

Nothing compares the `rt_*` functions that a compiler can call with those that the boot
files of each kernel define, so `rt_array_clone` was missing on five of them until a
kernel was built. Add that comparison to `scripts/check`, or run
`test/01_unit/os/kernel/arch/core_runtime_32bit/run.shs` in CI for riscv32, x86_32 and arm32.

The CI job has to wait for 1.0.0-rc.92: rc.87, which CI uses, does not compile the riscv32
and arm32 test kernels and does not call `rt_array_clone`.

## What ordinary code needs and the kernels lack (2026-12-31)

One program with numbers, texts, lists, dictionaries, structs, enums, options and closures,
compiled for bare arm64 by a self-hosted compiler of 31 December, refers to 80 `rt_*`
functions; rc.87 refers to 75. The names that no boot file and no exported Simple function of
`kernel/arch/<kernel>` defines:

| Kernel | Missing |
|---|---|
| arm64, x86_64 | `rt_reverse_mut`; x86_64 also `rt_raw_f64_to_string` |
| riscv64 | `rt_array_index_of`, `rt_closure_func_ptr`, `rt_closure_get_capture`, `rt_closure_new`, `rt_closure_set_capture`, `rt_dict_remove`, `rt_println`, `rt_raw_bool_to_string`, `rt_raw_f64_to_string`, `rt_reverse_mut`, `rt_slice_text_bytes`, `rt_sort`, `rt_string_parse_int`, `rt_text_cmp_any`, `rt_unwrap_or_trap` |
| arm32 | dictionaries except `rt_dict_new`, `rt_array_free`, `rt_array_join_any`, `rt_println`, `rt_raw_bool_to_string`, `rt_raw_f64_to_string`, `rt_reverse_mut`, `rt_sort`, `rt_string_find`, `rt_strlen`, `rt_text_cmp_any`, `rt_value_float` |
| x86_32, riscv32 | all of dictionaries and tuples, sorting, most text functions |

Added on the same day, for all kernels that lacked them: `rt_value_u64_compact`,
`rt_value_is_unit`, `rt_string_index_char`, `rt_value_is_nil` and `rt_any_cast_int_checked`; for
riscv64 also `rt_value_float` and `rt_array_free`; for the three 32-bit kernels
`rt_value_as_u64`, `rt_free`, `rt_object_unscoped` and `rt_object_release_ok`. `rt_string_eq` is still missing on riscv32.

Missing in all kernels, for the next change: `rt_any_cast_float_checked`; and `rt_math_cbrt`,
`exp`, `log`, `log2`, `log10`, `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `sinh`, `cosh`,
`tanh`, `pow`, `atan2` and `hypot`, which ordinary code can call after ormastes/simple #22591.

`rt_any_cast_int_checked`: a unit value (`5_km`) inside `any` gives its number in the hosted runtime; here it
gives the address of the object. A NaN gives 0 in both.

No kernel has `rt_rc_release_value`, `rt_rc_retain` or the other `rt_rc_*` functions. They are
called only with `SIMPLE_NATIVE_TEXT_RC=3`, which is off by default. The check must also report
every `rt_rc_*` name that appears, so that a changed default is seen.

A kernel that uses one of the missing ones does not link. The check could be such a program,
with a function that changes its own copy of a struct with a list: compile it for each kernel's
target and compare `llvm-nm -u` of its objects with this table. A search for names in the compiler's source is no good for it: it finds 304 names,
and most of them never reach a kernel.
