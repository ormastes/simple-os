# libc malloc: give free regions back to the kernel

Status: OPEN, waits for munmap (lane L20 has the bare-exec answers).

- `libc/simpleos_malloc.c` reuses freed memory inside the program and never unmaps it. A program keeps its highest use until it ends.
- Reason: the bare-exec handler answers munmap with success and frees nothing (read 2026-12-23), and mmap hands out rising addresses only. Unmapping and mapping again would make a level program grow.
- To do once munmap frees pages or answers an error: when a free block covers a whole region larger than 1 MB, unmap it and take it out of the region table.
