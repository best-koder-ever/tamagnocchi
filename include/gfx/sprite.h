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

// The sprite's palette as a 16-entry RGB565 table. Built once per sprite, then
// every pixel of a blit is a table lookup rather than three multiplies.
inline void spriteLut(const Sprite& s, uint16_t lut[16]) {
  for (int i = 0; i < 16; ++i) lut[i] = paletteColour(s, static_cast<uint8_t>(i));
}

// Draw through a caller-supplied 16-entry table, so the same sprite can be drawn
// in its own colours, recoloured (a hit flash, an alternate colour), or flipped.
// Index 0 stays transparent whatever the table says. Clipped to the canvas once
// per sprite rather than per pixel.
inline void blitLut(Canvas& c, const Sprite& s, int16_t x, int16_t y, const uint16_t lut[16],
                    bool flipX = false, bool flipY = false) {
  if (s.pixels == nullptr) return;
  const int16_t cw = c.width();
  const int16_t x0 = x < 0 ? 0 : x;
  const int16_t y0 = y < 0 ? 0 : y;
  int16_t x1 = static_cast<int16_t>(x + s.width);
  int16_t y1 = static_cast<int16_t>(y + s.height);
  if (x1 > cw) x1 = cw;
  if (y1 > c.height()) y1 = c.height();
  if (x0 >= x1 || y0 >= y1) return;
  uint16_t* fb = c.data();
  for (int16_t dy = y0; dy < y1; ++dy) {
    const int16_t row = static_cast<int16_t>(dy - y);
    const int16_t srcRow = flipY ? static_cast<int16_t>(s.height - 1 - row) : row;
    const uint8_t* src = s.pixels + static_cast<int>(srcRow) * s.width;
    uint16_t* out = fb + static_cast<int>(dy) * cw;
    for (int16_t dx = x0; dx < x1; ++dx) {
      const int16_t col = static_cast<int16_t>(dx - x);
      const int16_t srcCol = flipX ? static_cast<int16_t>(s.width - 1 - col) : col;
      const uint8_t idx = src[srcCol];
      if (idx == 0) continue;
      out[dx] = lut[idx & 0x0F];
    }
  }
}

// Draw with index 0 treated as transparent.
inline void blit(Canvas& c, const Sprite& s, int16_t x, int16_t y) {
  if (s.pixels == nullptr || s.palette == nullptr) return;
  uint16_t lut[16];
  spriteLut(s, lut);
  blitLut(c, s, x, y, lut);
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
  // The worst *contrast* between the text drawn and what it sits on, and where.
  // The panels are TN: a mid-grey glyph on a black field is legible at zero
  // degrees and gone at twenty, so "is this readable" has to be an assertion
  // rather than a matter of taste.
  //
  // Contrast, not brightness: dark text on a lit quadrant is perfectly readable,
  // and measuring raw luminance would forbid it for no reason. The background is
  // sampled from the canvas just before the glyphs go down.
  uint16_t worstContrast = 0xFFFF;
  char worstText[24] = {0};
  // Set while an outlined label is drawing its dark ring: those passes are not
  // what the reader sees, and letting them record would make a label look like
  // it had zero contrast with itself.
  bool suppress = false;
};

// Perceived brightness of an RGB565 colour, 0..255. Rec. 601 weights, which is
// close enough for "can a person read this on a cheap TN panel".
constexpr uint8_t luma565(uint16_t c) {
  const uint16_t r = static_cast<uint16_t>(((c >> 11) & 0x1F) * 255 / 31);
  const uint16_t g = static_cast<uint16_t>(((c >> 5) & 0x3F) * 255 / 63);
  const uint16_t b = static_cast<uint16_t>((c & 0x1F) * 255 / 31);
  return static_cast<uint8_t>((r * 299u + g * 587u + b * 114u) / 1000u);
}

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

// What is behind the text: sampled just above the box, falling back to just to
// the left, then the box's own corner. Sampling inside the box can land on a lit
// glyph pixel and report a contrast that is not real.
inline uint8_t backgroundLuma(Canvas& c, int16_t x, int16_t y, uint8_t scale) {
  const uint8_t height = static_cast<uint8_t>(kFontHeight * scale);
  if (y > 0) return luma565(c.pixelAt(x, static_cast<int16_t>(y - 1)));
  if (x > 0) return luma565(c.pixelAt(static_cast<int16_t>(x - 1), y));
  if (y + height < c.height()) return luma565(c.pixelAt(x, static_cast<int16_t>(y + height)));
  return 0;
}

inline void recordContrast(TextGuard& g, const char* text, uint16_t colour, uint8_t background) {
  const int fg = luma565(colour);
  const int contrast = fg > background ? fg - background : background - fg;
  if (contrast < g.worstContrast) {
    g.worstContrast = static_cast<uint16_t>(contrast);
    uint8_t i = 0;
    for (; text[i] != '\0' && i < sizeof(g.worstText) - 1; ++i) g.worstText[i] = text[i];
    g.worstText[i] = '\0';
  }
}

inline void drawText(Canvas& c, const char* text, int16_t x, int16_t y, uint16_t colour,
                     uint8_t scale);

// Text with its own one-pixel dark ring: the only way to keep a label readable
// when it has to sit on a colour that changes under it, like a quadrant that
// lights up. The ring also means the contrast is against the ring, not whichever
// colour happens to be behind it at that moment.
inline void drawTextOutlined(Canvas& c, const char* text, int16_t x, int16_t y, uint16_t ink,
                             uint16_t outline, uint8_t scale = 1) {
  static const int8_t kDx[8] = {-1, 0, 1, -1, 1, -1, 0, 1};
  static const int8_t kDy[8] = {-1, -1, -1, 0, 0, 1, 1, 1};
  TextGuard& g = textGuard();
  const bool wasSuppressed = g.suppress;
  g.suppress = true;
  for (uint8_t i = 0; i < 8; ++i) {
    drawText(c, text, static_cast<int16_t>(x + kDx[i]), static_cast<int16_t>(y + kDy[i]), outline,
             scale);
  }
  g.suppress = wasSuppressed;
  drawText(c, text, x, y, ink, scale);
  // The reader sees ink against the ring, so that is the contrast to record -
  // not whatever colour the panel happens to be behind it.
  recordContrast(textGuard(), text, ink, luma565(outline));
}

inline void drawText(Canvas& c, const char* text, int16_t x, int16_t y, uint16_t colour,
                     uint8_t scale) {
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
  if (!g.suppress) recordContrast(g, text, colour, backgroundLuma(c, x, y, scale));
  int16_t cx = x;
  const int16_t advance = static_cast<int16_t>((kFontWidth + 1) * scale);
  for (const char* p = text; *p != '\0'; ++p) {
    drawChar(c, *p, cx, y, colour, scale);
    cx = static_cast<int16_t>(cx + advance);
  }
}

inline void drawText(Canvas& c, const char* text, int16_t x, int16_t y, uint16_t colour) {
  drawText(c, text, x, y, colour, static_cast<uint8_t>(1));
}

inline void drawTextCentred(Canvas& c, const char* text, int16_t centreX, int16_t y,
                            uint16_t colour, uint8_t scale = 1) {
  const int16_t w = textWidth(text, scale);
  drawText(c, text, static_cast<int16_t>(centreX - w / 2), y, colour, scale);
}

}  // namespace gfx
}  // namespace tama
