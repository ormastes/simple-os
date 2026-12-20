# Atomic file publication

REQ-003 covers the single-writer guest file facade. Run
`test/01_unit/os/userlib/rt_file_facade_atomic_write_contract_spec.spl`
from the SimpleOS repository root.

The two source checks enforce the order of operations. A short write
must close the descriptor and return failure before sync. A negative
sync result must close the descriptor and return failure before rename.
The sibling temporary file may remain after failure. Reboot durability
requires a separate guest test.
