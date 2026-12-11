#include "hal/display.h"

namespace tama {
namespace hal {
namespace {
// Pins from docs/pins.md. Both panels share the bus; only CS and RESET differ.
constexpr uint8_t kPinSck = 18;
constexpr uint8_t kPinMosi = 19;
constexpr uint8_t kPinDc = 16;
constexpr uint8_t kPinCsA = 17;
constexpr uint8_t kPinRstA = 20;
constexpr uint8_t kPinCsB = 21;
constexpr uint8_t kPinRstB = 28;
}  // namespace

Panel::Panel(uint8_t cs, uint8_t dc, uint8_t rst) : tft_(cs, dc, rst) {}

void Panel::begin(uint8_t rotation) {
  tft_.initR(INITR_BLACKTAB);
  tft_.setRotation(rotation);
  tft_.fillScreen(ST77XX_BLACK);
}

void Panel::present(const gfx::Canvas& canvas) {
  present(canvas, 0, 0, canvas.width(), canvas.height());
}

void Panel::present(const gfx::Canvas& canvas, int16_t x, int16_t y, int16_t w,
                    int16_t h) {
  if (w <= 0 || h <= 0) return;
  if (w > gfx::kPanelWidth) w = gfx::kPanelWidth;

  const uint32_t t0 = micros();
  tft_.startWrite();
  tft_.setAddrWindow(x, y, w, h);

  // Row by row, because writePixels needs one contiguous run and a dirty rect is
  // not contiguous inside the canvas.
  const uint16_t* src = canvas.data();
  const int16_t stride = canvas.width();
  for (int16_t row = 0; row < h; ++row) {
    const uint16_t* p = src + static_cast<int32_t>(y + row) * stride + x;
    // writePixels takes a mutable pointer but only reads; the cast is safe.
    tft_.writePixels(const_cast<uint16_t*>(p), static_cast<uint16_t>(w));
  }
  tft_.endWrite();
  lastBlitUs_ = micros() - t0;
}

DualPanel::DualPanel() : a_(kPinCsA, kPinDc, kPinRstA), b_(kPinCsB, kPinDc, kPinRstB) {}

void DualPanel::begin() {
  SPI.begin();
  // One rotation for both, so a frame is the same shape on each screen.
  a_.begin(3);
  b_.begin(3);
}

void DualPanel::presentBoth(const gfx::Canvas& a, const gfx::Canvas& b) {
  a_.present(a);
  b_.present(b);
}

}  // namespace hal
}  // namespace tama
