// A plain RGB565 framebuffer. No Arduino, no SPI, no display driver.
//
// That is the whole point: the exact same drawing code runs on the Pico (where
// it is blitted to an ST7735) and on a PC (where it is written to a PNG). Bugs
// in layout get found on the desktop, in seconds, without a flash cycle.
//
// Header-only and allocation-free: the caller owns the pixel buffer.
#pragma once

#include <cstdint>

namespace tama {
namespace gfx {

// --- colours ------------------------------------------------------------------
constexpr uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
  return static_cast<uint16_t>(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

constexpr uint16_t kBlack = 0x0000;
constexpr uint16_t kWhite = 0xFFFF;
constexpr uint16_t kRed = 0xF800;
constexpr uint16_t kGreen = 0x07E0;
constexpr uint16_t kBlue = 0x001F;
constexpr uint16_t kYellow = 0xFFE0;
constexpr uint16_t kOrange = 0xFD20;
constexpr uint16_t kGrey = 0x8410;
constexpr uint16_t kDarkGrey = 0x4208;

// --- the panel geometry -------------------------------------------------------
constexpr int16_t kPanelWidth = 128;
constexpr int16_t kPanelHeight = 160;

class Canvas {
 public:
  Canvas(uint16_t* buffer, int16_t width, int16_t height)
      : buf_(buffer), w_(width), h_(height) {}


  int16_t width() const { return w_; }
  int16_t height() const { return h_; }
  uint16_t* data() { return buf_; }
  const uint16_t* data() const { return buf_; }

  void fill(uint16_t colour) {
    const int n = static_cast<int>(w_) * h_;
    for (int i = 0; i < n; ++i) buf_[i] = colour;
  }

  void pixel(int16_t x, int16_t y, uint16_t colour) {
    if (x < 0 || y < 0 || x >= w_ || y >= h_) return;
    buf_[static_cast<int>(y) * w_ + x] = colour;
  }

  uint16_t pixelAt(int16_t x, int16_t y) const {
    if (x < 0 || y < 0 || x >= w_ || y >= h_) return 0;
    return buf_[static_cast<int>(y) * w_ + x];
  }

  void rect(int16_t x, int16_t y, int16_t rw, int16_t rh, uint16_t colour) {
    int16_t x0 = x < 0 ? 0 : x;
    int16_t y0 = y < 0 ? 0 : y;
    int16_t x1 = static_cast<int16_t>(x + rw);
    int16_t y1 = static_cast<int16_t>(y + rh);
    if (x1 > w_) x1 = w_;
    if (y1 > h_) y1 = h_;
    for (int16_t yy = y0; yy < y1; ++yy) {
      uint16_t* row = buf_ + static_cast<int>(yy) * w_;
      for (int16_t xx = x0; xx < x1; ++xx) row[xx] = colour;
    }
  }

  // Copy a bitmap of w x h pixels in at x,y. Rows are copied as runs rather than
  // pixel by pixel, because the fight HUD blits both portraits on every frame
  // the health numbers change and 2600 calls to pixel() is most of that cost.
  void blit(int16_t x, int16_t y, const uint16_t* src, int16_t bw, int16_t bh) {
    if (src == nullptr || bw <= 0 || bh <= 0) return;
    for (int16_t row = 0; row < bh; ++row) {
      const int16_t yy = static_cast<int16_t>(y + row);
      if (yy < 0 || yy >= h_) continue;
      int16_t x0 = x < 0 ? 0 : x;
      int16_t x1 = static_cast<int16_t>(x + bw);
      if (x1 > w_) x1 = w_;
      if (x1 <= x0) continue;
      uint16_t* dst = buf_ + static_cast<int>(yy) * w_ + x0;
      const uint16_t* s = src + static_cast<int>(row) * bw + (x0 - x);
      for (int16_t i = x0; i < x1; ++i) *dst++ = *s++;
    }
  }

  void frameRect(int16_t x, int16_t y, int16_t rw, int16_t rh, uint16_t colour,
                 int16_t thickness = 1) {
    for (int16_t t = 0; t < thickness; ++t) {
      hLine(static_cast<int16_t>(x + t), static_cast<int16_t>(y + t),
            static_cast<int16_t>(rw - 2 * t), colour);
      hLine(static_cast<int16_t>(x + t), static_cast<int16_t>(y + rh - 1 - t),
            static_cast<int16_t>(rw - 2 * t), colour);
      vLine(static_cast<int16_t>(x + t), static_cast<int16_t>(y + t),
            static_cast<int16_t>(rh - 2 * t), colour);
      vLine(static_cast<int16_t>(x + rw - 1 - t), static_cast<int16_t>(y + t),
            static_cast<int16_t>(rh - 2 * t), colour);
    }
  }

  void hLine(int16_t x, int16_t y, int16_t length, uint16_t colour) {
    for (int16_t i = 0; i < length; ++i) pixel(static_cast<int16_t>(x + i), y, colour);
  }

  void vLine(int16_t x, int16_t y, int16_t length, uint16_t colour) {
    for (int16_t i = 0; i < length; ++i) pixel(x, static_cast<int16_t>(y + i), colour);
  }

  // Bresenham, on pixels so the dirty rows stay right. Used for the whiskers
  // and anything else that is not axis-aligned.
  void line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t colour) {
    const int16_t dx = static_cast<int16_t>(x1 > x0 ? x1 - x0 : x0 - x1);
    const int16_t dy = static_cast<int16_t>(y1 > y0 ? y0 - y1 : y1 - y0);
    const int16_t sx = x0 < x1 ? 1 : -1;
    const int16_t sy = y0 < y1 ? 1 : -1;
    int16_t err = static_cast<int16_t>(dx + dy);
    for (;;) {
      pixel(x0, y0, colour);
      if (x0 == x1 && y0 == y1) break;
      const int16_t e2 = static_cast<int16_t>(2 * err);
      if (e2 >= dy) {
        err = static_cast<int16_t>(err + dy);
        x0 = static_cast<int16_t>(x0 + sx);
      }
      if (e2 <= dx) {
        err = static_cast<int16_t>(err + dx);
        y0 = static_cast<int16_t>(y0 + sy);
      }
    }
  }

  // Filled ellipse, used for the rat's body, ears and eyes.
  void ellipse(int16_t cx, int16_t cy, int16_t rx, int16_t ry, uint16_t colour) {
    if (rx <= 0 || ry <= 0) return;
    for (int16_t dy = -ry; dy <= ry; ++dy) {
      // x extent of the ellipse at this scanline
      const int32_t num = static_cast<int32_t>(rx) * rx *
                          (static_cast<int32_t>(ry) * ry - static_cast<int32_t>(dy) * dy);
      const int32_t den = static_cast<int32_t>(ry) * ry;
      if (den == 0) continue;
      int16_t dx = 0;
      while (static_cast<int32_t>(dx + 1) * (dx + 1) * den <= num) ++dx;
      hLine(static_cast<int16_t>(cx - dx), static_cast<int16_t>(cy + dy),
            static_cast<int16_t>(2 * dx + 1), colour);
    }
  }

  void circle(int16_t cx, int16_t cy, int16_t r, uint16_t colour) {
    ellipse(cx, cy, r, r, colour);
  }

  // A filled triangle, for the cheese-wedge theme, the stars and Calvin's hair.
  //
  // The half-space test is evaluated at pixel *centres*, not at the integer
  // corners. On a sliver - a hair tuft four pixels wide - no corner of any pixel
  // ever falls inside the triangle, so the tuft came out as a scatter of separate
  // dots. Seen on the toy, that is loose pixels floating above his head whenever
  // he jumped and the tufts were against the sky.
  //
  // Centres are kept in whole numbers by doubling: a pixel's centre is
  // (2x+1, 2y+1), and every vertex is doubled to match.
  void triangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2,
                uint16_t colour) {
    int16_t minX = x0 < x1 ? (x0 < x2 ? x0 : x2) : (x1 < x2 ? x1 : x2);
    int16_t maxX = x0 > x1 ? (x0 > x2 ? x0 : x2) : (x1 > x2 ? x1 : x2);
    int16_t minY = y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2);
    int16_t maxY = y0 > y1 ? (y0 > y2 ? y0 : y2) : (y1 > y2 ? y1 : y2);
    const int32_t X0 = 2 * static_cast<int32_t>(x0), Y0 = 2 * static_cast<int32_t>(y0);
    const int32_t X1 = 2 * static_cast<int32_t>(x1), Y1 = 2 * static_cast<int32_t>(y1);
    const int32_t X2 = 2 * static_cast<int32_t>(x2), Y2 = 2 * static_cast<int32_t>(y2);
    if (X0 == X1 && Y0 == Y1 && X1 == X2 && Y1 == Y2) return;
    for (int16_t y = minY; y <= maxY; ++y) {
      const int32_t py = 2 * static_cast<int32_t>(y) + 1;
      for (int16_t x = minX; x <= maxX; ++x) {
        const int32_t px = 2 * static_cast<int32_t>(x) + 1;
        const int32_t d1 = (px - X1) * (Y0 - Y1) - (X0 - X1) * (py - Y1);
        const int32_t d2 = (px - X2) * (Y1 - Y2) - (X1 - X2) * (py - Y2);
        const int32_t d3 = (px - X0) * (Y2 - Y0) - (X2 - X0) * (py - Y0);
        const bool neg = (d1 < 0) || (d2 < 0) || (d3 < 0);
        const bool pos = (d1 > 0) || (d2 > 0) || (d3 > 0);
        if (!(neg && pos)) pixel(x, y, colour);
      }
    }
  }

  // Vertical gradient bands, used for the sky and for the cheese shading.
  void gradient(int16_t x, int16_t y, int16_t rw, int16_t rh, uint16_t top,
                uint16_t bottom) {
    for (int16_t i = 0; i < rh; ++i) {
      const uint32_t t = rh > 1 ? (static_cast<uint32_t>(i) * 255u / (rh - 1)) : 0;
      hLine(x, static_cast<int16_t>(y + i), rw, lerp565(top, bottom, static_cast<uint8_t>(t)));
    }
  }

  static uint16_t lerp565(uint16_t a, uint16_t b, uint8_t t) {
    const int ar = (a >> 11) & 0x1F, ag = (a >> 5) & 0x3F, ab = a & 0x1F;
    const int br = (b >> 11) & 0x1F, bg = (b >> 5) & 0x3F, bb = b & 0x1F;
    const int r = ar + ((br - ar) * t) / 255;
    const int g = ag + ((bg - ag) * t) / 255;
    const int bl = ab + ((bb - ab) * t) / 255;
    return static_cast<uint16_t>((r << 11) | (g << 5) | bl);
  }

 private:

  uint16_t* buf_;
  int16_t w_, h_;
};

}  // namespace gfx
}  // namespace tama
