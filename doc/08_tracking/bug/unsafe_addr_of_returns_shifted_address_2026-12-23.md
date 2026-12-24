# x86_64, arm64, arm32: unsafe_addr_of does not return an address

Status: OPEN for the two "same family" points. The function and its callers were repaired on 2026-12-24.

- Kernel and user code now takes the address of the first byte from `bytes_address` in `userlib/syscall_raw.spl`, which asks the runtime (`rt_array_data_ptr`). No offset is written down any more.
- The x86_64, arm32 and up_squared runtimes no longer have `unsafe_addr_of`, because nothing calls it there. The arm64 one returns the bits unchanged; its network driver takes the array itself. It also remains on aarch64 and riscv64, and `apps/coreutils/ps.spl` still names it, which cannot be linked anyway.
- Shown in an x86_64 guest (`test/03_system/os/byte_buffer/byte_buffer.shs`): messages sent, a message received, the terminal pipes. The repair of the exact positioned read in `kernel/fd_io.spl` is from reading only: the guest has no file service, so it shows the error answer but no bytes.
- Only the packed `[u8]` of x86_64 and of hosted programs has its bytes side by side. The other runtimes keep each byte in a slot of eight, so no such address is of use there.
- Same family: the in-kernel syscall 84 (`baremetal_stubs.c`) returns unaligned heap memory and never writes the result pair, so `alloc_dma` in `userlib/device.spl` and in `_VirtioNet` reports physical address 0.
- Same family: `rt_is_present` in the arm64 and riscv64 `baremetal_stubs.c` still counts an `Err` as present; the x86_64 one was fixed on 2026-12-23.
