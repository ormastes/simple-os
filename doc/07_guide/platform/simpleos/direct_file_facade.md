# SimpleOS direct file facade

The [userland file facade](../../../../userlib/rt_file_facade.spl) binds the
SMF runtime file entrypoints to the SimpleOS direct file syscalls. The current
kernel open path uses FAT32 descriptors.

- `rt_file_size` scans to EOF, counting bytes without retaining contents. It
  returns -1 when open or read fails or the file exceeds the 1 MiB guest limit.
- `rt_file_read_text_at_checked` reads through the requested range using
  bounded sequential reads. It returns nil on failure and empty text for a
  valid empty range. Reads stop at EOF or the 1 MiB guest limit and a short
  successful syscall read can be followed by further reads. A runtime text
  conversion that cannot represent the complete range returns nil.
- `rt_file_read_text_at` is the compatibility entrypoint that maps a failed
  checked read to empty text.

The cap bounds each individual scan. A size call and a separate range call
open their own descriptors. Callers that require a consistent view across
both calls must prevent concurrent modifications.
