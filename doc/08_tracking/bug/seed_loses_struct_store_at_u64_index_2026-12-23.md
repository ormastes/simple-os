# Seed compiler: a struct stored into `self.list[i]` is lost when `i` is a u64

Status: OPEN (P1). Owner: the compiler in ormastes/simple; found by lane L28 on 2026-12-23.

```
impl Tab:
    me put(i: u64):
        self.list[i] = One(n: 7)      # list: [One]; compiled: list[i].n keeps its old value
```

- Measured with `bin/local/simple` of 2026-12-16 (Rust seed), `native-build --backend cranelift`, host aarch64 Linux. No warning, no error. The interpreter stores it.
- Lost: a `u64` parameter as index, value written in place or from a local.
- Works: an `i64` parameter or a constant as index; numbers as elements; a single field (`self.list[i].n = 7`). A variable outside `self` was only tried with a constant index: works.
- With the hosted runtime on this host all six forms listed in the next line are lost; an `i64` index keeps the struct (`class_passing.shs`, 2026-12-23).
- **Not on the x86_64 and arm64 kernels:** built for the freestanding targets and linked with the boot C runtime of each kernel, six forms with a u64 index keep the struct (`self.a[i]`, `object.a[i]`, a global with a parameter, a loop variable, `i as u64` and `i.to_u64()`). Measured with the same seed by `test/03_system/os/class_passing/class_passing.shs`. The loss is known only with the hosted runtime, so it concerns tests that run as host programs, not kernel images.
- Not tried: other backends, riscv64, the self-hosted compiler.

What it did here: in compiled code `bind`, `listen` and `connect` in `services/netstack/socket.spl` answered success and changed nothing, so no TCP socket ever listened; the ARP table (`arp.spl`) never took a new address for a known host, never aged and never removed; UDP `unbind` kept the port. These three files now write field by field. `test/01_unit/os/services/netstack/tcp_native.shs` runs the compiled form.

Places in this repository: a search by reading found 45 on main `24ba0022` (`kernel/ipc/notification.spl`, `kernel/fs/fat32_fd_table.spl`, `kernel/net/loopback_socket.spl`, `kernel/ipc/syscall_file.spl`, `kernel/net/tcp_shim_state.spl`, `kernel/net/rt_net_socket_facade.spl`, `services/netstack`). They stay as they are: the repair belongs in the hosted runtime or the compiler.

Cause, found by lane L16: `rt_index_set` of the hosted C runtime refuses a boxed u64 index. Repair in ormastes/simple, branch `work/seed-u64-index-store-20261223`, not landed on 2026-12-23. The seed compiles the C runtime from the checkout it runs in, so host tests need a checkout with the repair, not a new seed.
