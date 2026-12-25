# Services answer each request with its own handler, 2026-12-25

Host: aarch64 Linux. Tested commit: eea9c5b71c1c558e2838ea64d2387911647af9c8. Specs ran in the interpreter of the Rust
seed of ormastes/simple 25680dca932 (sha256 c0c02d58fbd3…), which has the fault that these changes avoid.

| What | Command | Result | Before |
|---|---|---|---|
| file service: every request, and the handle that a client gets | `vfs_service_method_dispatch` spec | 4/4 | 0/2; the case with three open files wrote to the third for the first |
| NVFS session errors | `nvfs_mount_session_owner_v1` spec | 6/6 | 2/6 |
| handles of the VFS layer, secret tree | `vfs_service_handle_routing`, `vfs_service_secret_tree` specs | 7/7, 7/7 | |
| names of the NVMe generation errors | `nvme_device_generation_authority_v1` spec | 6/6 | did not parse; 5/6 with only the colon |

A probe with the same kind of match printed the right answers when the self-hosted compiler
(sha256 e5941fe64de1…) built it, so only builds by the seed were wrong.
Not run: the device registry, the PCI manager and the network driver, which have the same change but no
spec for their dispatch; and no service in a guest.
