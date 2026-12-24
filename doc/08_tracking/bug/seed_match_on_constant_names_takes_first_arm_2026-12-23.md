# The seed takes the first arm of a match on constants' names

Status: OPEN; the network service is repaired.

`match method:` with arms `VFS_OPEN: ...`, `VFS_READ: ...` always takes the first
arm when the Rust seed runs or compiles it: the name binds the value instead of
comparing with it. With and without `case`, for constants of the same module and
imported ones. The pure Simple compiler 1.0.0-rc.78 compares, as it should.
Kernels and services are built with the seed.

In the network service every frame was taken for ARP, every IPv4 packet for ICMP
and every request for NET_SOCKET. Test: `tcp_service_spec.spl`, "connections and
datagrams through frames".

Lines of this form elsewhere, found by text search, not checked one by one:

- `services/wm/wm_service_protocol.spl`: 12 from line 138
- `services/web/http_service_main.spl`: 7 from line 240
- `services/vfs/vfs_service.spl`: 30 from line 218
- `services/device_registry/registry.spl`: 4 from line 256
- `services/pcimgr/pcimgr.spl`: 4 from line 389
- `services/evidence/verifier_owner.spl`: 6 from line 268
- `services/evidence/umbrella_admission.spl`: 1 from line 178
- `services/evidence/_verifier_owner/verifier_core.spl`: 5 from line 265
- `services/evidence/_verifier_owner/verifier_transactions.spl`: 2 from line 152
- `kernel/scheduler/server_data_launch_grant_registry.spl`: 1 from line 274
- `kernel/scheduler/architecture_kernel_root_identity_owner_v1.spl`: 1 from line 125
- `kernel/scheduler/scheduler_arm32_adoption_cleanup_owner_v1.spl`: 1 from line 150
- `kernel/scheduler/scheduler_executable_source_cleanup_owner_v1.spl`: 1 from line 92
- `kernel/scheduler/dbd_cleanup_provider_adapter_v1.spl`: 2 from line 227
- `kernel/scheduler/server_data_cleanup_reservation_owner_v1.spl`: 1 from line 281
- `kernel/scheduler/server_data_namespace_owner.spl`: 1 from line 387
- `kernel/scheduler/scheduler_pre_exit_preparation_v1.spl`: 1 from line 220
- `kernel/lifecycle/task_cleanup.spl`: 4 from line 128
- `kernel/loader/simplebox_signed_catalog_boot_ingestion_v1.spl`: 1 from line 83
- `kernel/loader/simplebox_catalog_media_boot_v1.spl`: 2 from line 266
- `drivers/virtio/virtio_net_service.spl`: 6 from line 117
- `drivers/virtio/virtio_gpu_venus_environment.spl`: 2 from line 51
- `userlib/_Window/client_methods.spl`: 4 from line 795

The seed belongs to ormastes/simple. Until it compares, write `if x == NAME:`.
