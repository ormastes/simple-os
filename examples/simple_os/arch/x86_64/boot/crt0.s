/*
 * crt0.s -- x86_64 Multiboot1 header + 32→64 bit mode switch
 *
 * Provides:
 *   1. Multiboot1 header (serial-safe, no loader framebuffer request) in .text.entry
 *   2. _start entry: sets up identity-mapped page tables, enables
 *      long mode (64-bit), loads a 64-bit GDT, jumps to spl_start
 *
 * Multiboot1 drops us in 32-bit protected mode with:
 *   EAX = 0x2BADB002 (magic)   EBX = multiboot info pointer
 *   Paging disabled, A20 enabled, GDT loaded (flat 32-bit)
 *
 * We identity-map the first 2 GiB with 2 MiB pages so the kernel
 * (loaded at 1 MiB) and all MMIO regions are accessible.
 */

/* ==================================================================
 * Multiboot1 header -- must be in first 8 KiB, 4-byte aligned
 * ================================================================== */
.section .text.entry, "ax"
.code32
.align 4

.set MB_MAGIC, 0x1BADB002
.set MB_FLAGS, 0x00000007     /* ALIGN | MEMINFO | VIDEO_MODE (linear graphics; required by UEFI Limine multiboot1) */

.global _multiboot_header
_multiboot_header:
    .long MB_MAGIC
    .long MB_FLAGS
    .long -(MB_MAGIC + MB_FLAGS)  /* checksum: 0xE4524FF7 */
    .long 0                   /* header_addr (unused, bit 16 = 0) */
    .long 0                   /* load_addr (unused) */
    .long 0                   /* load_end_addr (unused) */
    .long 0                   /* bss_end_addr (unused) */
    .long 0                   /* entry_addr (unused) */
    .long 0                   /* mode_type: 0 = linear graphics */
    .long 1024                /* framebuffer width */
    .long 768                 /* framebuffer height */
    .long 32                  /* framebuffer depth */

/* ==================================================================
 * 32-bit entry point
 * ================================================================== */
.global _entry32
_entry32:
    /* Disable interrupts */
    cli

    /* Save multiboot info (EBX) on the stack later -- preserve in ESI */
    movl %ebx, %esi

    /* Set up a temporary 32-bit stack */
    movl $_stack_top, %esp

    call boot32_serial_init
    movl $boot32_entry_msg, %esi
    call boot32_serial_puts

    /* Clear BSS */
    movl $__bss_start, %edi
    movl $__bss_end, %ecx
    subl %edi, %ecx
    shrl $2, %ecx
    xorl %eax, %eax
    rep stosl

    /* ------------------------------------------------------------------
     * Build identity-mapped page tables (2 MiB pages, first 2 GiB)
     *
     * PML4[0] -> PDPT
     * PDPT[0..3] -> PD[0..3]  (4 GiB identity map)
     * PD[0..2047] -> 2 MiB identity pages
     * PML4[1]/PDPT[256] -> high PD for OVMF/q35 MMIO near 0xC000000000
     * Maps full 4 GiB to cover VGA framebuffer at 0xFD000000.
     * ------------------------------------------------------------------ */

    /* Zero the page-table area (PML4 4K + PDPT 4K + PD 16K + high PDPT/PD 8K = 32 KiB) */
    movl $boot_pml4, %edi
    movl $8192, %ecx          /* 32768 / 4 = 8192 dwords */
    xorl %eax, %eax
    rep stosl

    /* PML4[0] -> PDPT | present | writable */
    movl $boot_pml4, %edi
    movl $boot_pdpt, %eax
    orl  $0x03, %eax           /* P | RW */
    movl %eax, (%edi)

    /* PDPT[0] -> PD+0x0000 (0-1 GiB) */
    movl $boot_pdpt, %edi
    movl $boot_pd, %eax
    orl  $0x03, %eax
    movl %eax, (%edi)

    /* PDPT[1] -> PD+0x1000 (1-2 GiB) */
    movl $boot_pd, %eax
    addl $0x1000, %eax
    orl  $0x03, %eax
    movl %eax, 8(%edi)

    /* PDPT[2] -> PD+0x2000 (2-3 GiB) */
    movl $boot_pd, %eax
    addl $0x2000, %eax
    orl  $0x03, %eax
    movl %eax, 16(%edi)

    /* PDPT[3] -> PD+0x3000 (3-4 GiB) */
    movl $boot_pd, %eax
    addl $0x3000, %eax
    orl  $0x03, %eax
    movl %eax, 24(%edi)

    /* Fill PD[0..2047] with 2 MiB identity pages (4 GiB total)
     * Each entry: addr | PS (bit 7) | RW | P = addr | 0x83 */
    movl $boot_pd, %edi
    movl $0x00000083, %eax     /* 0 MiB | PS | RW | P */
    movl $2048, %ecx
.fill_pd:
    movl %eax, (%edi)
    movl $0, 4(%edi)           /* high 32 bits = 0 */
    addl $0x200000, %eax       /* next 2 MiB */
    addl $8, %edi
    decl %ecx
    jnz .fill_pd

    /* OVMF on q35 can assign PCIe MMIO BARs above 4 GiB. Identity-map
     * 0xC000000000..0xC03FFFFFFF so the early NVMe C path can touch BAR0
     * before the full VMM installs dynamic MMIO mappings. */
    movl $boot_pml4, %edi
    movl $boot_high_pdpt, %eax
    orl  $0x03, %eax
    movl %eax, 8(%edi)         /* PML4[1] */

    movl $boot_high_pdpt, %edi
    movl $boot_high_pd, %eax
    orl  $0x03, %eax
    movl %eax, 2048(%edi)      /* PDPT[256] */

    /* ALSO alias the same 1 GiB window at the higher-half kernel VA
     * 0xFFFFC00000000000.  The identity map above is what this code has
     * always installed, but the early NVMe C path in baremetal_stubs.c
     * translates BAR0 to NVME_BAR_VIRT_BASE (0xFFFFC00000000000) before any
     * user address space exists, so it dereferenced an unmapped VA and the
     * kernel page-faulted forever at BAR0+CSTS instead of reaching L3.
     * 0xFFFFC00000000000 decodes to PML4[384], PDPT[0]; both aliases share
     * boot_high_pd, so this costs no extra page-table memory. */
    movl $boot_pml4, %edi
    movl $boot_high_pdpt, %eax
    orl  $0x03, %eax
    movl %eax, 3072(%edi)      /* PML4[384] */

    movl $boot_high_pdpt, %edi
    movl $boot_high_pd, %eax
    orl  $0x03, %eax
    movl %eax, 0(%edi)         /* PDPT[0] */

    movl $boot_high_pd, %edi
    movl $0x00000083, %eax     /* low 32 bits: 0xC000000000 | PS | RW | P */
    movl $0x000000c0, %edx     /* high 32 bits */
    movl $512, %ecx
.fill_high_pd:
    movl %eax, (%edi)
    movl %edx, 4(%edi)
    addl $0x200000, %eax
    addl $8, %edi
    decl %ecx
    jnz .fill_high_pd

    /* ------------------------------------------------------------------
     * Enable long mode
     * ------------------------------------------------------------------ */

    /* Load PML4 into CR3 */
    movl $boot_pml4, %eax
    movl %eax, %cr3

    /* Enable PAE (CR4.PAE = bit 5) */
    movl %cr4, %eax
    orl  $0x20, %eax
    movl %eax, %cr4

    /* Set LME (Long Mode Enable) in IA32_EFER MSR (0xC0000080) bit 8 */
    movl $0xC0000080, %ecx
    rdmsr
    orl  $0x100, %eax
    wrmsr

    /* Enable paging (CR0.PG = bit 31) + write protect (CR0.WP = bit 16) */
    movl %cr0, %eax
    orl  $0x80010000, %eax
    movl %eax, %cr0

    /* Now in 32-bit compatibility mode (long mode but CS is still 32-bit).
     * Load 64-bit GDT and far-jump to 64-bit code segment. */
    lgdt (gdt64_ptr)
    ljmp $0x08, $long_mode_entry

boot32_serial_init:
    movw $0x3f9, %dx
    xorb %al, %al
    outb %al, %dx
    movw $0x3fb, %dx
    movb $0x80, %al
    outb %al, %dx
    movw $0x3f8, %dx
    movb $0x03, %al
    outb %al, %dx
    movw $0x3f9, %dx
    xorb %al, %al
    outb %al, %dx
    movw $0x3fb, %dx
    movb $0x03, %al
    outb %al, %dx
    movw $0x3fa, %dx
    movb $0xc7, %al
    outb %al, %dx
    movw $0x3fc, %dx
    movb $0x0b, %al
    outb %al, %dx
    ret

boot32_serial_puts:
    lodsb
    testb %al, %al
    jz 2f
1:
    movw $0x3fd, %dx
    inb %dx, %al
    testb $0x20, %al
    jz 1b
    movw $0x3f8, %dx
    movb -1(%esi), %al
    outb %al, %dx
    jmp boot32_serial_puts
2:
    ret

boot32_entry_msg:
    .asciz "[BOOT32] entry\r\n"
boot64_entry_msg:
    .asciz "[BOOT64] entry\r\n"
boot64_idt_msg:
    .asciz "[BOOT64] idt\r\n"
boot64_start_msg:
    .asciz "[BOOT64] call _start\r\n"

/* ==================================================================
 * 64-bit code
 * ================================================================== */
.code64
boot64_serial_puts:
    lodsb
    testb %al, %al
    jz 2f
1:
    movw $0x3fd, %dx
.boot64_wait:
    inb %dx, %al
    testb $0x20, %al
    jz .boot64_wait
    movw $0x3f8, %dx
    movb -1(%rsi), %al
    outb %al, %dx
    jmp boot64_serial_puts
2:
    ret

long_mode_entry:
    movq $boot64_entry_msg, %rsi
    call boot64_serial_puts

    /* Reload data segments with 64-bit data selector */
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss

    /* Enable SSE/SSE2 — Cranelift generates xmm instructions (movq, xorpd, etc.)
     * Without this, any SSE instruction triggers #UD or #NM fault.
     *   CR0: clear EM (bit 2), set MP (bit 1) and NE (bit 5: an x87 error is
     *        an exception, not an interrupt of the old controller)
     *   CR4: set OSFXSR (bit 9), set OSXMMEXCPT (bit 10) */
    movq %cr0, %rax
    andq $~(1 << 2), %rax          /* clear CR0.EM */
    orq  $((1 << 1) | (1 << 5)), %rax  /* set CR0.MP | CR0.NE */
    movq %rax, %cr0
    movq %cr4, %rax
    orq  $((1 << 9) | (1 << 10)), %rax  /* set CR4.OSFXSR | CR4.OSXMMEXCPT */
    movq %rax, %cr4

    /* Enable CR4.SMEP (bit 20) when supported (CPUID.(EAX=07H,ECX=0H):EBX[7]).
     * Prevents supervisor-mode execution of user-mapped pages.
     * SMAP (CR4 bit 21) is deliberately NOT enabled here until kernel user_copy
     * paths bracket ring-3 memory accesses with STAC/CLAC. */
    xorl %eax, %eax
    cpuid
    cmpl $7, %eax
    jb .no_smep
    movl $7, %eax
    xorl %ecx, %ecx
    cpuid
    testl $(1 << 7), %ebx
    jz .no_smep
    movq %cr4, %rax
    orq  $(1 << 20), %rax          /* set CR4.SMEP */
    movq %rax, %cr4
.no_smep:

    /* Set up 64-bit stack */
    movq $_stack_top, %rsp

    /* IDT: every vector has its own 16-byte stub in _fault_stubs. */
    leaq _idt(%rip), %rdi
    leaq _fault_stubs(%rip), %rsi
    movl $256, %ecx
.fill_idt:
    movq %rsi, %rax
    movw %ax, (%rdi)              /* offset 15:0  */
    movw $0x08, 2(%rdi)           /* selector: code64 */
    movb $0, 4(%rdi)              /* IST = 0 */
    movb $0x8E, 5(%rdi)           /* type: interrupt gate, DPL=0, present */
    shrq $16, %rax
    movw %ax, 6(%rdi)             /* offset 31:16 */
    shrq $16, %rax
    movl %eax, 8(%rdi)            /* offset 63:32 */
    movl $0, 12(%rdi)             /* reserved */
    addq $16, %rdi
    addq $16, %rsi
    decl %ecx
    jnz .fill_idt

    leaq _idt(%rip), %rax
    movw $4095, _idt_ptr(%rip)    /* limit: 256*16-1 */
    movq %rax, _idt_ptr+2(%rip)   /* base */
    lidt _idt_ptr(%rip)
    movq $boot64_idt_msg, %rsi
    call boot64_serial_puts

    /* An image that links made-up symbols says so on every boot. */
    .weak simpleos_image_notice
    movabsq $simpleos_image_notice, %rsi
    testq %rsi, %rsi
    jz .no_image_notice
    call boot64_serial_puts
.no_image_notice:

    /* Run Simple module-global initializers before the entry point.
     * Freestanding builds have no C main wrapper to call this, so do it here.
     * Weak: skip if the linker didn't provide an aggregator. Preserve the
     * multiboot info pointer (ESI) in RBX (callee-saved) across the call. */
    .weak __simple_call_module_inits
    movl %esi, %ebx
    leaq __simple_call_module_inits(%rip), %rax
    testq %rax, %rax
    jz .skip_module_inits
    call __simple_call_module_inits
.skip_module_inits:
    movl %ebx, %esi

    /* Pass multiboot info pointer as first arg (rdi) -- zero-extend ESI */
    movl %esi, %edi

    /* Call Simple compiler entry point */
    movq $boot64_start_msg, %rsi
    call boot64_serial_puts
    call spl_start

    /* Halt if it returns */
.halt64:
    cli
    hlt
    jmp .halt64

/* Every CPU exception ends in simpleos_fault (baremetal_stubs.c), which stops
 * the kernel or ends the user program. Nothing goes on after a fault: a made-up
 * result could pass for a correct key or password.
 *
 * One instruction may fault: the store of rt_harden_text_write_trap_probe to a
 * read-only page. It is recognised by its address.
 *
 * The CPU pushes [error code,] RIP, CS, RFLAGS, RSP, SS; only the vector tells
 * whether there is an error code. The stubs push 0 where there is none, then the
 * vector.
 */
.align 16
_fault_stubs:
.set vector, 0
.rept 256
    .align 16
    .if vector != 8 && vector != 17 && vector != 21 && vector != 29 && vector != 30 && (vector < 10 || vector > 14)
    pushq $0
    .endif
    pushq $vector
    jmp _fault_handler
    .set vector, vector + 1
.endr

.align 16
_fault_handler:
    pushq %rax
    leaq .harden_text_probe_target(%rip), %rax
    cmpq %rax, 24(%rsp)           /* RIP */
    popq %rax
    je .harden_text_probe_fault
    movq %rsp, %rdi
    movq %rbp, %rsi
    pushq $2                     /* the CPU keeps DF and AC of a program */
    popfq
    fxrstor _clean_fpu_state(%rip)  /* a program may have unmasked exceptions */
    andq $-16, %rsp
    call simpleos_fault

.harden_text_probe_fault:
    movq $1, _text_probe_faulted(%rip)
    addq $2, 16(%rsp)             /* behind the two-byte store */
    addq $16, %rsp                /* vector and error code */
    iretq

/* Keyboard and mouse (IRQ 1 and 12) and the three vectors that can come without
 * a cause: 0x27 and 0x2F of the two old interrupt controllers, 0xFF of the local
 * APIC, which wants no answer. rt_x86_ps2_gates puts them into the IDT.
 *
 * The gates turn interrupts off. The frame is on the stack of the interrupted
 * code: kernel code keeps nothing below its stack pointer. A fault in the handler
 * makes a frame of its own, so simpleos_fault prints the handler's address.
 */
.align 16
.global _ps2_stubs
_ps2_stubs:
.irp vector, 0x20, 0x21, 0x27, 0x2C, 0x2F
    .align 16
    pushq $\vector
    jmp _ps2_interrupt
.endr
    .align 16
    iretq                         /* 0xFF */

.weak spl_ps2_interrupt
_ps2_interrupt:
    pushq %rbp
    movq %rsp, %rbp
    pushq %rax
    pushq %rcx
    pushq %rdx
    pushq %rsi
    pushq %rdi
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    subq $512, %rsp
    andq $-16, %rsp
    fxsave (%rsp)
    fxrstor _clean_fpu_state(%rip)
    cld
    movq 8(%rbp), %rdi
    movabsq $spl_ps2_interrupt, %rax
    call *%rax
    fxrstor (%rsp)
    leaq -72(%rbp), %rsp
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rdi
    popq %rsi
    popq %rdx
    popq %rcx
    popq %rax
    popq %rbp
    addq $8, %rsp                 /* vector */
    iretq

/* Runtime W^X probe.
 *
 * Converts the 2 MiB huge-page mapping of this code into 4 KiB pages, clears
 * RW on this probe's code page, attempts a write to that page, then restores
 * RW. _fault_handler notes the fault of that one store and goes on behind it.
 */
.global rt_harden_text_write_trap_probe
.type rt_harden_text_write_trap_probe, @function
rt_harden_text_write_trap_probe:
    pushq %rbp
    movq %rsp, %rbp
    pushq %rbx
    pushq %r12

    movq $0, _text_probe_faulted(%rip)

    leaq .harden_text_probe_target(%rip), %rax
    andq $~0x1fffff, %rax         /* the 2 MiB of this code */
    movq %rax, %r9
    shrq $21, %r9                 /* its boot_pd entry */
    leaq boot_text_pt(%rip), %rdi
    xorq %rcx, %rcx
.harden_fill_pt:
    movq %rax, %rdx
    orq $0x3, %rdx                 /* P | RW */
    movq %rdx, (%rdi,%rcx,8)
    addq $0x1000, %rax
    incq %rcx
    cmpq $512, %rcx
    jne .harden_fill_pt

    leaq .harden_text_probe_target(%rip), %rax
    movq %rax, %r12
    andq $0x1fffff, %r12
    shrq $12, %r12                 /* PT index within its 2 MiB */

    movq (%rdi,%r12,8), %rbx
    andq $~0x2, %rbx               /* clear RW for the code page */
    movq %rbx, (%rdi,%r12,8)

    leaq boot_text_pt(%rip), %rbx
    orq $0x3, %rbx
    leaq boot_pd(%rip), %rcx
    movq %rbx, (%rcx,%r9,8)        /* replace the huge PDE with the PT */
    invlpg (%rax)

.harden_text_probe_target:
    movb %al, (%rax)               /* 2-byte write; #PF should skip it */

    movq (%rdi,%r12,8), %rbx
    orq $0x2, %rbx
    movq %rbx, (%rdi,%r12,8)
    invlpg (%rax)

    movq _text_probe_faulted(%rip), %rax
    popq %r12
    popq %rbx
    popq %rbp
    ret

/* --------------------------------------------------------------------------
 * _get_kernel_start / _get_kernel_end — Simple-visible getters returning the
 * linker's _kernel_start/_kernel_end addresses as u64. Freestanding .spl
 * entries declare `extern fn _get_kernel_end() -> u64` and call it; without
 * a real definition the reference resolves to a synthesized 16-byte weak stub
 * and returns garbage, and a garbage kernel_end handed to the PMM makes it
 * hand out frames that alias kernel .bss/.heap/.stack (2026-09-24 hello-lane
 * incident: hardcoded 0x1400000 vs actual _kernel_end 0x15DDF000). A plain lea
 * of the linker symbol is the whole implementation.
 * -------------------------------------------------------------------------- */
    .section .text
    .globl _get_kernel_start
    .type _get_kernel_start, @function
    .align 16
_get_kernel_start:
    leaq    _kernel_start(%rip), %rax
    ret
    .size _get_kernel_start, . - _get_kernel_start

    .globl _get_kernel_end
    .type _get_kernel_end, @function
    .align 16
_get_kernel_end:
    leaq    _kernel_end(%rip), %rax
    ret
    .size _get_kernel_end, . - _get_kernel_end

/* ==================================================================
 * 64-bit GDT (6 segment entries + a 16-byte TSS descriptor)
 *
 * Selector layout required by MSR_STAR (Intel SDM Vol 3A §5.8.8):
 *   0x00: null
 *   0x08: kernel CS  — SYSCALL loads CS=0x08, SS=0x10
 *   0x10: kernel SS/DS
 *   0x18: empty (no 32-bit programs); the base of MSR_STAR for SYSRET
 *   0x20: user SS/DS            — SYSRET loads SS=0x23 (0x20|3)
 *   0x28: user CS 64-bit        — SYSRET 64-bit loads CS=0x2B (0x28|3)
 *   0x30: TSS (16-byte system descriptor) — filled + ltr'd by rt_x86_tss_init
 *
 * MSR_STAR value: (0x18 | 3) << 48 | KERNEL_CS << 32
 *              = 0x001B_0008_0000_0000
 *
 * The table lives in .data (writable): rt_x86_tss_init patches the TSS base
 * and limit into gdt64_tss_desc at runtime, which would #PF on a .rodata page
 * (CR0.WP is set above), and ltr $0x30 would #GP(0x30) if slot 0x30 sat
 * outside the GDTR limit.
 * ================================================================== */
.section .data
.align 16
gdt64:
    .quad 0                    /* 0x00: null descriptor */

    /* 0x08: kernel CS — 64-bit code segment, DPL=0 */
    .word 0xFFFF               /* limit low */
    .word 0x0000               /* base low */
    .byte 0x00                 /* base mid */
    .byte 0x9A                 /* access: present, DPL=0, code, exec/read */
    .byte 0xAF                 /* flags: G=1, L=1 (64-bit); limit hi=0xF */
    .byte 0x00                 /* base high */

    /* 0x10: kernel SS/DS — 64-bit data segment, DPL=0 */
    .word 0xFFFF
    .word 0x0000
    .byte 0x00
    .byte 0x92                 /* access: present, DPL=0, data, read/write */
    .byte 0xCF                 /* flags: G=1, D=1 (ignored in 64-bit mode) */
    .byte 0x00

    /* 0x18: empty. STAR counts from here (SYSRETQ takes +8 and +16), but a
     * 32-bit code segment would let a program run in compatibility mode, where
     * SYSCALL goes to CSTAR. */
    .quad 0

    /* 0x20: user SS/DS — user data segment, DPL=3 */
    .word 0xFFFF               /* limit low */
    .word 0x0000               /* base low */
    .byte 0x00                 /* base mid */
    .byte 0xF2                 /* access: present, DPL=3, data, read/write */
    .byte 0xCF                 /* flags: G=1, D=1 */
    .byte 0x00                 /* base high */

    /* 0x28: user CS 64-bit — SYSRET 64-bit target, DPL=3 */
    .word 0xFFFF               /* limit low */
    .word 0x0000               /* base low */
    .byte 0x00                 /* base mid */
    .byte 0xFA                 /* access: present, DPL=3, code, exec/read */
    .byte 0xAF                 /* flags: G=1, L=1, D=0 (64-bit) */
    .byte 0x00                 /* base high */

    /* 0x30: 64-bit TSS descriptor — 16 bytes (2 slots). Reserved here (zero,
     * so present=0) and filled at runtime by rt_x86_tss_init (baremetal_stubs.c),
     * which writes base/limit/type=0x89 (present, available 64-bit TSS) then
     * `ltr $0x30`. Kept INSIDE gdt64 and within the GDTR limit so the selector
     * actually resolves — a free-floating .bss descriptor is never seen by ltr
     * (that was the B13-era #GP(0x30): gdt64_tss_desc resolved to a weak stub
     * and slot 0x30 was beyond the limit). */
    .global gdt64_tss_desc
gdt64_tss_desc:
    .quad 0                    /* 0x30: TSS descriptor low  8 bytes */
    .quad 0                    /* 0x38: TSS descriptor high 8 bytes (base 63:32) */

gdt64_end:

.global gdt64_ptr
gdt64_ptr:
    .word gdt64_end - gdt64 - 1  /* limit */
    .long gdt64                   /* base (32-bit address, fine for < 4 GiB) */

/* ==================================================================
 * IDT — 256 entries * 16 bytes = 4 KiB, in BSS
 * ================================================================== */
.section .bss
.align 8
_text_probe_faulted:
    .quad 0

.align 4096
_idt:
    .space 4096

.section .data
.align 16
_idt_ptr:
    .word 0        /* limit (filled at runtime) */
    .quad 0        /* base  (filled at runtime) */

/* ==================================================================
 * Page tables -- 4K-aligned, in BSS
 * ================================================================== */
.section .bss
.align 4096
.global boot_pml4
boot_pml4:
    .space 4096
boot_pdpt:
    .space 4096
boot_pd:
    .space 16384   /* 2048 entries * 8 bytes = 16 KiB for 4 GiB identity map */
boot_high_pdpt:
    .space 4096
boot_high_pd:
    .space 4096    /* 512 entries * 8 bytes = 4 KiB for 1 GiB high-MMIO map */
boot_text_pt:
    .space 4096    /* 512 4 KiB entries for runtime W^X text probe */
.global boot_page_tables_end
boot_page_tables_end:

    /* FXRSTOR image: all registers zero, every exception masked. Loaded on every
     * way in from ring 3 and before a program starts. */
    .section .data
    .align 16
    .globl _clean_fpu_state
_clean_fpu_state:
    .word 0x37F                /* x87 control word */
    .skip 22
    .long 0x1F80               /* MXCSR */
    .skip 512 - 28
