/* simpleos_blend_pixel() against the rule of the host written out, for every
 * alpha, source and destination value, and rectangles on a padded scanout. */
#include <stdio.h>
#include "pixel_blend.h"

int main(void)
{
    for (int solid = 0; solid < 2; ++solid)
        for (uint32_t a = 0; a < 256; ++a)
            for (uint32_t s = 0; s < 256; ++s)
                for (uint32_t d = 0; d < 256; ++d) {
                    uint32_t want = a == 0 ? d : a == 255 ? s :
                        (s * a + 127) / 255 + (solid ? (d * (256 - a)) >> 8 : (d * (255 - a) + 127) / 255);
                    uint32_t other = s ^ 0xA5u, back = d ^ 0x3Cu;
                    uint32_t got = simpleos_blend_pixel(a << 24 | s << 16 | other << 8 | s, 0xFF000000u | d << 16 | back << 8 | d, solid);
                    uint32_t green = a == 0 ? back : a == 255 ? other :
                        (other * a + 127) / 255 + (solid ? (back * (256 - a)) >> 8 : (back * (255 - a) + 127) / 255);
                    if (got != (0xFF000000u | want << 16 | green << 8 | want)) {
                        printf("FAIL: solid=%d a=%u s=%u d=%u got=%08x\n", solid, a, s, d, got);
                        return 1;
                    }
                }
    if (simpleos_blend_pixel(0x80FFFFFFu, 0, 0) != 0x80FFFFFFu) { printf("FAIL: over nothing\n"); return 1; }

    uint32_t screen[4 * 6];     /* 4x4 with two words of padding a row */
    for (int i = 0; i < 24; ++i) screen[i] = 0xFF000000u;
    uint64_t at = (uint64_t)(uintptr_t)screen, xy = 1ull << 32 | 2, wh = 3ull << 32 | 2;
    if (simpleos_blend_scanout_rect(at, 4, 4, 24, at + 4, xy, wh, 0x80FFFFFFu) ||
        simpleos_blend_scanout_rect(at, 4, 4, 24, at, xy, 4ull << 32 | 1, 0x80FFFFFFu) ||
        simpleos_blend_scanout_rect(at, 4, 4, 24, at, xy, 1ull << 32 | 3, 0x80FFFFFFu) ||
        !simpleos_blend_scanout_rect(at, 4, 4, 24, at, xy, wh, 0x80FFFFFFu)) { printf("FAIL: bounds\n"); return 1; }
    for (int i = 0; i < 24; ++i) {
        int inside = i / 6 >= 2 && i % 6 >= 1 && i % 6 < 4;
        if (screen[i] != (inside ? 0xFF808080u : 0xFF000000u)) { printf("FAIL: word %d\n", i); return 1; }
    }
    printf("PASS: 33554432 blends and a rectangle\n");
    return 0;
}
