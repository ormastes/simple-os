/* The 256 texts of one byte, shared by everyone, as in the hosted runtime.
 *
 * These heaps never reclaim a text. Scanners cut one letter after the other, and each
 * cut left 64 bytes behind: 213 of the 419 MB of the first desktop picture. The table
 * is constant: complete before the first instruction, on every CPU, and no part of the
 * heap, so nothing can free it and a write to it is a fault of the writer.
 *
 * Include it once, after RuntimeString, HEAP_STRING and ENCODE_PTR. A runtime that
 * knows its texts by the address range of the heap must ask is_text_letter() too. */
#ifndef SIMPLEOS_BAREMETAL_TEXT_LETTERS_H
#define SIMPLEOS_BAREMETAL_TEXT_LETTERS_H

typedef struct {
    HeapHeader hdr;
    __typeof__(((RuntimeString *)0)->len) len;
    char data[2];
} __attribute__((aligned(16))) TextLetter;
_Static_assert(offsetof(TextLetter, data) == offsetof(RuntimeString, data), "a letter is a RuntimeString");

#define TEXT_LETTER(b) { .hdr = { .type = HEAP_STRING, .size = sizeof(RuntimeString) + 2 }, .len = 1, .data = { (char)(b), 0 } }
#define TEXT_LETTERS_4(b) TEXT_LETTER(b), TEXT_LETTER((b) + 1), TEXT_LETTER((b) + 2), TEXT_LETTER((b) + 3)
#define TEXT_LETTERS_16(b) TEXT_LETTERS_4(b), TEXT_LETTERS_4((b) + 4), TEXT_LETTERS_4((b) + 8), TEXT_LETTERS_4((b) + 12)
#define TEXT_LETTERS_64(b) TEXT_LETTERS_16(b), TEXT_LETTERS_16((b) + 16), TEXT_LETTERS_16((b) + 32), TEXT_LETTERS_16((b) + 48)
static const TextLetter g_text_letters[256] = {
    TEXT_LETTERS_64(0), TEXT_LETTERS_64(64), TEXT_LETTERS_64(128), TEXT_LETTERS_64(192)
};

static inline RuntimeValue text_letter(const void *byte)
{
    return ENCODE_PTR(&g_text_letters[*(const unsigned char *)byte]);
}

static inline int is_text_letter(const void *object)
{
    return (uintptr_t)object - (uintptr_t)g_text_letters < sizeof(g_text_letters);
}

#endif
