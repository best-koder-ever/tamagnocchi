// Bring-up card: the hello-world screen, expressed with only the handful of
// Adafruit_GFX calls the sketch uses. Templated over the canvas type so a host
// test can render it into a fake panel and prove the layout stays in bounds.
//
// Dual-colour 0.96" panels are half yellow, half blue: rows 0-15 are yellow and
// 16-63 are blue. Nothing may straddle that line or the text changes colour
// halfway through, so the title lives in the yellow band and everything else
// below it.
#pragma once

#include <cstdint>

namespace tama {

// Built-in Adafruit GFX font metrics: 6 px per glyph at size 1, 12 at size 2.
constexpr int kGlyphW1 = 6;
constexpr int kGlyphW2 = 12;
constexpr int kPanelW = 128;
constexpr int kColorSplitY = 16;  // first blue row on a two-colour 128x64
constexpr int kTallTextX = 46;
constexpr int kShortTextX = 26;
constexpr char kTitle[] = "HELLO";
constexpr char kSubtitle[] = "tamagnocchi";
constexpr char kTallInfo[] = "128x64 OK";
constexpr char kWidestInfo[] = "0x3C SDA13/12";  // widest runtime address line

static_assert((sizeof(kTitle) - 1) * kGlyphW2 <= kPanelW - 4, "title clips");
static_assert(kTallTextX + (sizeof(kSubtitle) - 1) * kGlyphW1 <= kPanelW - 2,
              "subtitle clips");
static_assert(kTallTextX + (sizeof(kTallInfo) - 1) * kGlyphW1 <= kPanelW - 2,
              "info line clips");
static_assert(kTallTextX + (sizeof(kWidestInfo) - 1) * kGlyphW1 <= kPanelW - 2,
              "address line clips");
static_assert(kShortTextX + (sizeof(kWidestInfo) - 1) * kGlyphW1 <= kPanelW - 2,
              "short-layout address line clips");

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
  const int titleX = (g.width() - (sizeof(kTitle) - 1) * kGlyphW2) / 2;
  g.clearDisplay();
  g.setTextColor(kWhite);
  g.setTextSize(2);
  g.setCursor(titleX, 0);  // exactly one 16 px row: all of it yellow
  g.print(kTitle);
  g.setTextSize(1);

  if (g.height() > 32) {
    drawFace(g, 24, 40, 14, blink);
    g.setCursor(kTallTextX, 22);
    g.print(kSubtitle);
    g.setCursor(kTallTextX, 34);
    g.printf("0x%02X %s", info.address, info.pins);
    g.setCursor(kTallTextX, 46);
    g.print(kTallInfo);
  } else {
    drawFace(g, 14, 24, 7, blink);
    g.setCursor(kShortTextX, 20);
    g.printf("0x%02X %s", info.address, info.pins);
  }
}

}  // namespace tama
