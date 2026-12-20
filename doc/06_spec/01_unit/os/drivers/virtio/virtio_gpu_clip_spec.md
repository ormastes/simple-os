# VirtIO GPU rectangle clipping

Requirement: REQ-018. Executable specification: `test/01_unit/os/drivers/virtio/virtio_gpu_clip_spec.spl`.

The specification checks that an interior rectangle remains unchanged, a rectangle extending past both framebuffer edges is clipped even with maximum-sized dimensions, and empty or outside requests produce an empty result. The flush path uses this result to skip synchronization and commands for empty regions.
