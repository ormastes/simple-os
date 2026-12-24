#ifndef SIMPLEOS_TEXT_CODE_AT_H
#define SIMPLEOS_TEXT_CODE_AT_H

/* The code of character `index` of a UTF-8 text, or 0 outside of it: the rule of
 * rt_string_char_code_at in runtime_native.c of ormastes/simple. text.len()
 * counts characters too, so a loop over 0..len() sees every character of a well-formed
 * text; of a character that is cut off, each byte has a place here, and len() counts one. */
static int64_t simpleos_text_code_at(const char *text, uint64_t len, int64_t index)
{
    typedef uint64_t __attribute__((may_alias)) word;
    const unsigned char *p = (const unsigned char *)text;
    if (index < 0 || (uint64_t)index >= len) return 0;
    uint64_t left = (uint64_t)index;
    for (uint64_t at = 0; at < len;) {
        /* Eight ASCII characters in one step: long texts are read in loops. */
        if (left >= 8 && len - at >= 8 && (uintptr_t)(p + at) % 8 == 0 &&
            !(*(const word *)(p + at) & 0x8080808080808080ULL)) {
            at += 8;
            left -= 8;
            continue;
        }
        unsigned lead = p[at], width = 1;
        if (lead >= 0xC2 && lead <= 0xDF && len - at >= 2) width = 2;
        else if (lead >= 0xE0 && lead <= 0xEF && len - at >= 3) width = 3;
        else if (lead >= 0xF0 && lead <= 0xF4 && len - at >= 4) width = 4;
        if (left == 0) {
            if (width == 1) return lead;
            int64_t code = lead & (0x7FU >> width);
            for (unsigned k = 1; k < width; k++) code = (code << 6) | (p[at + k] & 0x3F);
            return code;
        }
        at += width;
        left--;
    }
    return 0;
}

#endif
