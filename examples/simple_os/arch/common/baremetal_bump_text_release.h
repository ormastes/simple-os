/* rt_string_free of the 64-bit boot runtimes that have a bump heap. Include it once, after
 * the heap; the includer describes its own heap and texts:
 *   BUMP_TEXT_VALUE   type of a value
 *   BUMP_TEXT         struct of a text, with len and data; BUMP_TEXT_TYPE(t) is its type word
 *   BUMP_TEXT_BASE    address from which BUMP_TEXT_TOP counts
 *   BUMP_TEXT_TOP     variable: where the next block starts
 *   BUMP_TEXT_BOTTOM  constant: where the first block starts
 *   BUMP_TEXT_ALIGN   the heap rounds a block up to a multiple of this */
#ifndef SIMPLEOS_BAREMETAL_BUMP_TEXT_RELEASE_H
#define SIMPLEOS_BAREMETAL_BUMP_TEXT_RELEASE_H

/* The compiler releases a text that a runtime function made, and counts on
 * rt_string_free to refuse one that has another holder. Whoever hands out its own
 * argument, or a literal, passes it through here: nothing that exists now is ever
 * released. That loses little, since only the newest block can be. */
static unsigned long g_text_floor = BUMP_TEXT_BOTTOM;
static BUMP_TEXT_VALUE text_shared(BUMP_TEXT_VALUE text)
{
    g_text_floor = BUMP_TEXT_TOP;
    return text;
}

/* 1 = the memory is free again, 0 = refused. A bump heap can take back its newest
 * block only: a text of this heap that ends where the next block would start, and
 * that nobody shares. The bytes are cleared, so a second release finds no text. Like
 * an allocation it needs one caller at a time: no trap handler may allocate. */
BUMP_TEXT_VALUE rt_string_free(BUMP_TEXT_VALUE value)
{
    unsigned long at = (unsigned long)value - 1UL - (unsigned long)(BUMP_TEXT_BASE);
    if ((at & (BUMP_TEXT_ALIGN - 1UL)) || at < g_text_floor || at >= BUMP_TEXT_TOP) return 0;
    unsigned long room = BUMP_TEXT_TOP - at;
    BUMP_TEXT *text = (BUMP_TEXT *)((unsigned long)value - 1UL);
    if (room < sizeof(*text) || BUMP_TEXT_TYPE(text) != 1U || text->len >= room ||
        ((sizeof(*text) + text->len + BUMP_TEXT_ALIGN) & ~(BUMP_TEXT_ALIGN - 1UL)) != room) return 0;
    unsigned char *bytes = (unsigned char *)text;
    for (unsigned long i = 0; i < room; i++) bytes[i] = 0;
    BUMP_TEXT_TOP = at;
    return 1;
}

#endif
