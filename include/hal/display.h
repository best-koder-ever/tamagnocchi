// The two ST7735 panels, as something that accepts a gfx::Canvas.
//
// This is the only place that knows about SPI and the display driver. Everything
// above it draws into a plain buffer, which is why the same drawing code also
// runs in the desktop simulator (docs/DEV-LOOP.md).
#pragma once

#include <Adafruit_ST7735.h>
#include "hal/gamma.h"
#include <Arduino.h>

#include "gfx/canvas.h"

namespace tama {
namespace hal {

// Jumper wires on a breadboard, not a PCB. Above about 16 MHz the panels start
// showing noise and tearing, so this is deliberately conservative: 40 960 bytes
// per panel is ~27 ms of bus at 12 MHz, which still leaves 15 fps of headroom.
constexpr uint32_t kSpiHz = 12000000;

// Two modules bought as a pair are not necessarily the same thing inside, and a
// panel mounted upside down is a fact about the build, not about the software.
// Both are handled by letting each panel carry its own rotation and a pixel
// offset added on top of whatever the library computes for its tab type.
class TunedST7735 : public Adafruit_ST7735 {
 public:
  using Adafruit_ST7735::Adafruit_ST7735;

  // Applied *after* setRotation, which is what rewrites _xstart/_ystart.
  // 16-bit, because a 128x160 ST7735 can be off by a whole 80 rows and pixel
  // nudging would need 80 keypresses to reach it.
  void applyOffset(int16_t dx, int16_t dy) {
    _xstart = static_cast<int16_t>(_xstart + dx);
    _ystart = static_cast<int16_t>(_ystart + dy);
  }

  // Gamma, because the two libraries disagree and only a pair of eyes can settle
  // it. Adafruit's INITR_BLACKTAB path uses the generic 7735R gamma table;
  // displaylib_16bit_PICO ships a differently tuned pair specifically for the
  // ST7735S Black Tab. Both are written here so the panel can be switched between
  // them at run time (`V` over serial) instead of being reflashed to compare.
  //
  // Only the gamma registers are touched. displaylib also differs in the power
  // control registers, and changing those blind could dim or destabilise the
  // panel - gamma only changes how the same colours are mapped.
  void writeGamma(const GammaTable& positive, const GammaTable& negative) {
    sendCommand(ST7735_GMCTRP1, positive.data(), kGammaEntries);
    sendCommand(ST7735_GMCTRN1, negative.data(), kGammaEntries);
    // The new curve takes effect from the next scanline, but several ST7735S
    // clones only latch it on a display-on. Re-asserting normal-on and
    // display-on is harmless on the ones that do not need it, and it is the
    // difference between "the setting works" and "nothing happens".
    sendCommand(ST77XX_NORON);
    sendCommand(ST77XX_DISPON);
  }
};

// The canvas is 128 wide by 160 tall, so the panel MUST be in a portrait
// rotation. Rotation 1 and 3 are 160x128 landscape; writing a 160-row canvas
// into a 128-row window wraps rows 128..159 back onto 0..31, which is how the
// rat ended up with its feet above its head. Only rotations 0 and 2 are valid
// here, and they differ by 180 degrees, which is what a flipped module needs.
constexpr uint8_t kPortraitA = 0;
constexpr uint8_t kPortraitB = 2;

class Panel {
 public:
  Panel(uint8_t cs, uint8_t dc, uint8_t rst);

  void begin(uint8_t rotation = kPortraitA);

  // Rotation and offset can be changed at runtime, because the right values for
  // a given pair of panels have to be found by looking at them.
  void setRotation(uint8_t rotation);
  void nudgeOffset(int16_t dx, int16_t dy);
  void setOffset(int16_t dx, int16_t dy);
  uint8_t rotation() const { return rotation_; }
  // What the panel believes it is, for the geometry check.
  int16_t width() const { return tft_.width(); }
  int16_t height() const { return tft_.height(); }
  int16_t offsetX() const { return dx_; }
  int16_t offsetY() const { return dy_; }

  void writeGamma(const GammaTable& positive, const GammaTable& negative) {
    tft_.writeGamma(positive, negative);
  }

  // Full-frame push, ignoring the change tracking.
  void present(const gfx::Canvas& canvas);

  // Dirty-rect push. Keep the rect small: a full 128x160 frame is ~10.5 ms of
  // bus time (constitution 1.3), so partial updates are what makes 15 fps work.
  void present(const gfx::Canvas& canvas, int16_t x, int16_t y, int16_t w, int16_t h);

  // Push only the rows that actually changed since the last call. A static
  // screen costs no bus time at all, which is what stops the flicker: redrawing
  // 40 kB every frame makes the panel visibly tear even at 15 fps.
  //
  // `maxRows` bounds the bus work in one frame so the worst case is a known
  // number instead of "however much changed". Rows left over are pushed on the
  // next call, so a full screen change spreads over two or three frames instead
  // of producing a 32 ms hitch. Returns the number of rows pushed.
  uint16_t presentChanged(const gfx::Canvas& canvas, uint16_t maxRows = gfx::kPanelHeight);

  // Forget what the panel is showing, so the next presentChanged pushes
  // everything.
  void invalidate();

  // Microseconds spent in the last present(), for the frame-budget readout.
  uint32_t lastBlitMicros() const { return lastBlitUs_; }

 private:
  void writeRows(const gfx::Canvas& canvas, int16_t y, int16_t rows);
  void applyOrientation();

  TunedST7735 tft_;
  uint8_t rotation_ = 3;
  int16_t dx_ = 0;
  int16_t dy_ = 0;
  uint16_t line_[gfx::kPanelWidth];   // reused row buffer, no allocation
  uint32_t lastBlitUs_ = 0;
  // One checksum per row: 640 bytes instead of a second 40 kB framebuffer.
  uint32_t rowHash_[gfx::kPanelHeight];
  bool valid_ = false;
  int16_t nextRow_ = 0;   // where the last bounded push stopped
};

// The two panels as a pair, matching the wiring in docs/pins.md:
// shared SCK/MOSI/DC, separate CS and RESET.
class DualPanel {
 public:
  DualPanel();
  void begin();

  Panel& a() { return a_; }
  Panel& b() { return b_; }

  // Present both canvases, pushing only what changed on each.
  void presentBoth(const gfx::Canvas& a, const gfx::Canvas& b);

  // Applies a gamma profile to both panels. Safe to call at any time.
  void setGamma(GammaProfile profile);

  // Present both canvases in full, ignoring change tracking.
  void presentBothFull(const gfx::Canvas& a, const gfx::Canvas& b);

  uint32_t totalBlitMicros() const { return a_.lastBlitMicros() + b_.lastBlitMicros(); }

 private:
  Panel a_;
  Panel b_;
};

}  // namespace hal
}  // namespace tama
