# Servers use the socket calls of a program, 2026-12-25

Host: aarch64 Linux. Tested commit: 6a03c347473b91b95591e903562c07ea809d7c11. Specs ran in the interpreter of the Rust
seed of ormastes/simple 25680dca932 (sha256 c0c02d58fbd3…). The x86_64 kernel is built by the same seed and
boots from UEFI firmware (OVMF) in QEMU without hardware acceleration. No board.

| What | Command | Result |
|---|---|---|
| socket functions for tls13 and dbd in a program | `rt_net_facade` spec | 8/8 |
| answers of the network service | `net_service_requests` spec | 11/11 |
| HTTP service with a silent client | `http_service_net_reconnect_contract` spec | 4/4 |
| certificate and key of the database server | `dbd_filesystem_provisioning` spec | 8/8 |
| netcat | `netcat_listen` spec | 4/4 |
| TLS modules as native Linux code, compiler Stage 2 (sha256 e5941fe64de1…) | `tls_native.shs` | 57 of 57 |
| x86_64, a user program and a host over TCP | `net_send.shs` | 6000 bytes sent unchanged, 5000 read, end seen |

Not run: the server program for SimpleOS, which does not build yet
(simpleos_server_program_does_not_build_2026-12-24, open), and the same on arm64 or riscv64 guests.
