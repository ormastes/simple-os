#ifndef SIMPLEOS_PIXEL_BLEND_H
#define SIMPLEOS_PIXEL_BLEND_H

#include <stdint.h>

/* One straight-alpha ARGB pixel over another, bit for bit as on the host:
 * engine2d_blend_u32 in src/runtime/runtime_simd_dispatch.c of ormastes/simple.
 * `solid` is the rule for a fill with one colour, 0 the one for images. Red and
 * blue are worked out in one word; nothing is divided over an opaque pixel. */
static inline uint32_t simpleos_blend_pixel(uint32_t s, uint32_t d, int solid)
{
    uint32_t sa = s >> 24, da = d >> 24, inv = 255u - sa;
    if (sa == 255u || (da == 0u && sa != 0u)) return s;
    if (sa == 0u) return d;
    if (da != 255u) {
        uint32_t oa = sa + (da * inv + 127u) / 255u, out = oa << 24;
        for (int shift = 16; shift >= 0; shift -= 8) {
            uint32_t p = (((s >> shift) & 0xFFu) * sa + 127u) / 255u
                + (((((d >> shift) & 0xFFu) * da + 127u) / 255u) * inv + 127u) / 255u;
            uint32_t v = (p * 255u + (oa >> 1)) / oa;
            out |= (v > 255u ? 255u : v) << shift;
        }
        return out;
    }
    uint32_t srb = (s & 0x00FF00FFu) * sa + 0x00800080u, sg = ((s >> 8) & 0xFFu) * sa + 0x80u;
    uint32_t drb = (d & 0x00FF00FFu) * (inv + (solid != 0)), dg = ((d >> 8) & 0xFFu) * (inv + (solid != 0));
    srb = ((srb + ((srb >> 8) & 0x00FF00FFu)) >> 8) & 0x00FF00FFu;
    sg = (sg + (sg >> 8)) >> 8;
    if (!solid) {
        drb += 0x00800080u;
        dg += 0x80u;
        drb += (drb >> 8) & 0x00FF00FFu;
        dg += dg >> 8;
    }
    return 0xFF000000u | (srb + ((drb >> 8) & 0x00FF00FFu)) | ((sg + (dg >> 8)) << 8);
}

/* A rectangle of one translucent colour on the registered scanout; 0 when it is
 * not that scanout or does not lie on it. */
static inline int simpleos_blend_scanout_rect(
    uint64_t scanout, uint64_t scanout_width, uint64_t scanout_height, uint64_t scanout_pitch,
    uint64_t address, uint64_t xy, uint64_t wh, uint32_t color)
{
    uint64_t x = xy >> 32, y = xy & 0xFFFFFFFFu, w = wh >> 32, h = wh & 0xFFFFFFFFu;
    if (!scanout || address != scanout || (scanout_pitch & 3u) || scanout_pitch < scanout_width * 4u ||
        x > scanout_width || w > scanout_width - x || y > scanout_height || h > scanout_height - y)
        return 0;
    for (uint64_t row = y; row < y + h; ++row) {
        volatile uint32_t *p = (volatile uint32_t *)(uintptr_t)(scanout + row * scanout_pitch) + x;
        for (uint64_t i = 0; i < w; ++i) p[i] = simpleos_blend_pixel(color, p[i], 1);
    }
    return 1;
}

#endif
