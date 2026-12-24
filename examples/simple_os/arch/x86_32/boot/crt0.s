/*
 * crt0.s -- x86_32 (i686) Multiboot1 header + 32-bit protected mode entry
 *
 * Provides:
 *   1. Multiboot1 header in .text.entry
 *   2. _entry32: sets up stack, zeroes BSS, calls _start
 *
 * Multiboot1 drops us in 32-bit protected mode with:
 *   EAX = 0x2BADB002 (magic)   EBX = multiboot info pointer
 *   Paging disabled, A20 enabled, GDT loaded (flat 32-bit)
 *
 * No long mode transition needed -- stays in 32-bit protected mode.
 */

/* ==================================================================
 * Multiboot1 header -- must be in first 8 KiB, 4-byte aligned
 * ================================================================== */
.section .text.entry, "ax"
.code32
.align 4

.set MB_MAGIC, 0x1BADB002
.set MB_FLAGS, 0x00000007     /* page-align modules, memory map, video mode */

.global _multiboot_header
_multiboot_header:
    .long MB_MAGIC
    .long MB_FLAGS
    .long 0xE4524FF7          /* checksum: -(magic + flags) & 0xFFFFFFFF */
    /* Address fields: unused for ELF images (flag bit 16 is clear), but they
     * hold the place of the video fields that flag bit 2 requests. */
    .long 0, 0, 0, 0, 0
    .long 0                   /* mode_type: linear framebuffer */
    .long 1024                /* width */
    .long 768                 /* height */
    .long 32                  /* depth */

/* ==================================================================
 * 32-bit entry point
 * ================================================================== */
.global _entry32
_entry32:
    /* Disable interrupts */
    cli

    /* Preserve Multiboot handoff registers across BSS clearing. */
    movl %eax, %edx
    movl %ebx, %esi

    /* Compiled Simple code moves 8-byte values through SSE registers: clear CR0.EM, set
     * CR0.MP and CR4.OSFXSR/OSXMMEXCPT. Without that the first one is an invalid opcode. */
    movl %cr0, %eax
    andl $~0x4, %eax
    orl $0x2, %eax
    movl %eax, %cr0
    movl %cr4, %eax
    orl $0x600, %eax
    movl %eax, %cr4

    /* Set up 32-bit stack */
    movl $_stack_top, %esp

    /* Zero BSS */
    movl $__bss_start, %edi
    movl $__bss_end, %ecx
    subl %edi, %ecx
    shrl $2, %ecx
    xorl %eax, %eax
    rep stosl

    /* Call C _start(multiboot_magic, multiboot_info) */
    subl $8, %esp             /* the stack is 16-byte aligned at the call */
    pushl %esi
    pushl %edx
    call _start

    /* Halt if it returns */
.halt:
    cli
    hlt
    jmp .halt

/* ==================================================================
 * BSS: stack
 * ================================================================== */
.section .bss
.align 4096
