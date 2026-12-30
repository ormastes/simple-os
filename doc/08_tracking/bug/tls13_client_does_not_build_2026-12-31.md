# The TLS 1.3 client does not build in a kernel

Status: OPEN, not to be repaired here. A client for the kernel is a separate task of the library.

- Where: `tls13/_Tls13/` and `tls13/tls13_connect_hrr_p256.spl`. The server (`tls13/server.spl`) is not affected.
- User: only `examples/simple_os/arch/x86_64/tls_system_test_entry.spl`. That program does not build
  (2026-12-31, 7 files refused, compiler fb5428f32c64), so `os_tls_system_spec.spl` cannot pass.
  Two of the seven are not TLS: `init_services.spl` imports `x86_64_auth_trust_config`, which is not
  found, and `x86_64_simplebox_catalog_media_boot_v1.spl`.
- Names used without an import, all defined in `context_io.spl`: the lines with `tls13/` and
  `open` in `scripts/check/private_names_unresolved.txt`.
- `handshake.spl` also has a type error (E1003), so imports alone do not repair it.
- `_build_server_cert_verify_content` and `rt_tls13_cert_verify_ed25519`, called by `handshake.spl`,
  are defined nowhere.
- The library's TLS clients need a host. `io/quic/quic_tls13.spl` of the library has the handshake in
  pure Simple, without records over TCP.
