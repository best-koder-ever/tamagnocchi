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
  // KMR-1.8 modules ship as GREENTAB or BLACKTAB; BLACKTAB is what ours reports.
  // Setting the speed explicitly matters: left to the library default the bus
  // runs faster than jumper wires can carry, which shows up as a flickering,
  // unstable picture rather than an obvious failure.
  tft_.initR(INITR_BLACKTAB);
  tft_.setSPISpeed(kSpiHz);
  rotation_ = rotation;
  applyOrientation();
  tft_.fillScreen(ST77XX_BLACK);
  invalidate();

  // A landscape panel silently wraps the bottom of a portrait canvas. Say so
  // loudly rather than letting it look like a drawing bug.
  if (tft_.width() != gfx::kPanelWidth || tft_.height() != gfx::kPanelHeight) {
    Serial.printf("DISPLAY ERROR: panel is %dx%d but the canvas is %dx%d.\n",
                  static_cast<int>(tft_.width()), static_cast<int>(tft_.height()),
                  static_cast<int>(gfx::kPanelWidth), static_cast<int>(gfx::kPanelHeight));
    Serial.println("DISPLAY ERROR: use rotation 0 or 2, not 1 or 3.");
  }
}

void Panel::applyOrientation() {
  tft_.setRotation(rotation_);
  tft_.applyOffset(dx_, dy_);
  // The panel's idea of where a pixel lives just changed, so everything it is
  // holding is now in the wrong place.
  invalidate();
}

void Panel::setRotation(uint8_t rotation) {
  rotation_ = rotation;
  applyOrientation();
}

void Panel::nudgeOffset(int16_t dx, int16_t dy) {
  dx_ = static_cast<int16_t>(dx_ + dx);
  dy_ = static_cast<int16_t>(dy_ + dy);
  applyOrientation();
}

void Panel::setOffset(int16_t dx, int16_t dy) {
  dx_ = dx;
  dy_ = dy;
  applyOrientation();
}

void Panel::invalidate() {
  for (int16_t i = 0; i < gfx::kPanelHeight; ++i) rowHash_[i] = 0xFFFFFFFFu;
  valid_ = false;
  nextRow_ = 0;
}

namespace {
// Cheap per-row checksum. Collisions only cost a missed update on one row, and
// this is orders of magnitude cheaper than comparing 256 bytes in a loop.
uint32_t rowChecksum(const uint16_t* p, int16_t width) {
  uint32_t h = 2166136261u;
  for (int16_t i = 0; i < width; ++i) {
    h ^= p[i];
    h *= 16777619u;
  }
  return h;
}
}  // namespace

uint16_t Panel::presentChanged(const gfx::Canvas& canvas, uint16_t maxRows) {
  if (maxRows == 0) maxRows = gfx::kPanelHeight;
  if (!valid_) {
    for (int16_t y = 0; y < gfx::kPanelHeight; ++y) {
      rowHash_[y] = rowChecksum(canvas.data() + static_cast<int32_t>(y) * canvas.width(),
                               canvas.width());
    }
    valid_ = true;
    writeRows(canvas, 0, gfx::kPanelHeight);
    nextRow_ = 0;
    return gfx::kPanelHeight;
  }

  uint16_t pushed = 0;

  // Two linear passes, starting where the last bounded push stopped, so nothing
  // is starved and a run never straddles the wrap point.
  const int16_t start = nextRow_;
  int16_t cursor = start;
  for (int16_t pass = 0; pass < 2 && pushed < maxRows; ++pass) {
    int16_t y = pass == 0 ? start : 0;
    const int16_t end = pass == 0 ? gfx::kPanelHeight : start;
    while (y < end && pushed < maxRows) {
      const int16_t stride = canvas.width();
      uint32_t h = rowChecksum(canvas.data() + static_cast<int32_t>(y) * stride, stride);
      if (h == rowHash_[y]) {
        ++y;
        continue;
      }
      const int16_t runStart = y;
      while (y < end && pushed < maxRows) {
        h = rowChecksum(canvas.data() + static_cast<int32_t>(y) * stride, stride);
        if (h == rowHash_[y]) break;
        rowHash_[y] = h;
        ++pushed;
        ++y;
      }
      writeRows(canvas, runStart, static_cast<int16_t>(y - runStart));
    }
    cursor = y;
  }
  nextRow_ = cursor >= gfx::kPanelHeight ? 0 : cursor;
  return pushed;
}

void Panel::writeRows(const gfx::Canvas& canvas, int16_t y, int16_t rows) {
  if (rows <= 0) return;
  const uint32_t t0 = micros();
  tft_.startWrite();
  tft_.setAddrWindow(0, y, canvas.width(), rows);
  // Full-width rows are contiguous, so the whole run goes in one call.
  tft_.writePixels(const_cast<uint16_t*>(canvas.data() + static_cast<int32_t>(y) * canvas.width()),
                   static_cast<uint32_t>(canvas.width()) * rows);
  tft_.endWrite();
  lastBlitUs_ = micros() - t0;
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
  // Portrait, because the canvas is portrait. Both default to the same rotation:
  // the two modules are wired identically, so assuming one is flipped would break
  // a panel that is fine. Per-panel flipping is there for when it is needed.
  a_.begin(kPortraitA);
  b_.begin(kPortraitA);
}

void DualPanel::presentBoth(const gfx::Canvas& a, const gfx::Canvas& b) {
  a_.presentChanged(a);
  b_.presentChanged(b);
}

void DualPanel::setGamma(GammaProfile profile) {
  a_.writeGamma(gammaPositive(profile), gammaNegative(profile));
  b_.writeGamma(gammaPositive(profile), gammaNegative(profile));
}

void DualPanel::presentBothFull(const gfx::Canvas& a, const gfx::Canvas& b) {
  a_.invalidate();
  b_.invalidate();
  a_.present(a);
  b_.present(b);
}

}  // namespace hal
}  // namespace tama
