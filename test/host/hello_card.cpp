// Verifies the bring-up card layout without a display: renders it into a fake
// panel that flags any glyph or shape that would run off the screen.
// Build & run:
//   g++ -std=c++17 -Wall -Wextra -Iinclude test/host/hello_card.cpp -o hello_card_test
//   ./hello_card_test
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "hello_card.h"

namespace {

int failures = 0;

void check(bool condition, const char* what) {
  if (condition) {
    std::printf("ok   %s\n", what);
  } else {
    ++failures;
    std::printf("FAIL %s\n", what);
  }
}

// Records what the card asks the panel to do instead of driving real I2C.
struct FakePanel {
  int w;
  int h;
  int cursorX = 0;
  int cursorY = 0;
  int textSize = 1;
  int texts = 0;
  int pixels = 0;
  int circles = 0;
  int filled = 0;
  int lines = 0;
  int rects = 0;
  bool overflow = false;
  int firstTextY = -1;
  int firstTextBottom = -1;
  int minOtherTextY = 1 << 20;
  int minShapeY = 1 << 20;
  char lastText[48] = {0};

  FakePanel(int width, int height) : w(width), h(height) {}

  int width() const { return w; }
  int height() const { return h; }

  void clearDisplay() {
    cursorX = cursorY = 0;
    textSize = 1;
    texts = pixels = circles = filled = lines = rects = 0;
    overflow = false;
    firstTextY = firstTextBottom = -1;
    minOtherTextY = minShapeY = 1 << 20;
    lastText[0] = '\0';
  }
  void setTextColor(uint16_t) {}
  void setTextSize(int size) { textSize = size; }
  void setCursor(int x, int y) {
    cursorX = x;
    cursorY = y;
  }
  void print(const char* text) {
    const int len = static_cast<int>(std::strlen(text));
    if (cursorX + len * tama::kGlyphW1 * textSize > w) {
      overflow = true;
    }
    if (cursorY + 8 * textSize > h) {
      overflow = true;
    }
    if (texts == 0) {
      firstTextY = cursorY;
      firstTextBottom = cursorY + 8 * textSize;
    } else if (cursorY < minOtherTextY) {
      minOtherTextY = cursorY;
    }
    ++texts;
    std::snprintf(lastText, sizeof lastText, "%s", text);
  }
  void printf(const char* fmt, ...) {
    char buf[48];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, args);
    va_end(args);
    print(buf);
  }
  void mark(int y) {
    if (y < minShapeY) {
      minShapeY = y;
    }
  }
  void drawRect(int, int, int, int, uint16_t) { ++rects; }
  void drawCircle(int, int cy, int r, uint16_t) {
    ++circles;
    mark(cy - r);
  }
  void fillCircle(int, int cy, int r, uint16_t) {
    ++filled;
    mark(cy - r);
  }
  void drawLine(int, int y1, int, int y2, uint16_t) {
    ++lines;
    mark(y1 < y2 ? y1 : y2);
  }
  void drawPixel(int, int y, uint16_t) {
    ++pixels;
    mark(y);
  }
};

}  // namespace

int main() {
  {
    FakePanel panel(128, 64);
    tama::drawHelloCard(panel, tama::CardInfo{0x3C, "SDA5/6"}, false);
    check(!panel.overflow, "128x64 card stays inside the panel");
    check(panel.texts == 4, "128x64 card prints four lines");
    check(std::strcmp(panel.lastText, tama::kTallInfo) == 0,
          "128x64 last line is the size info");
    check(panel.firstTextY == 0, "128x64 title starts on row 0");
    check(panel.firstTextBottom <= tama::kColorSplitY,
          "128x64 title fits inside the yellow band");
    check(panel.minOtherTextY >= tama::kColorSplitY,
          "128x64 body text starts below the colour split");
    check(panel.minShapeY >= tama::kColorSplitY,
          "128x64 face is drawn below the colour split");
    check(panel.circles == 1, "128x64 card draws one head outline");
    check(panel.filled == 2, "128x64 card draws two open eyes");
    check(panel.pixels > 10, "128x64 card draws the mouth pixels");
  }

  {
    FakePanel panel(128, 32);
    tama::drawHelloCard(panel, tama::CardInfo{0x3C, "SDA5/6"}, false);
    check(!panel.overflow, "128x32 card stays inside the panel");
    check(panel.texts == 2, "128x32 card prints two lines");
    check(std::strcmp(panel.lastText, "0x3C SDA5/6") == 0,
          "128x32 card shows the I2C address and pins");
    check(panel.firstTextBottom <= tama::kColorSplitY,
          "128x32 title fits inside the yellow band");
    check(panel.minOtherTextY >= tama::kColorSplitY,
          "128x32 body text starts below the colour split");
    check(panel.minShapeY >= tama::kColorSplitY,
          "128x32 face is drawn below the colour split");
  }

  {
    FakePanel panel(128, 64);
    tama::drawHelloCard(panel, tama::CardInfo{0x3D, "SDA6/5"}, true);
    check(!panel.overflow, "blinking card stays inside the panel");
    check(panel.lines == 2, "blink draws two closed-eye lines");
    check(panel.filled == 0, "blink does not draw filled eyes");
    check(panel.minShapeY >= tama::kColorSplitY,
          "blink keeps the face below the colour split");
    check(std::strcmp(panel.lastText, tama::kTallInfo) == 0,
          "blink keeps the same layout");
  }

  {
    FakePanel panel(128, 32);
    tama::drawHelloCard(panel, tama::CardInfo{0x3D, "SDA6/5"}, false);
    check(std::strcmp(panel.lastText, "0x3D SDA6/5") == 0,
          "alternate address is formatted correctly");
  }

  {
    FakePanel panel(128, 64);
    tama::drawHelloCard(panel, tama::CardInfo{0x3C, "SDA13/12"}, false);
    check(!panel.overflow, "two-digit pin numbers still fit");
  }

  {
    // Guards the guard: a line too wide must trip the detector, otherwise the
    // checks above prove nothing.
    FakePanel panel(128, 32);
    tama::drawHelloCard(panel, tama::CardInfo{0x3C, "SDA4/5-but-far-too-long"}, false);
    check(panel.overflow, "overflow detector catches an over-wide line");
  }

  if (failures == 0) {
    std::printf("\nall screen card checks passed\n");
    return 0;
  }
  std::printf("\n%d screen card check(s) failed\n", failures);
  return 1;
}
