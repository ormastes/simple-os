# The riscv64 image links two C runtimes with different string layouts

**Date:** 2026-12-23
**Status:** open
**Severity:** P1 (blocks SSH on riscv64)

`examples/simple_os/arch/riscv64/boot/baremetal_stubs.c` (with its `.inc.c` files)
and `kernel/arch/riscv64/boot/freestanding_runtime.c` are both in the image, and
the linker takes the first owner of each function. Their text layouts differ.
Seen on a booted kernel (seed compiler): `"0123456789abcdef".substring(0, 1)` gives
`"8"`, because `rt_slice` reads 8 bytes too far.

x86_64 had the same defect (107 functions); there `scripts/qemu/x86_64_image.shs`
now refuses a second owner. riscv64 needs one owner per function and the same check.

Functions that both files define:

rt_alloc rt_array_concat rt_array_data_ptr rt_array_data_ptr_text rt_array_fill_span rt_array_get
rt_array_get_text rt_array_len rt_array_new rt_array_new_with_cap_u64 rt_array_push rt_array_repeat
rt_array_set rt_array_set_len_known rt_array_set_text rt_black_box rt_byte_array_new
rt_byte_array_new_len rt_bytes_to_text rt_char_from_code rt_contains rt_enum_check_discriminant
rt_enum_new rt_enum_payload rt_for_iterable rt_index_get rt_index_set rt_len rt_mmio_read_u16
rt_mmio_read_u32 rt_mmio_read_u64 rt_mmio_read_u8 rt_mmio_write_u16 rt_mmio_write_u32
rt_mmio_write_u64 rt_mmio_write_u8 rt_net_init rt_net_stats rt_net_tx_test rt_pool_safepoint
rt_raw_u64_to_string rt_slice rt_string_char_at rt_string_char_code_at rt_string_chars
rt_string_concat rt_string_data rt_string_ends_with rt_string_eq rt_string_from_byte_array
rt_string_join rt_string_len rt_string_new rt_string_split rt_string_starts_with rt_string_to_int
rt_string_to_upper rt_string_trim rt_text_to_bytes rt_thread_sleep rt_time_now_unix_micros
rt_to_string rt_tuple_get rt_tuple_new rt_tuple_set rt_typed_bytes_u8_push rt_typed_words_u32_push
rt_typed_words_u32_set rt_typed_words_u64_push rt_typed_words_u64_set rt_value_as_int rt_value_int
rt_value_to_string rt_volatile_read_u16 rt_volatile_read_u32 rt_volatile_read_u64
rt_volatile_read_u8 rt_volatile_write_u16 rt_volatile_write_u32 rt_volatile_write_u64
rt_volatile_write_u8
