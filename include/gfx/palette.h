// The 16-colour palette and the ordered dither that the tile/sprite games draw
// with. Header-only and allocation-free like the rest of gfx, so the same code
// runs on the Pico and in the desktop simulator.
//
// The palette is PICO-8's, released CC0 (see docs/game-sources.md). The cheap TN
// panels make only the bright half legible: 1, 2, 3 and 5 are background and
// shadow colours, and text stays white - tools/lint_palette.py still applies to
// anything drawn through drawText.
#pragma once

#include <cstdint>

#include "gfx/canvas.h"

namespace tama {
namespace gfx {

// The 16 RGB triplets of the PICO-8 palette, in index order. Index 0 is the
// transparent colour of every sprite, but as a background it is plain black.
inline constexpr uint8_t kPico8Rgb[16][3] = {
    {0x00, 0x00, 0x00},  // 0 black
    {0x1D, 0x2B, 0x53},  // 1 dark blue
    {0x7E, 0x25, 0x53},  // 2 dark purple
    {0x00, 0x87, 0x51},  // 3 dark green
    {0xAB, 0x52, 0x36},  // 4 brown
    {0x5F, 0x57, 0x4F},  // 5 dark grey
    {0xC2, 0xC3, 0xC7},  // 6 light grey
    {0xFF, 0xF1, 0xE8},  // 7 white
    {0xFF, 0x00, 0x4D},  // 8 red
    {0xFF, 0xA3, 0x00},  // 9 orange
    {0xFF, 0xEC, 0x27},  // 10 yellow
    {0x00, 0xE4, 0x36},  // 11 green
    {0x29, 0xAD, 0xFF},  // 12 blue
    {0x83, 0x76, 0x9C},  // 13 indigo
    {0xFF, 0x77, 0xA8},  // 14 pink
    {0xFF, 0xCC, 0xAA},  // 15 peach
};

// Sixteen RGB565 colours - 32 bytes. Built from RGB triplets (fromRgb) or taken
// ready made (kPico8). Indexing wraps at 16, so a corrupt pixel index cannot
// read past the table.
struct Palette {
  uint16_t c[16] = {};

  constexpr uint16_t operator[](uint8_t i) const { return c[i & 0x0F]; }

  static constexpr Palette fromRgb(const uint8_t rgb[16][3]) {
    Palette p;
    for (int i = 0; i < 16; ++i) p.c[i] = rgb565(rgb[i][0], rgb[i][1], rgb[i][2]);
    return p;
  }
};

inline constexpr Palette kPico8 = Palette::fromRgb(kPico8Rgb);

// A blit's lookup table: the 16 colours of a palette as RGB565. A caller that
// wants a recoloured sprite (hit flash, an alternate colour) passes a table it
// built another way - e.g. all entries the same colour - to blitLut.
inline void paletteLut(const Palette& p, uint16_t lut[16]) {
  for (int i = 0; i < 16; ++i) lut[i] = p.c[i];
}

inline void solidLut(uint16_t lut[16], uint16_t colour) {
  for (int i = 0; i < 16; ++i) lut[i] = colour;
}

// 4x4 ordered (Bayer) dither between two colours: level 0 is all `b`, 16 is all
// `a`, and 8 comes out as a checkerboard. The pattern is anchored to the canvas
// pixel, not to the rectangle, so two touching rectangles join without a seam
// and a scrolling band keeps its grain in place.
inline constexpr uint8_t kBayer4[4][4] = {
    {0, 8, 2, 10},
    {12, 4, 14, 6},
    {3, 11, 1, 9},
    {15, 7, 13, 5},
};

inline uint16_t ditherAt(uint16_t a, uint16_t b, uint8_t level, int16_t x, int16_t y) {
  return kBayer4[y & 3][x & 3] < level ? a : b;
}

inline void ditherRect(Canvas& c, int16_t x, int16_t y, int16_t w, int16_t h, uint16_t a,
                       uint16_t b, uint8_t level) {
  if (level >= 16) {
    c.rect(x, y, w, h, a);
    return;
  }
  if (level == 0) {
    c.rect(x, y, w, h, b);
    return;
  }
  int16_t x0 = x < 0 ? 0 : x;
  int16_t y0 = y < 0 ? 0 : y;
  int16_t x1 = static_cast<int16_t>(x + w);
  int16_t y1 = static_cast<int16_t>(y + h);
  if (x1 > c.width()) x1 = c.width();
  if (y1 > c.height()) y1 = c.height();
  uint16_t* fb = c.data();
  for (int16_t yy = y0; yy < y1; ++yy) {
    uint16_t* row = fb + static_cast<int>(yy) * c.width();
    for (int16_t xx = x0; xx < x1; ++xx) row[xx] = ditherAt(a, b, level, xx, yy);
  }
}

}  // namespace gfx
}  // namespace tama
