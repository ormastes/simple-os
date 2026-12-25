# Data sets and queues belong to the program that creates them, 2026-12-25

Tested commit: 061068b4ff05f3f42746416e335c2bacfd58ff16. Host: Linux aarch64. The specs run in the interpreter of the Rust seed (sha256 c0c02d58fbd3).

| Spec | With the change | Without it |
|---|---|---|
| `test/01_unit/os/kernel/ipc/syscall_sosix_share_spec.spl` | 14/14 | 10/12 with the 12 cases of the first version: the creator gets -1 from the first call on its data set. The last two cases failed on that first version of the change |
| `test/01_unit/os/kernel/ipc/syscall_mmap_spec.spl` | 18/18 | not run |
| `capability_spec` 25/25, `process_queue_spec` 9/9, `shared_dataset_spec` 7/7, `syscall_spm_cases_spec` 12/12, `secret_tree_every_call_spec` 3/3 | pass | not run |

For the run without the change only the number that the right to create names was changed in the old kernel, because the spec uses the new one.
No guest program uses these calls, so none was run in a guest.
