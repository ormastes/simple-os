# x86_64: NVMe start-up depended on where the kernel heap begins

Status: verification pending. Fixed 2026-12-23.

- Symptom: a desktop kernel whose heap starts 13 MB lower stopped after `NVMe: controller disabled`, with no message. The same source with the old heap position booted.
- `nvme_alloc_dma` read the result of syscall 84 through `unsafe_addr_of`, which on x86_64 returns the address times eight. The in-kernel syscall never writes that result, so the driver took whatever was at the wrong address for the physical address of its queue. When that was zero it fell back to a page-aligned allocator and worked.
- Alignment was checked only for buffers of a page or more; the admin queues are smaller. `nvme_queue_resources` refused them later.
- The refusal was lost: `rt_is_present` counted an `Err` as present, so `if not r.?: return r` went on to unwrap it. The hosted runtime counts `Err` as absent.
- The panic was silent: it called `serial_puts`, which in a linked kernel is the Simple function of that name and does not take a C string.
- Fix: the driver uses a `[u64; 2]` result pair and requires page alignment for every size; `rt_is_present` in `freestanding_value_registry_impl.h` treats `Err` as absent; the panic writes to COM1 itself.
- Test: `test/01_unit/os/kernel/arch/x86_64_enum_variant_result_contract_test.shs` fails without the runtime fix. The boot was compared with OVMF pflash under QEMU TCG: 54 serial lines before, the same 241 as the old kernel after.
- Not shown: a run on a physical board.
