# x86_64: open points of the 64-bit integer repair

Status: OPEN. From the review of `9e7031a1`; by reading, none was seen in a run.
Files are in `examples/simple_os/arch/x86_64/boot/` unless named.

1. `[0u64; n]` goes through `rt_array_repeat`, which makes tagged slots, not plain words. Normal reads and writes test the flag. In a loop such as `while i < a.len()` the Rust seed may read through a pointer taken before the loop, with no test (`rt_typed_words_u64_raw_data_at`, `lowering_expr_struct.rs`), and would get the value times 8. Such arrays are in std `crypto/argon2.spl` and `kernel/lifecycle/device_mapping_resources.spl`. No loop that does this was looked for. Red test: fill `[0u64; 16]`, read it in such a loop. Repair: the runtime is told the element type, or the compiler tests the flag before the loop.
2. An untyped `false` pushed into a [u64] stores 2: `rt_value_as_u64(19)` is 19 >> 3.
3. `rt_clear` and `rt_collection_remove` write nil, the word 3, into freed word slots. It shows only if the length is raised again without a push.
4. `[u64].contains(-1)` finds 2^64-1. It must be false: the two are different values.
5. `int_to_string` and `core_int_to_str` in `primitives.c` use `DECODE_INT` and would print the address of a box. No caller was found: delete them, or use `rt_value_as_int_wide`.
6. `rt_rdtsc_real` returns a tagged value while its callers declare i64, so they see 8 times the ticks. This is older than the repair.
7. std's SHA-512 keeps its words in [i64], which is not packed in the kernel. Each wide word stored there makes a box that is never freed, so a hash costs heap per block. Wanted: packed [i64], or no growth per started signed program.
8. `kernel/runtime_checks/signed_program.spl` gives the program's hash as text. It does not show that the loader hashes the real bytes of a program. Not tried there: an unknown key, a wrong root hash, a missing signature, and S plus the group order. Its bit test flips 4 bits in the first byte of each word of one block.
