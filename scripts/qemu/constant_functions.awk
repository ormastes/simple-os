# Reads clang assembly for x86_64 and prints the functions that only return a
# constant or their first argument, each with W (weak) or T. Used by x86_64_image.shs.
/^\t\.weak\t/ { weak[$2] = 1; next }
/^\t\.type\t.*,@function/ { name = $2; sub(/,.*/, "", name); next }
name != "" && index($0, name ":") == 1 { body = 1; next }
/^\t\.cfi_endproc|^\t\.size/ { name = ""; body = 0 }
!body || /^[ \t]*[.#]/ { next }
{
    line = $0; sub(/#.*/, "", line); gsub(/[ \t]+/, " ", line); gsub(/^ | $/, "", line)
    if (line == "") next
    if (line ~ /^ret/) { found[name] = 1; body = 0 }
    else if (line !~ /^(xorl %eax, %eax|xorps %xmm0, %xmm0|mov[a-z]* \$-?[0-9]+, %(rax|eax|al)|mov[a-z]* %rdi, %rax|movl %edi, %eax|pushq %rbp|popq %rbp|movq %rsp, %rbp)$/) body = 0
}
END { for (f in found) print f, (f in weak ? "W" : "T") }
