# Data of a compiled TLS 1.3 session, 2026-12-25

Host: aarch64 Linux. Specs ran at cb6c9c81 in the interpreter of the Rust seed of ormastes/simple
25680dca932 (sha256 c0c02d58fbd3…). The compiled check ran at b9ed4e8d; tls13/ and the check are the
same in both commits. Stage 2 compiler: from ormastes/simple 52511d7e419 (sha256 e5941fe64de1…),
LLVM backend. No SimpleOS guest and no board.

| Bug | Command | Result |
|---|---|---|
| simpleos_tls_session_hands_over_zeros | `tls_native.shs` with the repair | PASS: 54 of 54 |
| same | `tls_native.shs` with the new checks and without the repair | FAIL: 52 right |
| same | `application_record_session_v1` spec | 18/18 |
| same | `record13_checked_seal` spec | 21/21 |

`web_tls_stream_owner` did not finish in 280 seconds and has no result here.
