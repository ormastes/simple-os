# SimpleOS malloc

The executable contract at `test/01_unit/os/libc/simpleos_malloc_spec.spl` compiles and runs `simpleos_malloc_test.c` on the host: a wrong free ends the program with a message, blocks of all sizes are joined and reused at constant cost, and malloc answers NULL at the memory limit.
