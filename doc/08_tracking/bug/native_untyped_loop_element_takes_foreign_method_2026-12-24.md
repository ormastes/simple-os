# Compiled code calls `to_i64` of an unrelated struct on the bytes of an untyped loop

Status: OPEN (P1, compiler). Found 2026-12-24 in the first boot of `tcp_client_probe_entry.spl`; compiler `bin/local/simple` of 2026-12-16.

`for b in crypto_entropy_bytes(32).unwrap_or([]): _digits(b.to_i64())` printed 32 zeros. The disassembly calls `VfsFileSize.to_i64` (`services/vfs/vfs_boot_state.spl`) for `b`: the type of the element is not known, and the compiler takes a method of that name from anywhere instead of refusing. The bytes themselves were right.

- Way around: bind the array with its type first (`val drawn: [u8] = ...`), as the probe does now.
- Looked for others: in that image nothing else calls this method. The secret of TCP goes through a parameter with a type and is not hit.
- Repair in ormastes/simple: an error when the receiver's type is unknown and the method belongs to a struct.
