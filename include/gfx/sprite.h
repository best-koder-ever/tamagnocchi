// Palettized sprites and bitmap text. Both write into a Canvas, so they run
// unchanged on the Pico and in the desktop simulator.
//
// A sprite is 8-bit indexed with a 3-byte-per-entry RGB palette. Index 0 is
// always transparent, which keeps blitting to a simple skip and means one
// shape can be recoloured by swapping its palette (plan 4.8).
#pragma once

#include <cstdint>

#include "gfx/canvas.h"
#include "gfx/font.h"

namespace tama {
namespace gfx {

struct Sprite {
  uint8_t width = 0;
  uint8_t height = 0;
  const uint8_t* palette = nullptr;  // RGB triplets, 3 * entries
  const uint8_t* pixels = nullptr;   // width * height indices, row major
};

inline uint16_t paletteColour(const Sprite& s, uint8_t index) {
  const uint8_t* p = s.palette + static_cast<int>(index) * 3;
  return rgb565(p[0], p[1], p[2]);
}

// Draw with index 0 treated as transparent.
inline void blit(Canvas& c, const Sprite& s, int16_t x, int16_t y) {
  if (s.pixels == nullptr || s.palette == nullptr) return;
  for (uint8_t row = 0; row < s.height; ++row) {
    for (uint8_t col = 0; col < s.width; ++col) {
      const uint8_t idx = s.pixels[static_cast<int>(row) * s.width + col];
      if (idx == 0) continue;
      c.pixel(static_cast<int16_t>(x + col), static_cast<int16_t>(y + row),
              paletteColour(s, idx));
    }
  }
}

// Text that does not fit is the failure mode of every layout change: it does not
// crash, it just silently loses letters off an edge. One branch per string (not
// per pixel) records the widest text drawn and how many were clipped, so a test
// can assert "nothing overflows" for every screen instead of trusting the eye.
struct TextGuard {
  uint16_t drawn = 0;
  uint16_t clipped = 0;
  uint16_t widest = 0;
  char widestText[24] = {0};
};

inline TextGuard& textGuard() {
  static TextGuard guard;
  return guard;
}

inline void resetTextGuard() { textGuard() = TextGuard{}; }

// Text in the 3x5 font. `scale` multiplies both axes, so 2 gives 6x10.
inline int16_t textWidth(const char* text, uint8_t scale = 1) {
  if (text == nullptr) return 0;
  int16_t n = 0;
  for (const char* p = text; *p != '\0'; ++p) ++n;
  if (n == 0) return 0;
  const int16_t glyph = static_cast<int16_t>((kFontWidth + 1) * scale);
  return static_cast<int16_t>(n * glyph - scale);   // no trailing gap
}

inline void drawChar(Canvas& c, char ch, int16_t x, int16_t y, uint16_t colour,
                     uint8_t scale = 1) {
  int idx = static_cast<int>(static_cast<unsigned char>(ch)) - kFontFirst;
  if (idx < 0 || idx >= kFontCount) idx = 0;      // unknown -> space
  const uint8_t* rows = kFontData[idx];
  for (uint8_t ry = 0; ry < kFontHeight; ++ry) {
    const uint8_t bits = rows[ry];
    for (uint8_t rx = 0; rx < kFontWidth; ++rx) {
      if ((bits & (1u << (kFontWidth - 1 - rx))) == 0) continue;
      if (scale == 1) {
        c.pixel(static_cast<int16_t>(x + rx), static_cast<int16_t>(y + ry), colour);
      } else {
        c.rect(static_cast<int16_t>(x + rx * scale), static_cast<int16_t>(y + ry * scale),
               scale, scale, colour);
      }
    }
  }
}

inline void drawText(Canvas& c, const char* text, int16_t x, int16_t y, uint16_t colour,
                     uint8_t scale = 1) {
  if (text == nullptr) return;
  TextGuard& g = textGuard();
  const int16_t w = textWidth(text, scale);
  ++g.drawn;
  if (x < 0 || y < 0 || x + w > c.width() || y + kFontHeight * scale > c.height()) {
    ++g.clipped;
  }
  if (w > g.widest) {
    g.widest = static_cast<uint16_t>(w);
    uint8_t i = 0;
    for (; text[i] != '\0' && i < sizeof(g.widestText) - 1; ++i) g.widestText[i] = text[i];
    g.widestText[i] = '\0';
  }
  int16_t cx = x;
  const int16_t advance = static_cast<int16_t>((kFontWidth + 1) * scale);
  for (const char* p = text; *p != '\0'; ++p) {
    drawChar(c, *p, cx, y, colour, scale);
    cx = static_cast<int16_t>(cx + advance);
  }
}

inline void drawTextCentred(Canvas& c, const char* text, int16_t centreX, int16_t y,
                            uint16_t colour, uint8_t scale = 1) {
  const int16_t w = textWidth(text, scale);
  drawText(c, text, static_cast<int16_t>(centreX - w / 2), y, colour, scale);
}

}  // namespace gfx
}  // namespace tama
