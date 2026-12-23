/* ARM64 SimpleOS filesystem execution acceptance linker script.
 *
 * QEMU virt places its generated device tree at the start of RAM when using
 * the generic loader device. Keep this acceptance kernel above that reserved
 * area and let the loader set the CPU PC to ENTRY(_start).
 */

OUTPUT_ARCH(aarch64)
OUTPUT_FORMAT("elf64-littleaarch64")
ENTRY(_start)

MEMORY {
    /* QEMU virt with 2 GiB at 0x40000000; the first 2 MiB hold the device tree.
     * LENGTH reaches the end of RAM: __arm64_ram_end bounds the page pool. */
    RAM (rwx) : ORIGIN = 0x40200000, LENGTH = 2046M
}

__arm64_ram_end = ORIGIN(RAM) + LENGTH(RAM);

SECTIONS {
    .text : ALIGN(4K) {
        KEEP(*(.text.entry))
        . = ALIGN(2K);
        *(.text.vectors)
        *(.text*)
    } > RAM

    .rodata : ALIGN(4K) {
        __arm64_rodata_start = .;
        *(.rodata*)
    } > RAM

    .simple_sandbox : ALIGN(4K) {
        __simple_sandbox_start = .;
        KEEP(*(.simple.sandbox*))
        KEEP(*(.simple.mpu*))
        __simple_sandbox_end = .;
    } > RAM

    .data : ALIGN(4K) {
        __arm64_data_start = .;
        *(.data*)
    } > RAM

    /* The GOT must precede NOLOAD .bss: crt0.S copies only the image below
     * _kernel_load_end, and a later GOT would put .bss in the file as zeros. */
    .got : ALIGN(8) {
        *(.got*)
    } > RAM

    /* End of the LOADED image: crt0.S's self-relocation stub moves exactly
     * [_start, _kernel_load_end). Everything below is NOLOAD. */
    _kernel_load_end = .;

    .bss (NOLOAD) : ALIGN(4K) {
        _sbss = .;
        *(.bss*)
        *(COMMON)
        _ebss = .;
    } > RAM

    .stack (NOLOAD) : ALIGN(16) {
        _stack_bottom = .;
        . += 8M;
        _stack_top = .;
    } > RAM

    .heap (NOLOAD) : ALIGN(4K) {
        __heap_start = .;
        . += 64M;
        __heap_end = .;
    } > RAM

INCLUDE "examples/09_embedded/simple_os/arch/common/linker_arm_common.ld"

/* Total in-memory footprint (text..heap), declared in the arm64 Linux Image
 * header in crt0.S so a real bootloader reserves the full span. */
_image_size = _kernel_end - _start;
}
