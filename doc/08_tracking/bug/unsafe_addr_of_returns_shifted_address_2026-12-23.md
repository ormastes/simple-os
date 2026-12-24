# x86_64, arm64, arm32: unsafe_addr_of does not return an address

Status: OPEN for the runtimes that keep a byte in a slot of eight, and for the two "same family" points. The function and its callers were repaired on 2026-12-24.

- Kernel and user code now takes the address of the first byte from `bytes_address` in `userlib/syscall_raw.spl`, which asks the runtime (`rt_array_data_ptr`). No offset is written down any more.
- The x86_64, arm32 and up_squared runtimes no longer have `unsafe_addr_of`, because nothing calls it there. The arm64 one returns the bits unchanged; its network driver takes the array itself. It also remains on aarch64 and riscv64, and `apps/coreutils/ps.spl` still names it, which cannot be linked anyway.
- Shown in an x86_64 guest (`test/03_system/os/byte_buffer/byte_buffer.shs`): messages sent, a message received, the terminal pipes. From reading only: the exact positioned read in `kernel/fd_io.spl` (the guest has no file service, so it shows the error answer but no bytes), `list_tasks`, and the arguments and environment of a new program in `userlib/process.spl`.
- Also changed: `vmm_copy_bytes_to_phys` copies element by element on every architecture except x86_64, whose own version is unchanged. Shown on arm64 through real firmware by `arm64_image_copy` at `de87a4d261b`, which has the same code (wrong=0 before=42 after=42).
- No arm64 packet has been sent with the repaired network service: its guest has not run. The arm64 objects were read as disassembly only.
- Open: only x86_64 and hosted programs hold the bytes of a `[u8]` side by side. The other runtimes keep each byte in a slot of eight, so the kernel cannot use the address of the first byte there.
- Same family: the in-kernel syscall 84 (`baremetal_stubs.c`) returns unaligned heap memory and never writes the result pair, so `alloc_dma` in `userlib/device.spl` and in `_VirtioNet` reports physical address 0.
- Same family: `rt_is_present` in the arm64 and riscv64 `baremetal_stubs.c` still counts an `Err` as present; the x86_64 one was fixed on 2026-12-23.
