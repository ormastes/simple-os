# Legacy PCI VirtIO-net RX completion bounds

Source specification: `test/03_system/os/simpleos/feature/simpleos_virtio_net_rx_bounds_spec.spl`
Requirement: REQ-020 (executable evidence and manuals)

Run with a full Simple CLI and a module search path providing both the Simple standard library and this checkout as the `os` module.

```sh
simple test test/03_system/os/simpleos/feature/simpleos_virtio_net_rx_bounds_spec.spl --mode=interpreter
```

| Scenario | Expected result |
| --- | --- |
| Accept only IDs backed by posted DMA buffers | A 128-entry queue accepts ID 63 and rejects ID 64. A 16-entry queue accepts ID 15 and rejects ID 16. An empty queue rejects ID 0. ID 65536 is rejected before narrowing to a 16-bit ring entry. |
| Accept only a nonempty payload that fits its DMA slot and destination | Lengths of 9 and 10 bytes are rejected. An 11-byte completion gives a one-byte payload. A 2048-byte completion fits a 2038-byte destination, while a 2049-byte completion or a 2037-byte destination is rejected. |

The blocking receive, polling receive, and async receive future use the same bounds policy. An invalid descriptor ID is consumed from the used ring and dropped. A valid descriptor with an invalid length is returned to the available ring. The specification exercises the production validation functions on the host. It does not exercise DMA, IRQ delivery, or ARM64 MMIO transport.
