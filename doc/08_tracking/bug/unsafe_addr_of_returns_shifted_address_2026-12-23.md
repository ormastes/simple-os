# x86_64, arm64, arm32: unsafe_addr_of does not return an address

Status: OPEN.

- All callers declare `unsafe_addr_of(ref: any) -> u64` and use the result as an address. The boot runtimes of x86_64, arm64 and arm32 return it as a tagged number (shifted left by three). The hosted runtime and aarch64 return the bits unchanged, heap tag included.
- Callers left: `kernel/fd_io.spl`, `kernel/ipc/syscall_ipc.spl`, `kernel/memory/vmm_address_space.spl`, `kernel/socket_compat.spl`, `services/vfs/vfs_service.spl`, `services/wm/wm_codec.spl`, `services/netstack`, `drivers/virtio/_VirtioNet`, `userlib/_Window`, `apps/shell/shell_pipe.spl`, `apps/sshd/ssh_pty.spl` and others. The NVMe driver no longer uses it.
- Most add 16 to reach the bytes of a `[u8]`. On x86_64 the array object holds a pointer to its items, so that offset is wrong there even with a correct address. Decide the array rule first, then change the function and its callers together.
- Same family: the in-kernel syscall 84 (`baremetal_stubs.c`) returns unaligned heap memory and never writes the result pair, so `alloc_dma` in `userlib/device.spl` and in `_VirtioNet` reports physical address 0.
- Same family: `rt_is_present` in the arm64 and riscv64 `baremetal_stubs.c` still counts an `Err` as present; the x86_64 one was fixed on 2026-12-23.
