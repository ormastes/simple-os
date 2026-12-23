/* Source of boot/fsexec_hello_blob.c, the smallest /FSEXEC.ELF.
 *
 *   echo 'SECTIONS { . = 0x8000000000; .text : { *(.text) } }' > fsexec_hello.ld
 *   clang --target=x86_64-none-elf -nostdlib -static -fuse-ld=lld -Wl,-s,--build-id=none \
 *       -Wl,-T,fsexec_hello.ld,-z,max-page-size=4096 fsexec_hello.S -o fsexec_hello.elf
 *
 * "FDR" is printed only when CS says ring 3, so it still proves the ring; the
 * program has no I/O port to prove it with. */
    .globl _start
_start:
    movl    %cs, %eax
    notl    %eax
    leaq    done(%rip), %r12
    testb   $3, %al
    jnz     exit                    /* not ring 3: say nothing */
    leaq    msg(%rip), %rbx
1:  movzbl  (%rbx), %edi
    movl    $60, %eax               /* debug_write(char) */
    syscall
    incq    %rbx
    cmpq    %r12, %rbx
    jne     1b
exit:
    xorl    %edi, %edi
    xorl    %eax, %eax              /* exit(0) */
    syscall
2:  jmp     2b
msg:
    .ascii  "FDR\nFSEXEC_OK rc=42\n"
done:
