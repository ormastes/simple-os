# File service and web service, 2026-12-25

Host: aarch64 Linux. Tested commit: ac15cbda36f0e9fe641ad1540b033daa058c937b. Interpreter of the Rust seed of ormastes/simple 25680dca932
(sha256 c0c02d58fbd3…), in the folder that `scripts/test/test_layout.shs` makes from ormastes/simple 73a18b8aa0e.

| Spec | Result | Old services |
|---|---|---|
| `test/01_unit/os/services/vfs/vfs_service_method_dispatch_spec.spl` | 5/5 | 3/5 |
| `test/01_unit/os/services/vfs/vfs_service_secret_tree_spec.spl` | 7/7 | not run |
| `test/01_unit/os/services/web/http_service_net_reconnect_contract_spec.spl` | 9/9 | see below |
| `test/01_unit/os/services/web/http_service_main_contract_spec.spl` | 1/1 | not run |
| `test/01_unit/os/multiarch/hardening_gates_spec.spl` | 18/36 | 16/36 |

Of the nine cases of the web service spec, four fail when the list of calls of the service lacks call 18. An earlier
form with seven cases failed in the three new ones on the old service; the final form was not run on it.
Neither service was run in a guest.
