# SSH client: the key file is decoded by the client's own base64 decoder

Status: OPEN, accepted for now (review of `733765c9`, 2026-12-24). Closes with `SecretBytes`.

`apps/ssh_client/ssh_user_key.spl` (`_decode`, `_base64_value`) decodes the OpenSSH private key file itself. Everything else in the client (`ssh_known_hosts.spl`) uses the library's `std.common.base_encoding.base64`.

Why it cannot use the library today: `base64_decode_bytes(encoded: text) -> [u8]` takes a text. The file is the private key; a text of it cannot be wiped, and the result is a new list the caller does not own until it returns. The client's decoder reads bytes and writes into one buffer that is wiped on every way out.

To do, in ormastes/simple together with `SecretBytes`: a strict decoder from bytes to bytes (`base64_decode_into(source: [u8], from, count, mut into) -> Result<i64, text>` or into a `SecretBytes`), no text and no list of its own. Then `ssh_user_key.spl` uses it and `_base64_value` goes.
