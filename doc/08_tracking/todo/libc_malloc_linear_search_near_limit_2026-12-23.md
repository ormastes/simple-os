# libc malloc: linear search when only the own size class is left

Status: OPEN.

- `_find` in `libc/simpleos_malloc.c` takes a block from a larger size class at constant cost. When no larger class has a block, it walks the whole class of the request before it asks the kernel for memory. With many free blocks of nearly the right size that is linear per call.
- It happens mostly near the memory limit or in a program whose free memory is all of one size. The walk is on purpose: no new memory while a block fits.
- To do if it shows in a measurement: a bound on the walk while the kernel still gives memory, the full walk only after it refuses.
