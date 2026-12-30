ENTRY(_entry32)

SECTIONS
{
    . = 0x100000;
    _kernel_start = .;

    .text ALIGN(4K) :
    {
        KEEP(*(.text.entry))
        KEEP(*(.multiboot))
        *(.text)
        *(.text.*)
    }
    PROVIDE(_entry32 = ADDR(.text) + 48);
    _start = _entry32;

    .rodata ALIGN(4K) :
    {
        *(.rodata)
        *(.rodata.*)
    }

    .data ALIGN(4K) :
    {
        *(.data)
        /* The variables of Simple modules, 8 bytes each, which the compiler aligns
         * to 1. The heap collector reads aligned words only. */
        . = ALIGN(8);
        *(.data.subsection)
        *(.data.*)
    }

    .bss ALIGN(4K) :
    {
        __bss_start = .;
        *(COMMON)
        *(.bss)
        . = ALIGN(8);
        *(.bss.subsection)
        *(.bss.*)
        __bss_end = .;
    }

    .heap ALIGN(4K) (NOLOAD) :
    {
        __heap_start = .;
        . = . + 16M;
        __heap_end = .;
    }

    .stack ALIGN(4K) (NOLOAD) :
    {
        . = . + 8M;
        _stack_top = .;
    }

    _kernel_end = .;

    /DISCARD/ :
    {
        *(.comment)
        *(.eh_frame)
        *(.note*)
    }
}
