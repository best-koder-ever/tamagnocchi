// Bring-up card: the hello-world screen, expressed with only the handful of
// Adafruit_GFX calls the sketch uses. Templated over the canvas type so a host
// test can render it into a fake panel and prove the layout stays in bounds.
#pragma once

#include <cstdint>

namespace tama {

// Built-in Adafruit GFX font metrics: 6 px per glyph at size 1, 12 at size 2.
constexpr int kGlyphW1 = 6;
constexpr int kGlyphW2 = 12;
constexpr int kPanelW = 128;
constexpr int kTallTextX = 44;
constexpr int kShortTextX = 34;
constexpr char kTitle[] = "HELLO";
constexpr char kSubtitle[] = "tamagnochi";
constexpr char kTallInfo[] = "128x64 OK";
constexpr char kWidestInfo[] = "0x3C SDA4/5";  // widest runtime address line

static_assert(kTallTextX + (sizeof(kTitle) - 1) * kGlyphW2 <= kPanelW - 2,
              "title clips on a 128 px panel");
static_assert(kTallTextX + (sizeof(kSubtitle) - 1) * kGlyphW1 <= kPanelW - 2,
              "subtitle clips");
static_assert(kTallTextX + (sizeof(kTallInfo) - 1) * kGlyphW1 <= kPanelW - 2,
              "info line clips");
static_assert(kTallTextX + (sizeof(kWidestInfo) - 1) * kGlyphW1 <= kPanelW - 2,
              "address line clips");
static_assert(kShortTextX + (sizeof(kTitle) - 1) * kGlyphW2 <= kPanelW - 2,
              "title clips on the 128x32 layout");

constexpr uint16_t kWhite = 1;

struct CardInfo {
  uint8_t address;
  const char *pins;
};

template <typename Gfx>
void drawFace(Gfx &g, int cx, int cy, int r, bool blink) {
  g.drawCircle(cx, cy, r, kWhite);
  if (blink) {
    g.drawLine(cx - r / 2, cy - r / 4, cx - r / 6, cy - r / 4, kWhite);
    g.drawLine(cx + r / 6, cy - r / 4, cx + r / 2, cy - r / 4, kWhite);
  } else {
    g.fillCircle(cx - r / 3, cy - r / 4, r / 7 + 1, kWhite);
    g.fillCircle(cx + r / 3, cy - r / 4, r / 7 + 1, kWhite);
  }
  // Shallow smile: ends higher than the middle, so subtract the parabola.
  for (int i = -2 * r / 3; i <= 2 * r / 3; ++i) {
    g.drawPixel(cx + i, cy + r / 3 - (i * i) / (3 * r + 1), kWhite);
  }
}

// Caller must refresh the panel afterwards; the card only writes the buffer.
template <typename Gfx>
void drawHelloCard(Gfx &g, const CardInfo &info, bool blink) {
  g.clearDisplay();
  g.drawRect(0, 0, g.width(), g.height(), kWhite);
  g.setTextColor(kWhite);

  if (g.height() > 32) {
    drawFace(g, 22, 34, 15, blink);
    g.setTextSize(2);
    g.setCursor(kTallTextX, 8);
    g.print(kTitle);
    g.setTextSize(1);
    g.setCursor(kTallTextX, 26);
    g.print(kSubtitle);
    g.setCursor(kTallTextX, 36);
    g.printf("0x%02X %s", info.address, info.pins);
    g.setCursor(kTallTextX, 46);
    g.print(kTallInfo);
  } else {
    drawFace(g, 15, 16, 10, blink);
    g.setTextSize(2);
    g.setCursor(kShortTextX, 3);
    g.print(kTitle);
    g.setTextSize(1);
    g.setCursor(kShortTextX, 20);
    g.printf("0x%02X %s", info.address, info.pins);
  }
}

}  // namespace tama
